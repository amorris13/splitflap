/*
   Copyright 2021 Scott Bezek and the splitflap contributors

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

       http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.
*/
#if HTTP
#include "http_task.h"

#include <esp_system.h>
#include <stdio.h>
#include <time.h>

#include "../core/semaphore_guard.h"

static const char* moduleStateToString(State s) {
    switch (s) {
        case NORMAL:
            return "NORMAL";
        case PANIC:
            return "PANIC";
        case STATE_DISABLED:
            return "DISABLED";
        case LOOK_FOR_HOME:
            return "HOMING";
        case SENSOR_ERROR:
            return "SENSOR_ERROR";
        default:
            return "UNKNOWN";
    }
}

HTTPTask::HTTPTask(SplitflapTask& splitflap_task,
                   DisplayTask& display_task,
                   WiFiManager& wifi_manager,
                   Logger& logger,
                   const uint8_t task_core)
    : Task("HTTP", 10240, 1, task_core),
      splitflap_task_(splitflap_task),
      display_task_(display_task),
      wifi_manager_(wifi_manager),
      logger_(logger),
      config_mutex_(xSemaphoreCreateMutex()),
      scheduler_(NUM_MODULES),
      manual_provider_(),
      timed_provider_(timed_store_),
      santa_provider_(),
      flight_provider_(display_task, logger),
      clock_provider_() {
    assert(config_mutex_ != NULL);
}

HTTPTask::~HTTPTask() {
    if (config_mutex_ != NULL) {
        vSemaphoreDelete(config_mutex_);
    }
}

void HTTPTask::init() {
    SemaphoreGuard lock(config_mutex_);
    if (initialized_) {
        return;
    }

    if (!storage_.begin()) {
        logger_.log("Warning: SPIFFS mount failed; running with in-memory defaults");
    }

    // Register providers in default priority / rotation order.
    // Future data sources can simply be registered here and auto-appear in the web UI.
    scheduler_.registerProvider(&manual_provider_);
    scheduler_.registerProvider(&timed_provider_);
    scheduler_.registerProvider(&santa_provider_);
    scheduler_.registerProvider(&flight_provider_);
    scheduler_.registerProvider(&clock_provider_);

    if (storage_.isMounted()) {
        if (!timed_store_.load(storage_)) {
            logger_.log("Warning: failed to load /timed_msgs.json");
        }
        std::string err;
        if (!ConfigStore::load(storage_, scheduler_, err)) {
            char buf[200];
            snprintf(buf, sizeof(buf), "Config load warning: %s", err.c_str());
            logger_.log(buf);
        }
    }

    wifi_manager_.applyTimezone(scheduler_.getDisplaySettings().timezone.c_str());
    initialized_ = true;
}

void HTTPTask::notifyWake(bool force_poll, bool force_redraw) {
    {
        SemaphoreGuard lock(config_mutex_);
        if (force_poll) {
            force_poll_ = true;
        }
        if (force_redraw) {
            force_redraw_ = true;
        }
    }
    TaskHandle_t handle = getHandle();
    if (handle != NULL) {
        xTaskNotifyGive(handle);
    }
}

void HTTPTask::updateTftStatus(const SchedulerSnapshot& snap) {
    char buf[96];

    if (wifi_manager_.isTimeSynced()) {
        time_t now = 0;
        time(&now);
        struct tm lt;
        localtime_r(&now, &lt);
        if (snap.is_blank) {
            snprintf(buf, sizeof(buf), "Idle | %02d:%02d:%02d", lt.tm_hour, lt.tm_min, lt.tm_sec);
        } else {
            snprintf(buf, sizeof(buf), "%s | %02d:%02d", snap.active_provider_name.c_str(),
                     lt.tm_hour, lt.tm_min);
        }
    } else {
        snprintf(buf, sizeof(buf), "%s (no NTP)",
                 snap.is_blank ? "Idle" : snap.active_provider_name.c_str());
    }
    display_task_.setMessage(0, String(buf));

    String wifi_status;
    switch (WiFi.status()) {
        case WL_IDLE_STATUS:
            wifi_status = "Idle";
            break;
        case WL_NO_SSID_AVAIL:
            wifi_status = "No SSID";
            break;
        case WL_CONNECTED:
            wifi_status = String(WiFi.SSID()) + " " + WiFi.localIP().toString();
            break;
        case WL_CONNECT_FAILED:
            wifi_status = "Connect failed";
            break;
        case WL_CONNECTION_LOST:
            wifi_status = "Connection lost";
            break;
        case WL_DISCONNECTED:
            wifi_status = "Disconnected";
            break;
        default:
            wifi_status = "Unknown";
            break;
    }
    display_task_.setMessage(1, String("Wifi: ") + wifi_status);

    if (!snap.is_blank && !snap.active_provider_id.empty()) {
        for (const auto& p : snap.providers) {
            if (p.id == snap.active_provider_id && !p.summary.empty()) {
                display_task_.setMessage(2, String(p.summary.c_str()));
                return;
            }
        }
    }
    snprintf(buf, sizeof(buf), "http://%s.local", wifi_manager_.getHostname());
    display_task_.setMessage(2, String(buf));
}

