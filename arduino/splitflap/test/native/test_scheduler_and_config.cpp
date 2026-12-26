/*
   Native host unit tests for DisplayScheduler, ConfigStore, TimedMessageStore,
   ManualMessageProvider, SantaTrackerProvider, FlightFilter, and ClockProvider.
*/
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <map>
#include <string>
#include <vector>

#include "clock_provider.h"
#include "config_store.h"
#include "display_scheduler.h"
#include "flight_filter.h"
#include "manual_message_provider.h"
#include "santa_tracker_provider.h"
#include "timed_message_provider.h"
#include "timed_message_store.h"

static int g_tests_run = 0;
static int g_tests_failed = 0;

#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond);             \
            return false;                                                                 \
        }                                                                                 \
    } while (0)

#define RUN_TEST(fn)                                                                      \
    do {                                                                                  \
        g_tests_run++;                                                                    \
        if (!fn()) {                                                                      \
            g_tests_failed++;                                                             \
            fprintf(stderr, "  -> %s FAILED\n", #fn);                                     \
        } else {                                                                          \
            printf("  [PASS] %s\n", #fn);                                                 \
        }                                                                                 \
    } while (0)

static ProviderEntryConfig makeEntry(const char* id,
                                     bool enabled,
                                     ProviderTier tier,
                                     uint32_t poll_ms) {
    ProviderEntryConfig c;
    c.id = id;
    c.enabled = enabled;
    c.tier = tier;
    c.poll_interval_ms = poll_ms;
    return c;
}

static TimedMessage makeTimed(const std::string& label,
                              int64_t start_time,
                              int32_t duration_seconds,
                              const std::vector<std::string>& msgs,
                              bool enabled = true) {
    TimedMessage m;
    m.label = label;
    m.start_time = start_time;
    m.duration_seconds = duration_seconds;
    m.messages = msgs;
    m.enabled = enabled;
    return m;
}

static AircraftSample makeAircraft(const char* hex,
                                   const char* callsign,
                                   double lat,
                                   double lon,
                                   double alt_ft,
                                   bool has_flight = true,
                                   bool has_pos = true) {
    AircraftSample s;
    s.hex = hex;
    s.callsign = callsign;
    s.lat = lat;
    s.lon = lon;
    s.alt_ft = alt_ft;
    s.has_flight = has_flight;
    s.has_position = has_pos;
    return s;
}

class MemoryStorage : public StorageIO {
public:
    std::map<std::string, std::string> files;
    bool fail_writes = false;

    bool readFile(const char* path, std::string& out, bool* exists) override {
        auto it = files.find(path);
        if (it == files.end()) {
            if (exists) *exists = false;
            return false;
        }
        if (exists) *exists = true;
        out = it->second;
        return true;
    }

    bool writeFileAtomic(const char* path, const std::string& data) override {
        if (fail_writes) return false;
        files[path] = data;
        return true;
    }
};

class FakeProvider : public MessageProvider {
public:
    FakeProvider(const char* id,
                 const char* name,
                 bool default_enabled,
                 ProviderTier default_tier,
                 uint32_t default_poll_ms = 0)
        : meta_{id, name, "Fake provider", default_enabled, default_tier, "",
                {{"tag", "Tag", ConfigFieldType::STRING, "", "Optional tag", false, 0, false, 0}}},
          default_poll_ms_(default_poll_ms) {}

    const ProviderMetadata& getMetadata() const override { return meta_; }
    uint32_t getDefaultPollIntervalMs() const override { return default_poll_ms_; }

    FetchResult fetchData() override {
        fetch_calls++;
        return next_result;
    }

    std::vector<std::string> getMessages() const override { return messages; }

    void serializeConfig(JsonObject out) const override { out["tag"] = tag.c_str(); }

    bool applyConfig(JsonObjectConst in, std::string& error_out) override {
        if (in.containsKey("tag")) {
            const char* t = in["tag"];
            if (!t) {
                error_out = "tag must be string";
                return false;
            }
            tag = t;
        }
        return true;
    }

    ProviderStatus getStatus() const override {
        ProviderStatus s;
        s.healthy = (next_result != FetchResult::ERROR);
        s.message_count = messages.size();
        s.summary = tag;
        return s;
    }

    void resetState() override { reset_calls++; }
    void resetConfigToDefaults() override { tag = "default"; }

    ProviderMetadata meta_;
    uint32_t default_poll_ms_;
    std::vector<std::string> messages;
    FetchResult next_result = FetchResult::NO_CHANGE;
    int fetch_calls = 0;
    int reset_calls = 0;
    std::string tag = "default";
};

static bool test_scheduler_interrupt_and_rotation() {
    DisplayScheduler sched(6);
    FakeProvider i1("i1", "Int 1", true, ProviderTier::TIER_INTERRUPT);
    FakeProvider i2("i2", "Int 2", true, ProviderTier::TIER_INTERRUPT);
    FakeProvider r1("r1", "Rot 1", true, ProviderTier::TIER_ROTATION);
    FakeProvider r2("r2", "Rot 2", true, ProviderTier::TIER_ROTATION);

    sched.registerProvider(&i1);
    sched.registerProvider(&i2);
    sched.registerProvider(&r1);
    sched.registerProvider(&r2);

    DisplaySettings ds;
    ds.request_interval_ms = 5000;
    ds.message_cycle_interval_ms = 10000;
    ds.stale_time_ms = 20000;
    sched.setDisplaySettings(ds);

    // Idle initially -> emits blank once
    auto a = sched.tick(1000, false);
    CHECK(a.update_display);
    CHECK(a.text == "      ");

    // Repeated idle tick does not re-emit blank
    a = sched.tick(2000, false);
    CHECK(!a.update_display);

    // Populate rotation providers
    r1.messages = {"ROT1A", "ROT1B"};
    r1.next_result = FetchResult::UPDATE;
    r2.messages = {"ROT2"};
    r2.next_result = FetchResult::UPDATE;

    a = sched.tick(6000, false);
    CHECK(a.update_display);
    CHECK(a.text == "ROT1A ");
    CHECK(sched.getSnapshot(6000).active_provider_id == "r1");

    // Cycle within r1
    a = sched.tick(16000, false);
    CHECK(a.update_display);
    CHECK(a.text == "ROT1B ");

    // Interrupt preempts rotation immediately
    i2.messages = {"INT2"};
    i2.next_result = FetchResult::UPDATE;
    a = sched.tick(21000, false);
    CHECK(a.update_display);
    CHECK(a.text == "INT2  ");
    CHECK(sched.getSnapshot(21000).active_tier == ProviderTier::TIER_INTERRUPT);

    // Higher-priority interrupt preempts i2
    i1.messages = {"INT1A", "INT1B"};
    i1.next_result = FetchResult::UPDATE;
    a = sched.tick(26000, false);
    CHECK(a.update_display);
    CHECK(a.text == "INT1A ");

    // Truncation check (> 6 chars)
    i1.messages = {"ABCDEFGH"};
    i1.next_result = FetchResult::UPDATE;
    a = sched.tick(31000, false);
    CHECK(a.update_display);
    CHECK(a.text == "ABCDEF");

    // Clear both interrupts -> resumes rotation cleanly
    i1.messages.clear();
    i2.messages.clear();
    i1.next_result = FetchResult::UPDATE;
    i2.next_result = FetchResult::UPDATE;
    a = sched.tick(36000, false);
    CHECK(a.update_display);
    CHECK(sched.getSnapshot(36000).active_tier == ProviderTier::TIER_ROTATION);
    CHECK(a.text == "ROT1A ");

    // Advance past r1 (2 messages) to r2
    a = sched.tick(46000, false);
    CHECK(a.update_display && a.text == "ROT1B ");
    a = sched.tick(56000, false);
    CHECK(a.update_display && a.text == "ROT2  ");
    CHECK(sched.getSnapshot(56000).active_provider_id == "r2");

    // Wrap back to r1
    a = sched.tick(66000, false);
    CHECK(a.update_display && a.text == "ROT1A ");
    return true;
}

static bool test_scheduler_staleness_and_poll_overrides() {
    DisplayScheduler sched(6);
    FakeProvider p1("p1", "P1", true, ProviderTier::TIER_INTERRUPT);
    FakeProvider p2("p2", "P2", true, ProviderTier::TIER_INTERRUPT);
    sched.registerProvider(&p1);
    sched.registerProvider(&p2);

    DisplaySettings ds;
    ds.request_interval_ms = 5000;
    ds.stale_time_ms = 12000;
    sched.setDisplaySettings(ds);

    p1.messages = {"ONE"};
    p1.next_result = FetchResult::UPDATE;
    p2.messages = {"TWO"};
    p2.next_result = FetchResult::UPDATE;

    auto a = sched.tick(1000, false);
    CHECK(a.text == "ONE   ");

    // Set p1 poll override to 20s (effective stale becomes max(12s, 40s) = 40s)
    std::string err;
    std::vector<ProviderEntryConfig> cfgs = {
        makeEntry("p1", true, ProviderTier::TIER_INTERRUPT, 20000),
        makeEntry("p2", true, ProviderTier::TIER_INTERRUPT, 0),
    };
    CHECK(sched.applyProviderConfigs(cfgs, err));

    // At 6000, p1 is NOT due (override 20s), p2 IS due
    int p1_before = p1.fetch_calls;
    int p2_before = p2.fetch_calls;
    sched.tick(6000, false);
    CHECK(p1.fetch_calls == p1_before);
    CHECK(p2.fetch_calls == p2_before + 1);

    // Fail p1 at 21000 -> not stale yet (elapsed 20s <= 40s)
    p1.next_result = FetchResult::ERROR;
    sched.tick(21000, false);
    CHECK(!sched.getSnapshot(21000).providers[0].stale);

    // Fail p1 at 42000 -> now stale (41s > 40s) -> falls back to p2 ("TWO") without blanking!
    a = sched.tick(42000, false);
    CHECK(sched.getSnapshot(42000).providers[0].stale);
    CHECK(a.update_display && a.text == "TWO   ");

    // Recover p1 at 62000
    p1.next_result = FetchResult::NO_CHANGE;
    a = sched.tick(62000, false);
    CHECK(!sched.getSnapshot(62000).providers[0].stale);
    CHECK(a.update_display && a.text == "ONE   ");

    // Disable p1 calls resetState()
    cfgs[0].enabled = false;
    CHECK(sched.applyProviderConfigs(cfgs, err));
    CHECK(p1.reset_calls == 1);
    return true;
}

static bool test_config_store_roundtrip_and_forward_compat() {
    MemoryStorage io;
    std::string err;

    {
        DisplayScheduler sched(6);
        FakeProvider p1("p1", "P1", true, ProviderTier::TIER_INTERRUPT);
        FakeProvider p2("p2", "P2", true, ProviderTier::TIER_ROTATION);
        sched.registerProvider(&p1);
        sched.registerProvider(&p2);

        // Missing file succeeds with defaults
        CHECK(ConfigStore::load(io, sched, err));

        DisplaySettings ds;
        ds.request_interval_ms = 8000;
        ds.message_cycle_interval_ms = 25000;
        ds.stale_time_ms = 30000;
        ds.force_full_rotation = true;
        ds.timezone = "UTC0";
        sched.setDisplaySettings(ds);

        p1.tag = "custom-tag";
        std::vector<ProviderEntryConfig> cfgs = {
            makeEntry("p2", false, ProviderTier::TIER_INTERRUPT, 10000),
            makeEntry("p1", true, ProviderTier::TIER_ROTATION, 0),
        };
        CHECK(sched.applyProviderConfigs(cfgs, err));
        CHECK(ConfigStore::save(io, sched, err));
    }

    // Reload into scheduler that ALSO has a brand new provider p3
    {
        DisplayScheduler sched2(6);
        FakeProvider p1("p1", "P1", true, ProviderTier::TIER_INTERRUPT);
        FakeProvider p2("p2", "P2", true, ProviderTier::TIER_ROTATION);
        FakeProvider p3("p3", "P3 New", true, ProviderTier::TIER_ROTATION);
        sched2.registerProvider(&p1);
        sched2.registerProvider(&p2);
        sched2.registerProvider(&p3);

        CHECK(ConfigStore::load(io, sched2, err));
        CHECK(sched2.getDisplaySettings().request_interval_ms == 8000);
        CHECK(sched2.getDisplaySettings().message_cycle_interval_ms == 25000);
        CHECK(sched2.getDisplaySettings().force_full_rotation == true);
        CHECK(sched2.getDisplaySettings().timezone == "UTC0");
        CHECK(p1.tag == "custom-tag");

        auto cfgs = sched2.getProviderConfigs();
        CHECK(cfgs.size() == 3);
        CHECK(cfgs[0].id == "p2" && !cfgs[0].enabled && cfgs[0].tier == ProviderTier::TIER_INTERRUPT);
        CHECK(cfgs[1].id == "p1" && cfgs[1].enabled && cfgs[1].tier == ProviderTier::TIER_ROTATION);
        CHECK(cfgs[2].id == "p3" && cfgs[2].enabled && cfgs[2].tier == ProviderTier::TIER_ROTATION);

        // API serialization includes schema
        DynamicJsonDocument api_doc(4096);
        ConfigStore::serializeConfigForApi(sched2, api_doc);
        CHECK(api_doc["providers"].size() == 3);
        CHECK(api_doc["providers"][0]["schema"].size() == 1);

        // Validation rejects out-of-range settings
        StaticJsonDocument<256> bad_doc;
        bad_doc["request_interval_ms"] = 100;
        DisplaySettings tmp = sched2.getDisplaySettings();
        CHECK(!ConfigStore::parseAndValidateDisplaySettings(bad_doc.as<JsonObjectConst>(), tmp, err));

        // Reset restores defaults
        CHECK(ConfigStore::resetToDefaults(io, sched2, err));
        CHECK(sched2.getDisplaySettings().request_interval_ms == 5000);
        CHECK(p1.tag == "default");
        CHECK(sched2.getProviderConfigs()[0].id == "p1");
    }
    return true;
}

static bool test_manual_provider() {
    uint32_t fake_now = 1000;
    ManualMessageProvider manual([&fake_now]() { return fake_now; });
    std::string err;

    CHECK(manual.getMessages().empty());
    CHECK(!manual.setOverride({"", ""}, 0, fake_now, err));
    CHECK(manual.setOverride({"HELLO", "WORLD"}, 10, fake_now, err));
    CHECK(manual.fetchData() == FetchResult::UPDATE);
    CHECK(manual.getMessages().size() == 2);
    CHECK(manual.getOverrideInfo(fake_now + 3000).remaining_seconds == 7);

    fake_now = 5000;
    CHECK(manual.fetchData() == FetchResult::NO_CHANGE);

    fake_now = 11000;  // past 10s expiry
    CHECK(manual.fetchData() == FetchResult::UPDATE);
    CHECK(manual.getMessages().empty());
    CHECK(!manual.getOverrideInfo(fake_now).active);

    // Indefinite override cleared manually
    CHECK(manual.setOverride({"STAY"}, 0, fake_now, err));
    CHECK(manual.fetchData() == FetchResult::UPDATE);
    manual.clearOverride();
    CHECK(manual.fetchData() == FetchResult::UPDATE);
    CHECK(manual.getMessages().empty());
    return true;
}

static bool test_timed_store_and_provider() {
    MemoryStorage io;
    TimedMessageStore store;
    std::string err;
    uint32_t id1 = 0, id2 = 0;

    CHECK(store.add(makeTimed("Later", 1700001000, 120, {"LATER"}), id1, err, &io));
    CHECK(store.add(makeTimed("Soon", 1700000100, 60, {"SOON1", "SOON2"}), id2, err, &io));
    CHECK(store.list().size() == 2);
    CHECK(store.list()[0].label == "Soon");  // sorted by start_time

    // Corrupt NDJSON line tolerance
    io.files[TimedMessageStore::TIMED_MESSAGES_PATH] += "{bad json line\n\n";
    TimedMessageStore reloaded;
    CHECK(reloaded.load(io));
    CHECK(reloaded.list().size() == 2);

    // TimedMessageProvider guards unsynced NTP
    time_t fake_epoch = 1000;
    TimedMessageProvider provider(reloaded, [&fake_epoch]() { return fake_epoch; }, []() { return 5000; });
    CHECK(provider.fetchData() == FetchResult::NO_CHANGE);
    CHECK(provider.getStatus().summary == "Waiting for NTP sync");

    // Active window match
    fake_epoch = 1700000120;
    CHECK(provider.fetchData() == FetchResult::UPDATE);
    CHECK(provider.getMessages().size() == 2);
    CHECK(provider.getMessages()[0] == "SOON1");

    // Clear expired
    CHECK(reloaded.removeExpired(1700000200, &io) == 1);
    CHECK(reloaded.list().size() == 1);

    // 400-entry bulk import stress test
    std::vector<TimedMessage> batch;
    for (int i = 0; i < 400; i++) {
        batch.push_back(makeTimed("E" + std::to_string(i), 1800000000 + i * 300, 240, {"TST NZ"}));
    }
    size_t imported = 0;
    CHECK(reloaded.importBatch(batch, true, imported, err, &io));
    CHECK(imported == 400);
    TimedMessageStore reloaded400;
    CHECK(reloaded400.load(io));
    CHECK(reloaded400.list().size() == 400);
    return true;
}

static time_t make_utc(int year, int mon, int mday, int hour, int min, int sec) {
    struct tm t;
    memset(&t, 0, sizeof(t));
    t.tm_year = year - 1900;
    t.tm_mon = mon - 1;
    t.tm_mday = mday;
    t.tm_hour = hour;
    t.tm_min = min;
    t.tm_sec = sec;
    return timegm(&t);
}

static bool test_santa_tracker_provider() {
    time_t fake_epoch = make_utc(2025, 12, 24, 12, 0, 0);
    uint32_t fake_ms = 0;
    SantaTrackerProvider santa([&fake_epoch]() { return fake_epoch; },
                               [&fake_ms]() { return fake_ms; });

    CHECK(SANTA_STOP_COUNT == 360);

    // Exact start (2025)
    CHECK(santa.fetchData() == FetchResult::UPDATE);
    CHECK(santa.getMessages().size() == 1 && santa.getMessages()[0] == "GIS NZ");

    // Exact end stop (2026 — proves annual recurrence!)
    fake_epoch = make_utc(2026, 12, 25, 11, 56, 0);
    CHECK(santa.fetchData() == FetchResult::UPDATE);
    CHECK(santa.getMessages().size() == 1 && santa.getMessages()[0] == "RAR CK");

    // Outside Dec 24-25 UTC
    fake_epoch = make_utc(2026, 12, 25, 12, 0, 1);
    CHECK(santa.fetchData() == FetchResult::UPDATE);
    CHECK(santa.getMessages().empty());

    fake_epoch = make_utc(2026, 7, 1, 0, 0, 0);
    CHECK(santa.fetchData() == FetchResult::NO_CHANGE);
    CHECK(santa.getMessages().empty());

    // Preview mode cycles stops even in July
    StaticJsonDocument<128> cfg;
    cfg["preview_mode"] = true;
    cfg["preview_step_seconds"] = 10;
    std::string err;
    CHECK(santa.applyConfig(cfg.as<JsonObjectConst>(), err));
    fake_ms = 0;
    CHECK(santa.fetchData() == FetchResult::UPDATE);
    CHECK(santa.getMessages()[0] == "GIS NZ");
    fake_ms = 10000;
    CHECK(santa.fetchData() == FetchResult::UPDATE);
    CHECK(santa.getMessages()[0] == "NAN FJ");
    return true;
}

static bool test_flight_filter() {
    FlightConfig cfg;
    CHECK(trimCallsign("  QFA401  ") == "QFA401");
    CHECK(isCommercialCallsign("QFA401"));
    CHECK(isCommercialCallsign("VOZ1"));
    CHECK(!isCommercialCallsign("VHABC"));
    CHECK(!isCommercialCallsign("N12345"));

    std::vector<AircraftSample> samples = {
        // Closer private plane
        makeAircraft("abc1", "VHXYZ ", -33.9430, 151.2562, 3000),
        // Slightly farther commercial plane -> preferred!
        makeAircraft("abc2", "QFA401 ", -33.9500, 151.2562, 4000),
        // Too high
        makeAircraft("abc3", "QFA999", -33.9429, 151.2562, 12000),
        // Low altitude & outside low_max_distance_km (1.0km)
        makeAircraft("abc4", "VOZ222", -33.9560, 151.2562, 500),
    };
    SelectedFlight best = selectBestFlight(samples, cfg);
    CHECK(best.found);
    CHECK(best.callsign == "QFA401");

    // Without commercial preference, closer plane wins
    cfg.prefer_commercial = false;
    best = selectBestFlight(samples, cfg);
    CHECK(best.found && best.callsign == "VHXYZ");

    // Empty airspace
    best = selectBestFlight({}, cfg);
    CHECK(!best.found);
    return true;
}

static bool test_clock_provider() {
    setenv("TZ", "UTC0", 1);
    tzset();
    time_t fake_epoch = make_utc(2026, 12, 26, 14, 35, 0);
    ClockProvider clock([&fake_epoch]() { return fake_epoch; }, []() { return 1000; });

    CHECK(!clock.getMetadata().default_enabled);
    CHECK(clock.getMetadata().default_tier == ProviderTier::TIER_ROTATION);

    CHECK(clock.fetchData() == FetchResult::UPDATE);
    CHECK(clock.getMessages().size() == 1);
    CHECK(clock.getMessages()[0] == "14.35 ");

    StaticJsonDocument<128> cfg;
    cfg["format_24h"] = false;
    cfg["show_date"] = true;
    std::string err;
    CHECK(clock.applyConfig(cfg.as<JsonObjectConst>(), err));
    CHECK(clock.fetchData() == FetchResult::UPDATE);
    CHECK(clock.getMessages().size() == 2);
    CHECK(clock.getMessages()[0] == " 2.35P");
    CHECK(clock.getMessages()[1] == "DEC 26");

    // Validate all characters exist on 40-flap spool
    const std::string valid = " abcdefghijklmnopqrstuvwxyz0123456789.,'";
    for (const auto& msg : clock.getMessages()) {
        for (char c : msg) {
            char lc = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
            CHECK(valid.find(lc) != std::string::npos);
        }
    }
    return true;
}

int main() {
    printf("Running splitflap native unit tests...\n");
    RUN_TEST(test_scheduler_interrupt_and_rotation);
    RUN_TEST(test_scheduler_staleness_and_poll_overrides);
    RUN_TEST(test_config_store_roundtrip_and_forward_compat);
    RUN_TEST(test_manual_provider);
    RUN_TEST(test_timed_store_and_provider);
    RUN_TEST(test_santa_tracker_provider);
    RUN_TEST(test_flight_filter);
    RUN_TEST(test_clock_provider);
    printf("\nSummary: %d/%d passed\n", g_tests_run - g_tests_failed, g_tests_run);
    return g_tests_failed == 0 ? 0 : 1;
}
