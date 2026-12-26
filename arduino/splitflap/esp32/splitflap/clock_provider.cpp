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
#include "clock_provider.h"

#include <stdio.h>

#ifdef ARDUINO
#include <Arduino.h>
#endif

static constexpr time_t MIN_VALID_CLOCK_EPOCH = 1625099485;

static time_t defaultClockTime() {
    time_t now = 0;
    time(&now);
    return now;
}

static uint32_t defaultClockMillis() {
#ifdef ARDUINO
    return millis();
#else
    return 0;
#endif
}

ClockProvider::ClockProvider(std::function<time_t()> time_fn,
                             std::function<uint32_t()> millis_fn)
    : time_fn_(time_fn ? std::move(time_fn) : defaultClockTime),
      millis_fn_(millis_fn ? std::move(millis_fn) : defaultClockMillis),
      metadata_{
          "clock",
          "Local Clock",
          "Displays current local time (and optional date) using NTP",
          false,  // disabled by default to keep blank-when-idle behavior
          ProviderTier::TIER_ROTATION,
          "",
          {
              {"format_24h", "24-Hour Format", ConfigFieldType::BOOLEAN, "",
               "Use 24-hour clock (e.g. 14.35) instead of 12-hour (2.35P)", false, 0, false, 0},
              {"show_date", "Include Date", ConfigFieldType::BOOLEAN, "",
               "Alternate time with date (e.g. DEC 26)", false, 0, false, 0},
          },
      } {
    status_.summary = "Disabled by default";
}

const ProviderMetadata& ClockProvider::getMetadata() const {
    return metadata_;
}

void ClockProvider::serializeConfig(JsonObject out) const {
    out["format_24h"] = format_24h_;
    out["show_date"] = show_date_;
}

bool ClockProvider::applyConfig(JsonObjectConst in, std::string& error_out) {
    bool next_24h = format_24h_;
    bool next_date = show_date_;

    if (in.containsKey("format_24h")) {
        if (!in["format_24h"].is<bool>()) {
            error_out = "format_24h must be a boolean";
            return false;
        }
        next_24h = in["format_24h"].as<bool>();
    }
    if (in.containsKey("show_date")) {
        if (!in["show_date"].is<bool>()) {
            error_out = "show_date must be a boolean";
            return false;
        }
        next_date = in["show_date"].as<bool>();
    }

    format_24h_ = next_24h;
    show_date_ = next_date;
    return true;
}

void ClockProvider::resetConfigToDefaults() {
    format_24h_ = true;
    show_date_ = false;
}

void ClockProvider::resetState() {
    current_messages_.clear();
    status_.active = false;
    status_.message_count = 0;
}

FetchResult ClockProvider::fetchData() {
    uint32_t now_ms = millis_fn_();
    status_.last_fetch_millis = now_ms;
    status_.last_success_millis = now_ms;
    status_.healthy = true;
    status_.last_error.clear();

    time_t now = time_fn_();
    if (now < MIN_VALID_CLOCK_EPOCH) {
        status_.active = false;
        status_.summary = "Waiting for NTP sync";
        status_.message_count = 0;
        if (!current_messages_.empty()) {
            current_messages_.clear();
            return FetchResult::UPDATE;
        }
        return FetchResult::NO_CHANGE;
    }

    struct tm lt;
    if (localtime_r(&now, &lt) == nullptr) {
        status_.healthy = false;
        status_.last_error = "localtime_r failed";
        return FetchResult::ERROR;
    }

    // Only emit characters present on the standard 40-flap spool (space, A-Z, 0-9, '.', ',', '\'')
    char time_buf[16];
    if (format_24h_) {
        snprintf(time_buf, sizeof(time_buf), "%02d.%02d ", lt.tm_hour, lt.tm_min);
    } else {
        int hour12 = lt.tm_hour % 12;
        if (hour12 == 0) {
            hour12 = 12;
        }
        char ampm = (lt.tm_hour >= 12) ? 'P' : 'A';
        snprintf(time_buf, sizeof(time_buf), "%2d.%02d%c", hour12, lt.tm_min, ampm);
    }

    std::vector<std::string> next_msgs;
    next_msgs.emplace_back(time_buf);

    if (show_date_) {
        static const char* const MONTHS[12] = {
            "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
            "JUL", "AUG", "SEP", "OCT", "NOV", "DEC",
        };
        int mon = (lt.tm_mon >= 0 && lt.tm_mon < 12) ? lt.tm_mon : 0;
        char date_buf[16];
        snprintf(date_buf, sizeof(date_buf), "%s %02d", MONTHS[mon], lt.tm_mday);
        next_msgs.emplace_back(date_buf);
    }

    status_.active = true;
    status_.message_count = next_msgs.size();
    status_.summary = show_date_ ? (next_msgs[0] + " / " + next_msgs[1]) : next_msgs[0];

    if (next_msgs != current_messages_) {
        current_messages_.swap(next_msgs);
        return FetchResult::UPDATE;
    }
    return FetchResult::NO_CHANGE;
}

std::vector<std::string> ClockProvider::getMessages() const {
    return current_messages_;
}

ProviderStatus ClockProvider::getStatus() const {
    return status_;
}
