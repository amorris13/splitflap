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
#include "manual_message_provider.h"

#ifdef ARDUINO
#include <Arduino.h>
#endif

static uint32_t defaultManualMillis() {
#ifdef ARDUINO
    return millis();
#else
    return 0;
#endif
}

ManualMessageProvider::ManualMessageProvider(std::function<uint32_t()> millis_fn)
    : millis_fn_(millis_fn ? std::move(millis_fn) : defaultManualMillis),
      metadata_{
          "manual",
          "Manual Override",
          "Display custom message(s) immediately from the web UI",
          true,
          ProviderTier::TIER_INTERRUPT,
          "manual",
          {},
      } {}

const ProviderMetadata& ManualMessageProvider::getMetadata() const {
    return metadata_;
}

uint32_t ManualMessageProvider::nowMillis() const {
    return millis_fn_();
}

bool ManualMessageProvider::isExpired(uint32_t now_ms) const {
    if (!active_ || duration_seconds_ == 0) {
        return false;
    }
    uint64_t duration_ms = static_cast<uint64_t>(duration_seconds_) * 1000ULL;
    uint32_t elapsed_ms = static_cast<uint32_t>(now_ms - set_at_ms_);
    return static_cast<uint64_t>(elapsed_ms) >= duration_ms;
}

bool ManualMessageProvider::setOverride(const std::vector<std::string>& messages,
                                        uint32_t duration_seconds,
                                        uint32_t now_ms,
                                        std::string& error_out) {
    if (duration_seconds > 86400UL * 30UL) {
        error_out = "Duration must be 0 or at most 30 days";
        return false;
    }

    std::vector<std::string> cleaned;
    cleaned.reserve(messages.size());
    for (const auto& m : messages) {
        if (!m.empty()) {
            cleaned.push_back(m);
        }
    }
    if (cleaned.empty()) {
        error_out = "At least one non-empty message is required";
        return false;
    }
    if (cleaned.size() > 20) {
        error_out = "At most 20 manual messages are allowed";
        return false;
    }

    messages_.swap(cleaned);
    active_ = true;
    set_at_ms_ = now_ms;
    duration_seconds_ = duration_seconds;
    dirty_ = true;
    return true;
}

void ManualMessageProvider::clearOverride() {
    if (active_ || !messages_.empty()) {
        active_ = false;
        messages_.clear();
        duration_seconds_ = 0;
        dirty_ = true;
    }
}

void ManualMessageProvider::resetState() {
    clearOverride();
}

ManualOverrideInfo ManualMessageProvider::getOverrideInfo(uint32_t now_ms) const {
    ManualOverrideInfo info;
    if (!active_ || isExpired(now_ms)) {
        info.active = false;
        return info;
    }
    info.active = true;
    info.messages = messages_;
    info.duration_seconds = duration_seconds_;
    if (duration_seconds_ > 0) {
        uint32_t elapsed_s = static_cast<uint32_t>(now_ms - set_at_ms_) / 1000UL;
        info.remaining_seconds = (elapsed_s >= duration_seconds_)
                                     ? 0
                                     : (duration_seconds_ - elapsed_s);
    }
    return info;
}

FetchResult ManualMessageProvider::fetchData() {
    uint32_t now_ms = nowMillis();
    last_fetch_ms_ = now_ms;
    last_success_ms_ = now_ms;

    if (active_ && isExpired(now_ms)) {
        active_ = false;
        messages_.clear();
        duration_seconds_ = 0;
        dirty_ = false;
        return FetchResult::UPDATE;
    }

    if (dirty_) {
        dirty_ = false;
        return FetchResult::UPDATE;
    }

    return FetchResult::NO_CHANGE;
}

std::vector<std::string> ManualMessageProvider::getMessages() const {
    if (!active_) {
        return {};
    }
    return messages_;
}

ProviderStatus ManualMessageProvider::getStatus() const {
    ProviderStatus st;
    uint32_t now_ms = nowMillis();
    st.healthy = true;
    st.last_fetch_millis = last_fetch_ms_;
    st.last_success_millis = last_success_ms_;
    if (active_ && !isExpired(now_ms)) {
        st.active = true;
        st.message_count = messages_.size();
        if (duration_seconds_ == 0) {
            st.summary = "Override active (until cleared)";
        } else {
            uint32_t elapsed_s = static_cast<uint32_t>(now_ms - set_at_ms_) / 1000UL;
            uint32_t rem = (elapsed_s >= duration_seconds_) ? 0 : (duration_seconds_ - elapsed_s);
            st.summary = "Override active (" + uintToString(rem) + "s left)";
        }
    } else {
        st.active = false;
        st.message_count = 0;
        st.summary = "No active override";
    }
    return st;
}
