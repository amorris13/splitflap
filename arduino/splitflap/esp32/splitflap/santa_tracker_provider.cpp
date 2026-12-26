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
#include "santa_tracker_provider.h"

#ifdef ARDUINO
#include <Arduino.h>
#endif

static constexpr time_t MIN_VALID_EPOCH = 1625099485;

static time_t defaultSantaTime() {
    time_t now = 0;
    time(&now);
    return now;
}

static uint32_t defaultSantaMillis() {
#ifdef ARDUINO
    return millis();
#else
    return 0;
#endif
}

SantaTrackerProvider::SantaTrackerProvider(std::function<time_t()> time_fn,
                                           std::function<uint32_t()> millis_fn)
    : time_fn_(time_fn ? std::move(time_fn) : defaultSantaTime),
      millis_fn_(millis_fn ? std::move(millis_fn) : defaultSantaMillis),
      metadata_{
          "santa",
          "Santa Tracker",
          "Tracks Santa's Christmas Eve route across 360 world airports (Dec 24-25 UTC)",
          true,
          ProviderTier::TIER_INTERRUPT,
          "",
          {
              {"preview_mode", "Preview Mode", ConfigFieldType::BOOLEAN, "",
               "Cycle stops now for testing outside Christmas Eve", false, 0, false, 0},
              {"preview_step_seconds", "Preview Step", ConfigFieldType::INTEGER, "s",
               "Seconds per stop while preview mode is enabled", true, 5, true, 300},
          },
      } {
    status_.summary = "Active Dec 24-25 UTC";
}

const ProviderMetadata& SantaTrackerProvider::getMetadata() const {
    return metadata_;
}

SantaStop SantaTrackerProvider::readStop(size_t index) {
    SantaStop stop;
    memcpy_P(&stop, &SANTA_STOPS[index], sizeof(SantaStop));
    stop.message[sizeof(stop.message) - 1] = '\0';
    return stop;
}

bool SantaTrackerProvider::computeSantaOffsetSeconds(time_t now_utc, uint32_t& out_offset) {
    struct tm utc_tm;
    if (gmtime_r(&now_utc, &utc_tm) == nullptr) {
        return false;
    }
    int month = utc_tm.tm_mon + 1;
    int mday = utc_tm.tm_mday;
    int sec_of_day = utc_tm.tm_hour * 3600 + utc_tm.tm_min * 60 + utc_tm.tm_sec;

    if (month == 12 && mday == 24 && sec_of_day >= 12 * 3600) {
        out_offset = static_cast<uint32_t>(sec_of_day - 12 * 3600);
        return true;
    }
    if (month == 12 && mday == 25 && sec_of_day < 12 * 3600) {
        out_offset = static_cast<uint32_t>(12 * 3600 + sec_of_day);
        return true;
    }
    return false;
}

void SantaTrackerProvider::serializeConfig(JsonObject out) const {
    out["preview_mode"] = preview_mode_;
    out["preview_step_seconds"] = preview_step_seconds_;
}

bool SantaTrackerProvider::applyConfig(JsonObjectConst in, std::string& error_out) {
    bool next_preview = preview_mode_;
    uint32_t next_step = preview_step_seconds_;

    if (in.containsKey("preview_mode")) {
        if (!in["preview_mode"].is<bool>()) {
            error_out = "preview_mode must be a boolean";
            return false;
        }
        next_preview = in["preview_mode"].as<bool>();
    }
    if (in.containsKey("preview_step_seconds")) {
        int64_t val = in["preview_step_seconds"].as<int64_t>();
        if (val < 5 || val > 300) {
            error_out = "preview_step_seconds must be between 5 and 300";
            return false;
        }
        next_step = static_cast<uint32_t>(val);
    }

    bool changed = (next_preview != preview_mode_) || (next_step != preview_step_seconds_);
    preview_mode_ = next_preview;
    preview_step_seconds_ = next_step;
    if (changed) {
        resetState();
    }
    return true;
}

void SantaTrackerProvider::resetConfigToDefaults() {
    preview_mode_ = false;
    preview_step_seconds_ = 15;
}

void SantaTrackerProvider::resetState() {
    current_messages_.clear();
    status_.active = false;
    status_.message_count = 0;
}

FetchResult SantaTrackerProvider::fetchData() {
    uint32_t now_ms = millis_fn_();
    status_.last_fetch_millis = now_ms;
    status_.last_success_millis = now_ms;
    status_.healthy = true;
    status_.last_error.clear();

    std::vector<std::string> next_msgs;
    if (preview_mode_) {
        uint32_t step_ms = preview_step_seconds_ * 1000UL;
        size_t idx = (step_ms > 0) ? ((now_ms / step_ms) % SANTA_STOP_COUNT) : 0;
        SantaStop stop = readStop(idx);
        next_msgs.emplace_back(stop.message);
        status_.active = true;
        status_.summary = "Preview: " + next_msgs[0] + " (" + uintToString(idx + 1) + "/" +
                          uintToString(SANTA_STOP_COUNT) + ")";
    } else {
        time_t now_utc = time_fn_();
        if (now_utc < MIN_VALID_EPOCH) {
            status_.active = false;
            status_.summary = "Waiting for NTP sync";
        } else {
            uint32_t offset = 0;
            if (computeSantaOffsetSeconds(now_utc, offset)) {
                bool matched = false;
                for (size_t i = 0; i < SANTA_STOP_COUNT; i++) {
                    SantaStop stop = readStop(i);
                    if (offset >= stop.offset_seconds &&
                        offset < static_cast<uint32_t>(stop.offset_seconds + stop.duration_seconds)) {
                        next_msgs.emplace_back(stop.message);
                        status_.active = true;
                        status_.summary = "Tracking: " + next_msgs[0] + " (" +
                                          uintToString(i + 1) + "/" +
                                          uintToString(SANTA_STOP_COUNT) + ")";
                        matched = true;
                        break;
                    }
                }
                if (!matched) {
                    status_.active = false;
                    status_.summary = "Between stops";
                }
            } else {
                status_.active = false;
                status_.summary = "Active Dec 24-25 UTC";
            }
        }
    }

    status_.message_count = next_msgs.size();
    if (next_msgs != current_messages_) {
        current_messages_.swap(next_msgs);
        return FetchResult::UPDATE;
    }
    return FetchResult::NO_CHANGE;
}

std::vector<std::string> SantaTrackerProvider::getMessages() const {
    return current_messages_;
}

ProviderStatus SantaTrackerProvider::getStatus() const {
    return status_;
}
