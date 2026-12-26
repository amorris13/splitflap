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
#include "config_store.h"

#include <vector>

constexpr const char* ConfigStore::CONFIG_PATH;
constexpr int ConfigStore::CONFIG_VERSION;

bool ConfigStore::parseAndValidateDisplaySettings(JsonObjectConst in,
                                                  DisplaySettings& settings,
                                                  std::string& error_out) {
    DisplaySettings next = settings;

    if (in.containsKey("request_interval_ms")) {
        if (!in["request_interval_ms"].is<uint32_t>() && !in["request_interval_ms"].is<int>()) {
            error_out = "request_interval_ms must be an integer";
            return false;
        }
        int64_t val = in["request_interval_ms"].as<int64_t>();
        if (val < 1000 || val > 300000) {
            error_out = "request_interval_ms must be between 1000 and 300000";
            return false;
        }
        next.request_interval_ms = static_cast<uint32_t>(val);
    }

    if (in.containsKey("message_cycle_interval_ms")) {
        if (!in["message_cycle_interval_ms"].is<uint32_t>() &&
            !in["message_cycle_interval_ms"].is<int>()) {
            error_out = "message_cycle_interval_ms must be an integer";
            return false;
        }
        int64_t val = in["message_cycle_interval_ms"].as<int64_t>();
        if (val < 2000 || val > 3600000) {
            error_out = "message_cycle_interval_ms must be between 2000 and 3600000";
            return false;
        }
        next.message_cycle_interval_ms = static_cast<uint32_t>(val);
    }

    if (in.containsKey("stale_time_ms")) {
        if (!in["stale_time_ms"].is<uint32_t>() && !in["stale_time_ms"].is<int>()) {
            error_out = "stale_time_ms must be an integer";
            return false;
        }
        int64_t val = in["stale_time_ms"].as<int64_t>();
        if (val < 5000 || val > 3600000) {
            error_out = "stale_time_ms must be between 5000 and 3600000";
            return false;
        }
        next.stale_time_ms = static_cast<uint32_t>(val);
    }

    if (in.containsKey("force_full_rotation")) {
        if (!in["force_full_rotation"].is<bool>()) {
            error_out = "force_full_rotation must be a boolean";
            return false;
        }
        next.force_full_rotation = in["force_full_rotation"].as<bool>();
    }

    if (in.containsKey("timezone")) {
        const char* tz = in["timezone"];
        if (!tz || tz[0] == '\0') {
            error_out = "timezone must be a non-empty POSIX TZ string";
            return false;
        }
        std::string tz_str(tz);
        if (tz_str.size() > 64) {
            error_out = "timezone string is too long";
            return false;
        }
        next.timezone = tz_str;
    }

    settings = next;
    return true;
}

bool ConfigStore::parseProviderEntries(JsonArrayConst in,
                                       std::vector<ProviderEntryConfig>& out,
                                       std::string& error_out) {
    out.clear();
    for (JsonVariantConst item : in) {
        JsonObjectConst obj = item.as<JsonObjectConst>();
        if (obj.isNull()) {
            error_out = "Each provider entry must be an object";
            return false;
        }
        const char* id = obj["id"];
        if (!id || id[0] == '\0') {
            error_out = "Provider entry missing id";
            return false;
        }
        ProviderEntryConfig cfg;
        cfg.id = id;
        cfg.enabled = obj["enabled"] | true;

        const char* tier_str = obj["tier"] | "interrupt";
        if (!parseProviderTier(tier_str, cfg.tier)) {
            error_out = std::string("Invalid tier for provider ") + cfg.id;
            return false;
        }

        if (obj.containsKey("poll_interval_ms")) {
            int64_t val = obj["poll_interval_ms"].as<int64_t>();
            if (val != 0 && (val < 500 || val > 3600000)) {
                error_out = "poll_interval_ms must be 0 or between 500 and 3600000";
                return false;
            }
            cfg.poll_interval_ms = static_cast<uint32_t>(val);
        }
        out.push_back(cfg);
    }
    return true;
}

void ConfigStore::serializeDisplaySettings(const DisplaySettings& settings, JsonObject out) {
    out["request_interval_ms"] = settings.request_interval_ms;
    out["message_cycle_interval_ms"] = settings.message_cycle_interval_ms;
    out["stale_time_ms"] = settings.stale_time_ms;
    out["force_full_rotation"] = settings.force_full_rotation;
    out["timezone"] = settings.timezone.c_str();
}