void HTTPTask::run() {
    if (!initialized_) {
        init();
    }

    while (!wifi_manager_.connect()) {
        delay(10000);
    }

    while (1) {
        // Wait up to 250ms, waking immediately on UI config/manual/refresh changes
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(250));

        uint32_t now_ms = millis();
        struct FetchEntry {
            std::string id;
            FetchResult result;
            uint32_t done_ms;
        };
        std::vector<MessageProvider*> network_providers;
        std::vector<FetchEntry> results;
        bool force_redraw = false;
        {
            SemaphoreGuard lock(config_mutex_);
            bool force_poll = force_poll_;
            force_redraw = force_redraw_;
            force_poll_ = false;
            force_redraw_ = false;
            std::vector<MessageProvider*> due_providers =
                scheduler_.collectDueProviders(now_ms, force_poll);
            results.reserve(due_providers.size());
            for (MessageProvider* provider : due_providers) {
                if (provider->isNetworkBound()) {
                    network_providers.push_back(provider);
                } else {
                    // Local providers are fast and share state mutated by WebServerTask under config_mutex_
                    FetchResult res = provider->fetchData();
                    results.push_back({provider->getMetadata().id, res, millis()});
                }
            }
        }

        // Run network-bound provider fetches outside config_mutex_ so HTTP requests never stall the web UI
        for (MessageProvider* provider : network_providers) {
            FetchResult res = provider->fetchData();
            results.push_back({provider->getMetadata().id, res, millis()});
        }

        SchedulerAction action;
        SchedulerSnapshot snap;
        bool update_tft = false;
        {
            SemaphoreGuard lock(config_mutex_);
            for (const auto& r : results) {
                scheduler_.recordFetchResult(r.id, r.result, r.done_ms);
            }
            uint32_t eval_ms = millis();
            action = scheduler_.evaluateDisplay(eval_ms, force_redraw);
            if (static_cast<uint32_t>(eval_ms - last_tft_update_ms_) >= 1000 ||
                action.update_display) {
                snap = scheduler_.getSnapshot(eval_ms);
                last_tft_update_ms_ = eval_ms;
                update_tft = true;
            }
        }

        if (action.update_display) {
            log_d("Display update: '%s' (full_rot=%d)", action.text.c_str(),
                  action.force_full_rotation ? 1 : 0);
            splitflap_task_.showString(action.text.c_str(), NUM_MODULES,
                                       action.force_full_rotation);
        }

        if (update_tft) {
            updateTftStatus(snap);
        }
    }
}

