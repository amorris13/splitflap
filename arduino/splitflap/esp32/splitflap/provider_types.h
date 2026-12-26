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
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <functional>
#include <string>
#include <vector>

inline std::string intToString(long long val) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%lld", val);
    return std::string(buf);
}

inline std::string uintToString(unsigned long long val) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%llu", val);
    return std::string(buf);
}

enum class ProviderTier : uint8_t {
    TIER_INTERRUPT = 0,
    TIER_ROTATION = 1,
};

inline const char* providerTierToString(ProviderTier tier) {
    switch (tier) {
        case ProviderTier::TIER_INTERRUPT:
            return "interrupt";
        case ProviderTier::TIER_ROTATION:
            return "rotation";
    }
    return "interrupt";
}

inline bool parseProviderTier(const char* str, ProviderTier& out) {
    if (!str) {
        return false;
    }
    std::string s(str);
    if (s == "interrupt") {
        out = ProviderTier::TIER_INTERRUPT;
        return true;
    }
    if (s == "rotation") {
        out = ProviderTier::TIER_ROTATION;
        return true;
    }
    return false;
}

enum class ConfigFieldType : uint8_t {
    STRING,
    NUMBER,
    INTEGER,
    BOOLEAN,
};

inline const char* configFieldTypeToString(ConfigFieldType type) {
    switch (type) {
        case ConfigFieldType::STRING:
            return "string";
        case ConfigFieldType::NUMBER:
            return "number";
        case ConfigFieldType::INTEGER:
            return "integer";
        case ConfigFieldType::BOOLEAN:
            return "boolean";
    }
    return "string";
}

struct ConfigField {
    const char* key;
    const char* label;
    ConfigFieldType type;
    const char* unit;
    const char* hint;
    bool has_min;
    double min_val;
    bool has_max;
    double max_val;
};

struct ProviderMetadata {
    const char* id;
    const char* name;
    const char* description;
    bool default_enabled;
    ProviderTier default_tier;
    const char* custom_ui;  // "", "manual", or "timed"
    std::vector<ConfigField> schema;
};

struct ProviderStatus {
    bool active = false;
    bool healthy = true;
    std::string last_error;
    uint32_t last_fetch_millis = 0;
    uint32_t last_success_millis = 0;
    size_t message_count = 0;
    std::string summary;
};

struct DisplaySettings {
    uint32_t request_interval_ms = 5000;
    uint32_t message_cycle_interval_ms = 15000;
    uint32_t stale_time_ms = 20000;
    bool force_full_rotation = false;
    std::string timezone = "AEST-10AEDT,M10.1.0,M4.1.0/3";
};

struct ProviderEntryConfig {
    std::string id;
    bool enabled = true;
    ProviderTier tier = ProviderTier::TIER_INTERRUPT;
    uint32_t poll_interval_ms = 0;  // 0 = provider default or global request_interval_ms
};

struct ProviderRuntimeSnapshot {
    std::string id;
    std::string name;
    bool enabled = true;
    ProviderTier tier = ProviderTier::TIER_INTERRUPT;
    uint32_t poll_interval_ms = 0;
    bool active = false;
    bool healthy = true;
    bool stale = false;
    std::string last_error;
    std::string summary;
    size_t message_count = 0;
    uint32_t last_fetch_ago_ms = 0;
    bool has_fetched = false;
};

struct SchedulerSnapshot {
    std::string active_provider_id;
    std::string active_provider_name;
    ProviderTier active_tier = ProviderTier::TIER_INTERRUPT;
    std::string current_message;
    size_t current_message_index = 0;
    size_t total_messages = 0;
    bool is_blank = true;
    std::vector<ProviderRuntimeSnapshot> providers;
};

struct SchedulerAction {
    bool update_display = false;
    std::string text;
    bool force_full_rotation = false;
};

class StorageIO {
public:
    virtual ~StorageIO() = default;

    // Returns true if the file was read; false if missing or unreadable.
    // Sets exists=false when missing so callers can distinguish missing vs I/O error.
    virtual bool readFile(const char* path, std::string& out, bool* exists = nullptr) = 0;

    // Writes data atomically (tmp file -> remove target -> rename).
    virtual bool writeFileAtomic(const char* path, const std::string& data) = 0;

    // Streams lines from a text file without buffering the entire file in memory.
    // Returns false if an I/O error occurred (sets exists=false when file does not exist).
    virtual bool forEachLine(const char* path,
                             const std::function<bool(const std::string&)>& cb,
                             bool* exists = nullptr) {
        std::string content;
        bool file_exists = false;
        if (!readFile(path, content, &file_exists)) {
            if (exists) {
                *exists = file_exists;
            }
            return false;
        }
        if (exists) {
            *exists = true;
        }
        size_t pos = 0;
        while (pos <= content.size()) {
            size_t nl = content.find('\n', pos);
            std::string line;
            if (nl == std::string::npos) {
                line = content.substr(pos);
                pos = content.size() + 1;
            } else {
                line = content.substr(pos, nl - pos);
                pos = nl + 1;
            }
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (!cb(line)) {
                break;
            }
        }
        return true;
    }

    // Writes lines atomically (one per '\n') using a streaming writer where supported.
    virtual bool writeLinesAtomic(const char* path,
                                  const std::function<bool(const std::function<bool(const std::string&)>&)>& producer) {
        std::string buf;
        auto emit = [&buf](const std::string& line) -> bool {
            buf.append(line);
            buf.push_back('\n');
            return true;
        };
        if (!producer(emit)) {
            return false;
        }
        return writeFileAtomic(path, buf);
    }
};
