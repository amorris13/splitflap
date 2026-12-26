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
#include "timed_message_provider.h"

#ifdef ARDUINO
#include <Arduino.h>
#endif

static constexpr time_t MIN_VALID_TIMED_EPOCH = 1625099485;

static time_t defaultTimedTime() {
    time_t now = 0;
    time(&now);
    return now;
}

static uint32_t defaultTimedMillis() {
#ifdef ARDUINO
    return millis();
#else
    return 0;
#endif
}

TimedMessageProvider::TimedMessageProvider(TimedMessageStore& store,
                                           std::function<time_t()> time_fn,
                                           std::function<uint32_t()> millis_fn)
    : store_(store),
      time_fn_(time_fn ? std::move(time_fn) : defaultTimedTime),
      millis_fn_(millis_fn ? std::move(millis_fn) : defaultTimedMillis),
      metadata_{
          "timed",
          "Scheduled Messages",
          "User-configured time-windowed messages editable from the web UI",
          true,
          ProviderTier::TIER_INTERRUPT,
          "timed",
          {},
      } {
    status_.summary = "No scheduled messages";
}

const ProviderMetadata& TimedMessageProvider::getMetadata() const {
    return metadata_;
}

void TimedMessageProvider::resetState() {
    current_messages_.clear();
    current_entry_id_ = 0;
    status_.active = false;
    status_.message_count = 0;
}

FetchResult TimedMessageProvider::fetchData() {
    uint32_t now_ms = millis_fn_();
    status_.last_fetch_millis = now_ms;
    status_.last_success_millis = now_ms;
    status_.healthy = true;
    status_.last_error.clear();

    time_t now_time = time_fn_();
    if (now_time < MIN_VALID_TIMED_EPOCH) {
        status_.active = false;
        status_.message_count = 0;
        status_.summary = "Waiting for NTP sync";
        if (!current_messages_.empty()) {
            current_messages_.clear();
            current_entry_id_ = 0;
            return FetchResult::UPDATE;
        }
        return FetchResult::NO_CHANGE;
    }

    const TimedMessage* active = store_.findActive(static_cast<int64_t>(now_time));
    if (active != nullptr) {
        bool changed = (active->id != current_entry_id_) || (active->messages != current_messages_);
        current_entry_id_ = active->id;
        current_messages_ = active->messages;
        status_.active = true;
        status_.message_count = current_messages_.size();
        status_.summary = "Active: " + (active->label.empty() ? active->messages[0] : active->label);
        return changed ? FetchResult::UPDATE : FetchResult::NO_CHANGE;
    }

    size_t upcoming = store_.countUpcoming(static_cast<int64_t>(now_time));
    status_.active = false;
    status_.message_count = 0;
    if (upcoming == 0) {
        status_.summary = store_.list().empty() ? "No scheduled messages" : "No upcoming messages";
    } else {
        status_.summary = uintToString(upcoming) + " upcoming";
    }

    if (!current_messages_.empty()) {
        current_messages_.clear();
        current_entry_id_ = 0;
        return FetchResult::UPDATE;
    }
    return FetchResult::NO_CHANGE;
}

std::vector<std::string> TimedMessageProvider::getMessages() const {
    return current_messages_;
}

ProviderStatus TimedMessageProvider::getStatus() const {
    return status_;
}