void ConfigStore::serializeConfigForApi(const DisplayScheduler& scheduler, JsonDocument& out) {
    out.clear();
    out["version"] = CONFIG_VERSION;
    serializeDisplaySettings(scheduler.getDisplaySettings(), out.createNestedObject("display"));

    JsonArray providers_arr = out.createNestedArray("providers");
    std::vector<ProviderEntryConfig> configs = scheduler.getProviderConfigs();
    for (const auto& cfg : configs) {
        MessageProvider* provider = scheduler.findProvider(cfg.id);
        if (!provider) {
            continue;
        }
        const ProviderMetadata& meta = provider->getMetadata();
        JsonObject p = providers_arr.createNestedObject();
        p["id"] = meta.id;
        p["name"] = meta.name;
        p["description"] = meta.description;
        p["enabled"] = cfg.enabled;
        p["tier"] = providerTierToString(cfg.tier);
        p["poll_interval_ms"] = cfg.poll_interval_ms;
        p["default_poll_interval_ms"] = provider->getDefaultPollIntervalMs();
        p["custom_ui"] = meta.custom_ui ? meta.custom_ui : "";

        JsonArray schema_arr = p.createNestedArray("schema");
        for (const auto& field : meta.schema) {
            JsonObject f = schema_arr.createNestedObject();
            f["key"] = field.key;
            f["label"] = field.label;
            f["type"] = configFieldTypeToString(field.type);
            if (field.unit && field.unit[0] != '\0') {
                f["unit"] = field.unit;
            }
            if (field.hint && field.hint[0] != '\0') {
                f["hint"] = field.hint;
            }
            if (field.has_min) {
                f["min"] = field.min_val;
            }
            if (field.has_max) {
                f["max"] = field.max_val;
            }
        }

        JsonObject settings_obj = p.createNestedObject("settings");
        provider->serializeConfig(settings_obj);
    }
}

bool ConfigStore::load(StorageIO& io, DisplayScheduler& scheduler, std::string& error_out) {
    std::string raw;
    bool exists = false;
    if (!io.readFile(CONFIG_PATH, raw, &exists)) {
        if (!exists) {
            // No saved config yet; keep defaults.
            return true;
        }
        error_out = "Failed to read config file";
        return false;
    }

    DynamicJsonDocument doc(8192);
    DeserializationError err = deserializeJson(doc, raw.c_str());
    if (err) {
        error_out = std::string("Failed to parse config JSON: ") + err.c_str();
        return false;
    }

    JsonObjectConst root = doc.as<JsonObjectConst>();
    if (root.isNull()) {
        error_out = "Config root must be a JSON object";
        return false;
    }

    if (root.containsKey("display")) {
        DisplaySettings display = scheduler.getDisplaySettings();
        JsonObjectConst d = root["display"].as<JsonObjectConst>();
        if (!d.isNull()) {
            std::string display_err;
            if (parseAndValidateDisplaySettings(d, display, display_err)) {
                scheduler.setDisplaySettings(display);
            } else {
                error_out = display_err;
            }
        }
    }

    if (root.containsKey("providers")) {
        JsonArrayConst arr = root["providers"].as<JsonArrayConst>();
        if (!arr.isNull()) {
            std::vector<ProviderEntryConfig> entries;
            std::string parse_err;
            if (parseProviderEntries(arr, entries, parse_err)) {
                std::string apply_err;
                scheduler.applyProviderConfigs(entries, apply_err);
                if (!apply_err.empty() && error_out.empty()) {
                    error_out = apply_err;
                }
            } else if (error_out.empty()) {
                error_out = parse_err;
            }

            // Apply per-provider settings individually so one bad provider config doesn't wipe others
            for (JsonVariantConst item : arr) {
                JsonObjectConst obj = item.as<JsonObjectConst>();
                if (obj.isNull()) {
                    continue;
                }
                const char* id = obj["id"];
                if (!id) {
                    continue;
                }
                MessageProvider* provider = scheduler.findProvider(id);
                if (provider && obj.containsKey("settings")) {
                    JsonObjectConst settings_obj = obj["settings"].as<JsonObjectConst>();
                    if (!settings_obj.isNull()) {
                        std::string prov_err;
                        if (!provider->applyConfig(settings_obj, prov_err) && error_out.empty()) {
                            error_out = std::string(id) + ": " + prov_err;
                        }
                    }
                }
            }
        }
    }

    return error_out.empty();
}

bool ConfigStore::save(StorageIO& io, const DisplayScheduler& scheduler, std::string& error_out) {
    DynamicJsonDocument doc(8192);
    doc["version"] = CONFIG_VERSION;
    serializeDisplaySettings(scheduler.getDisplaySettings(), doc.createNestedObject("display"));

    JsonArray providers_arr = doc.createNestedArray("providers");
    std::vector<ProviderEntryConfig> configs = scheduler.getProviderConfigs();
    for (const auto& cfg : configs) {
        MessageProvider* provider = scheduler.findProvider(cfg.id);
        if (!provider) {
            continue;
        }
        JsonObject p = providers_arr.createNestedObject();
        p["id"] = cfg.id.c_str();
        p["enabled"] = cfg.enabled;
        p["tier"] = providerTierToString(cfg.tier);
        p["poll_interval_ms"] = cfg.poll_interval_ms;
        JsonObject s = p.createNestedObject("settings");
        provider->serializeConfig(s);
    }

    if (doc.overflowed()) {
        error_out = "Config JSON buffer overflow";
        return false;
    }

    std::string out;
    size_t len = measureJson(doc);
    out.reserve(len + 1);
    std::vector<char> buf(len + 1);
    serializeJson(doc, buf.data(), buf.size());
    out.assign(buf.data(), len);

    if (!io.writeFileAtomic(CONFIG_PATH, out)) {
        error_out = "Failed to write config file atomically";
        return false;
    }
    return true;
}

bool ConfigStore::resetToDefaults(StorageIO& io,
                                  DisplayScheduler& scheduler,
                                  std::string& error_out) {
    scheduler.resetToDefaultOrderAndSettings();
    return save(io, scheduler, error_out);
}
