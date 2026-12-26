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

#include <string>
#include <vector>

#include "message_provider.h"
#include "provider_types.h"

class DisplayScheduler {
public:
    explicit DisplayScheduler(size_t num_modules);

    void registerProvider(MessageProvider* provider);

    void setDisplaySettings(const DisplaySettings& settings);
    const DisplaySettings& getDisplaySettings() const;

    bool applyProviderConfigs(const std::vector<ProviderEntryConfig>& entries, std::string& error_out);
    std::vector<ProviderEntryConfig> getProviderConfigs() const;
    std::vector<MessageProvider*> getOrderedProviders() const;
    MessageProvider* findProvider(const std::string& id) const;

    void resetToDefaultOrderAndSettings();

    // Two-phase scheduling so network fetches can run without holding a mutex
    std::vector<MessageProvider*> collectDueProviders(uint32_t now_millis, bool force_poll);
    void recordFetchResult(const std::string& provider_id, FetchResult result, uint32_t now_millis);
    SchedulerAction evaluateDisplay(uint32_t now_millis, bool force_redraw = false);

    // Single-threaded helper (collect -> fetch -> record -> evaluate)
    SchedulerAction tick(uint32_t now_millis, bool force_poll = false);

    SchedulerSnapshot getSnapshot(uint32_t now_millis) const;
    size_t getNumModules() const { return num_modules_; }

    std::string formatMessage(const std::string& raw) const;

private:
    struct Entry {
        MessageProvider* provider = nullptr;
        ProviderEntryConfig config;
        uint32_t registration_order = 0;

        bool has_fetched = false;
        bool has_ever_succeeded = false;
        uint32_t last_fetch_millis = 0;
        uint32_t last_success_millis = 0;
        bool stale = false;
        bool last_fetch_updated = false;
        FetchResult last_result = FetchResult::NO_CHANGE;
    };

    uint32_t effectivePollIntervalMs(const Entry& entry) const;
    Entry* findEntry(const std::string& id);
    const Entry* findEntry(const std::string& id) const;
    void clearLastFetchFlags();
    SchedulerAction buildAction(const std::string& raw_text, bool force_redraw, bool cycled_by_timer);

    size_t num_modules_;
    DisplaySettings settings_;
    std::vector<Entry> entries_;
    uint32_t next_reg_order_ = 0;

    std::string active_provider_id_;
    std::string active_provider_name_;
    ProviderTier active_tier_ = ProviderTier::TIER_INTERRUPT;
    std::vector<std::string> active_messages_;
    size_t current_message_index_ = 0;
    size_t rotation_cursor_ = 0;
    uint32_t last_message_change_millis_ = 0;
    bool has_displayed_ = false;
    bool is_blank_ = true;
    std::string last_displayed_text_;
};