void HTTPTask::writeStatusJson(JsonDocument& out) {
    out.clear();

    uint32_t now_ms = millis();
    SchedulerSnapshot snap;
    ManualOverrideInfo manual_info;
    std::string tz;
    {
        SemaphoreGuard lock(config_mutex_);
        snap = scheduler_.getSnapshot(now_ms);
        manual_info = manual_provider_.getOverrideInfo(now_ms);
        tz = scheduler_.getDisplaySettings().timezone;
    }

    SplitflapState hw = splitflap_task_.getState();

    out["hostname"] = wifi_manager_.getHostname();
    out["ip"] = WiFi.localIP().toString().c_str();
    out["ssid"] = WiFi.SSID().c_str();
    out["rssi"] = WiFi.RSSI();
    out["uptime_seconds"] = now_ms / 1000UL;
    out["free_heap"] = ESP.getFreeHeap();
    out["min_free_heap"] = ESP.getMinFreeHeap();
    out["num_modules"] = NUM_MODULES;
    out["spiffs_mounted"] = storage_.isMounted();
    out["time_synced"] = wifi_manager_.isTimeSynced();
    out["timezone"] = tz.c_str();

    time_t now_epoch = 0;
    time(&now_epoch);
    out["epoch_seconds"] = static_cast<int64_t>(now_epoch);
    if (wifi_manager_.isTimeSynced()) {
        struct tm lt;
        localtime_r(&now_epoch, &lt);
        char tbuf[32];
        strftime(tbuf, sizeof(tbuf), "%Y-%m-%d %H:%M:%S", &lt);
        out["local_time"] = tbuf;
    } else {
        out["local_time"] = "";
    }

    char valid_flaps_str[NUM_FLAPS + 1];
    for (int i = 0; i < NUM_FLAPS; i++) {
        valid_flaps_str[i] = static_cast<char>(flaps[i]);
    }
    valid_flaps_str[NUM_FLAPS] = '\0';
    out["valid_flaps"] = valid_flaps_str;

    JsonObject sched = out.createNestedObject("scheduler");
    sched["active_provider_id"] = snap.active_provider_id.c_str();
    sched["active_provider_name"] = snap.active_provider_name.c_str();
    sched["active_tier"] = providerTierToString(snap.active_tier);
    sched["current_message"] = snap.current_message.c_str();
    sched["current_message_index"] = snap.current_message_index;
    sched["total_messages"] = snap.total_messages;
    sched["is_blank"] = snap.is_blank;

    JsonObject man = out.createNestedObject("manual");
    man["active"] = manual_info.active;
    man["duration_seconds"] = manual_info.duration_seconds;
    man["remaining_seconds"] = manual_info.remaining_seconds;
    JsonArray man_msgs = man.createNestedArray("messages");
    for (const auto& m : manual_info.messages) {
        man_msgs.add(m.c_str());
    }

    JsonArray provs = out.createNestedArray("providers");
    for (const auto& p : snap.providers) {
        JsonObject po = provs.createNestedObject();
        po["id"] = p.id.c_str();
        po["name"] = p.name.c_str();
        po["enabled"] = p.enabled;
        po["tier"] = providerTierToString(p.tier);
        po["poll_interval_ms"] = p.poll_interval_ms;
        po["active"] = p.active;
        po["healthy"] = p.healthy;
        po["stale"] = p.stale;
        po["last_error"] = p.last_error.c_str();
        po["summary"] = p.summary.c_str();
        po["message_count"] = p.message_count;
        po["has_fetched"] = p.has_fetched;
        po["last_fetch_ago_ms"] = p.last_fetch_ago_ms;
    }

    char current_chars[NUM_MODULES + 1];
    JsonArray mods = out.createNestedArray("modules");
    for (uint8_t i = 0; i < NUM_MODULES; i++) {
        const SplitflapModuleState& ms = hw.modules[i];
        char ch = (ms.flap_index < NUM_FLAPS) ? static_cast<char>(flaps[ms.flap_index]) : ' ';
        current_chars[i] = ch;
        char cstr[2] = {ch, '\0'};
        JsonObject mo = mods.createNestedObject();
        mo["i"] = i;
        mo["c"] = cstr;
        mo["s"] = moduleStateToString(ms.state);
        mo["m"] = ms.moving;
        mo["mh"] = ms.count_missed_home;
        mo["uh"] = ms.count_unexpected_home;
    }
    current_chars[NUM_MODULES] = '\0';
    out["current_text"] = current_chars;
}

void HTTPTask::writeConfigJson(JsonDocument& out) {
    uint32_t now_ms = millis();
    SemaphoreGuard lock(config_mutex_);
    ConfigStore::serializeConfigForApi(scheduler_, out);
    ManualOverrideInfo manual_info = manual_provider_.getOverrideInfo(now_ms);
    JsonObject man = out.createNestedObject("manual");
    man["active"] = manual_info.active;
    man["duration_seconds"] = manual_info.duration_seconds;
    man["remaining_seconds"] = manual_info.remaining_seconds;
    JsonArray man_msgs = man.createNestedArray("messages");
    for (const auto& m : manual_info.messages) {
        man_msgs.add(m.c_str());
    }
}

bool HTTPTask::updateDisplaySettings(JsonObjectConst in, std::string& error_out) {
    std::string new_tz;
    {
        SemaphoreGuard lock(config_mutex_);
        DisplaySettings next = scheduler_.getDisplaySettings();
        if (!ConfigStore::parseAndValidateDisplaySettings(in, next, error_out)) {
            return false;
        }
        DisplaySettings prev = scheduler_.getDisplaySettings();
        scheduler_.setDisplaySettings(next);
        if (!ConfigStore::save(storage_, scheduler_, error_out)) {
            scheduler_.setDisplaySettings(prev);
            return false;
        }
        new_tz = next.timezone;
    }
    wifi_manager_.applyTimezone(new_tz.c_str());
    notifyWake(true, false);
    return true;
}

bool HTTPTask::updateProviders(JsonObjectConst in, std::string& error_out) {
    if (!in.containsKey("providers") || !in["providers"].is<JsonArrayConst>()) {
        error_out = "Request body must contain a 'providers' array";
        return false;
    }
    {
        SemaphoreGuard lock(config_mutex_);
        std::vector<ProviderEntryConfig> prev = scheduler_.getProviderConfigs();
        std::vector<ProviderEntryConfig> entries;
        if (!ConfigStore::parseProviderEntries(in["providers"].as<JsonArrayConst>(), entries,
                                               error_out)) {
            return false;
        }
        if (!scheduler_.applyProviderConfigs(entries, error_out)) {
            return false;
        }
        if (!ConfigStore::save(storage_, scheduler_, error_out)) {
            std::string ignore_err;
            scheduler_.applyProviderConfigs(prev, ignore_err);
            return false;
        }
    }
    notifyWake(true, false);
    return true;
}

bool HTTPTask::updateProviderSettings(const std::string& id,
                                      JsonObjectConst in,
                                      std::string& error_out) {
    {
        SemaphoreGuard lock(config_mutex_);
        MessageProvider* provider = scheduler_.findProvider(id);
        if (!provider) {
            error_out = "Unknown provider id";
            return false;
        }
        if (!provider->applyConfig(in, error_out)) {
            return false;
        }
        if (!ConfigStore::save(storage_, scheduler_, error_out)) {
            return false;
        }
    }
    notifyWake(true, false);
    return true;
}

bool HTTPTask::resetConfigToDefaults(std::string& error_out) {
    std::string tz;
    {
        SemaphoreGuard lock(config_mutex_);
        if (!ConfigStore::resetToDefaults(storage_, scheduler_, error_out)) {
            return false;
        }
        tz = scheduler_.getDisplaySettings().timezone;
    }
    wifi_manager_.applyTimezone(tz.c_str());
    notifyWake(true, true);
    return true;
}

bool HTTPTask::setManualOverride(const std::vector<std::string>& messages,
                                 uint32_t duration_seconds,
                                 std::string& error_out) {
    {
        SemaphoreGuard lock(config_mutex_);
        if (!manual_provider_.setOverride(messages, duration_seconds, millis(), error_out)) {
            return false;
        }
    }
    notifyWake(true, false);
    return true;
}

void HTTPTask::clearManualOverride() {
    {
        SemaphoreGuard lock(config_mutex_);
        manual_provider_.clearOverride();
    }
    notifyWake(true, false);
}

std::vector<TimedMessage> HTTPTask::snapshotTimedMessages() {
    SemaphoreGuard lock(config_mutex_);
    return timed_store_.list();
}

bool HTTPTask::addTimedMessage(const TimedMessage& msg, uint32_t& out_id, std::string& error_out) {
    {
        SemaphoreGuard lock(config_mutex_);
        if (!timed_store_.add(msg, out_id, error_out, storage_.isMounted() ? &storage_ : nullptr)) {
            return false;
        }
    }
    notifyWake(true, false);
    return true;
}

bool HTTPTask::updateTimedMessage(const TimedMessage& msg, std::string& error_out) {
    {
        SemaphoreGuard lock(config_mutex_);
        if (!timed_store_.update(msg, error_out, storage_.isMounted() ? &storage_ : nullptr)) {
            return false;
        }
    }
    notifyWake(true, false);
    return true;
}

bool HTTPTask::deleteTimedMessage(uint32_t id) {
    bool removed = false;
    {
        SemaphoreGuard lock(config_mutex_);
        removed = timed_store_.remove(id, storage_.isMounted() ? &storage_ : nullptr);
    }
    if (removed) {
        notifyWake(true, false);
    }
    return removed;
}

size_t HTTPTask::deleteExpiredTimedMessages() {
    size_t removed = 0;
    time_t now_epoch = 0;
    time(&now_epoch);
    {
        SemaphoreGuard lock(config_mutex_);
        removed = timed_store_.removeExpired(static_cast<int64_t>(now_epoch),
                                             storage_.isMounted() ? &storage_ : nullptr);
    }
    if (removed > 0) {
        notifyWake(true, false);
    }
    return removed;
}

void HTTPTask::deleteAllTimedMessages() {
    {
        SemaphoreGuard lock(config_mutex_);
        timed_store_.removeAll(storage_.isMounted() ? &storage_ : nullptr);
    }
    notifyWake(true, false);
}

bool HTTPTask::importTimedMessages(const std::vector<TimedMessage>& msgs,
                                   bool replace,
                                   size_t& imported_count,
                                   std::string& error_out) {
    {
        SemaphoreGuard lock(config_mutex_);
        if (!timed_store_.importBatch(msgs, replace, imported_count, error_out,
                                      storage_.isMounted() ? &storage_ : nullptr)) {
            return false;
        }
    }
    notifyWake(true, false);
    return true;
}

void HTTPTask::requestRefresh() {
    notifyWake(true, false);
}

void HTTPTask::triggerRehome() {
    splitflap_task_.resetAll();
    notifyWake(false, true);
}
#endif
