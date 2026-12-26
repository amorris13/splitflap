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
#include "display_scheduler.h"

#include <algorithm>
#include <unordered_set>

DisplayScheduler::DisplayScheduler(size_t num_modules)
    : num_modules_(num_modules) {}

void DisplayScheduler::registerProvider(MessageProvider* provider) {
    if (!provider) {
        return;
    }
    const ProviderMetadata& meta = provider->getMetadata();
    if (findEntry(meta.id) != nullptr) {
        return;
    }
    Entry entry;
    entry.provider = provider;
    entry.config.id = meta.id;
    entry.config.enabled = meta.default_enabled;
    entry.config.tier = meta.default_tier;
    entry.config.poll_interval_ms = 0;
    entry.registration_order = next_reg_order_++;
    entries_.push_back(entry);
}

void DisplayScheduler::setDisplaySettings(const DisplaySettings& settings) {
    settings_ = settings;
}

const DisplaySettings& DisplayScheduler::getDisplaySettings() const {
    return settings_;
}

bool DisplayScheduler::applyProviderConfigs(const std::vector<ProviderEntryConfig>& configs,
                                            std::string& error_out) {
    for (const auto& cfg : configs) {
        if (cfg.poll_interval_ms != 0 &&
            (cfg.poll_interval_ms < 500 || cfg.poll_interval_ms > 3600000)) {
            error_out = "Provider poll_interval_ms must be 0 or between 500 and 3600000";
            return false;
        }
    }

    std::vector<Entry> reordered;
    reordered.reserve(entries_.size());
    std::unordered_set<std::string> seen;

    for (const auto& cfg : configs) {
        if (seen.count(cfg.id)) {
            continue;
        }
        Entry* existing = findEntry(cfg.id);
        if (!existing) {
            // Unknown provider from older/newer config: ignore safely
            continue;
        }
        seen.insert(cfg.id);
        bool was_enabled = existing->config.enabled;
        Entry updated = *existing;
        updated.config.enabled = cfg.enabled;
        updated.config.tier = cfg.tier;
        updated.config.poll_interval_ms = cfg.poll_interval_ms;

        if (!updated.config.enabled && was_enabled) {
            updated.provider->resetState();
            updated.has_fetched = false;
            updated.has_ever_succeeded = false;
            updated.stale = false;
            updated.last_fetch_updated = false;
        } else if (updated.config.enabled && !was_enabled) {
            // Force immediate poll when re-enabled
            updated.has_fetched = false;
            updated.stale = false;
            updated.last_fetch_updated = true;
        }
        reordered.push_back(updated);
    }

    // Forward-compatibility: append any newly registered providers omitted from saved config
    for (const auto& existing : entries_) {
        if (!seen.count(existing.config.id)) {
            reordered.push_back(existing);
        }
    }

    entries_.swap(reordered);
    return true;
}

std::vector<ProviderEntryConfig> DisplayScheduler::getProviderConfigs() const {
    std::vector<ProviderEntryConfig> out;
    out.reserve(entries_.size());
    for (const auto& entry : entries_) {
        out.push_back(entry.config);
    }
    return out;
}

std::vector<MessageProvider*> DisplayScheduler::getOrderedProviders() const {
    std::vector<MessageProvider*> out;
    out.reserve(entries_.size());
    for (const auto& entry : entries_) {
        out.push_back(entry.provider);
    }
    return out;
}

MessageProvider* DisplayScheduler::findProvider(const std::string& id) const {
    const Entry* entry = findEntry(id);
    return entry ? entry->provider : nullptr;
}

void DisplayScheduler::resetToDefaultOrderAndSettings() {
    settings_ = DisplaySettings();
    std::sort(entries_.begin(), entries_.end(),
              [](const Entry& a, const Entry& b) {
                  return a.registration_order < b.registration_order;
              });
    for (auto& entry : entries_) {
        const ProviderMetadata& meta = entry.provider->getMetadata();
        entry.provider->resetConfigToDefaults();
        entry.provider->resetState();
        entry.config.enabled = meta.default_enabled;
        entry.config.tier = meta.default_tier;
        entry.config.poll_interval_ms = 0;
        entry.has_fetched = false;
        entry.has_ever_succeeded = false;
        entry.last_fetch_millis = 0;
        entry.last_success_millis = 0;
        entry.stale = false;
        entry.last_fetch_updated = false;
    }
    active_provider_id_.clear();
    active_provider_name_.clear();
    active_messages_.clear();
    current_message_index_ = 0;
    rotation_cursor_ = 0;
    has_displayed_ = false;
    is_blank_ = true;
    last_displayed_text_.clear();
}

uint32_t DisplayScheduler::effectivePollIntervalMs(const Entry& entry) const {
    if (entry.config.poll_interval_ms > 0) {
        return entry.config.poll_interval_ms;
    }
    uint32_t provider_default = entry.provider->getDefaultPollIntervalMs();
    if (provider_default > 0) {
        return provider_default;
    }
    return settings_.request_interval_ms;
}

DisplayScheduler::Entry* DisplayScheduler::findEntry(const std::string& id) {
    for (auto& entry : entries_) {
        if (entry.config.id == id) {
            return &entry;
        }
    }
    return nullptr;
}

const DisplayScheduler::Entry* DisplayScheduler::findEntry(const std::string& id) const {
    for (const auto& entry : entries_) {
        if (entry.config.id == id) {
            return &entry;
        }
    }
    return nullptr;
}

std::vector<MessageProvider*> DisplayScheduler::collectDueProviders(uint32_t now_millis,
                                                                    bool force_poll) {
    std::vector<MessageProvider*> due;
    for (const auto& entry : entries_) {
        if (!entry.config.enabled) {
            continue;
        }
        uint32_t interval = effectivePollIntervalMs(entry);
        if (force_poll || !entry.has_fetched ||
            static_cast<uint32_t>(now_millis - entry.last_fetch_millis) >= interval) {
            due.push_back(entry.provider);
        }
    }
    return due;
}

void DisplayScheduler::recordFetchResult(const std::string& provider_id,
                                         FetchResult result,
                                         uint32_t now_millis) {
    Entry* entry = findEntry(provider_id);
    if (!entry) {
        return;
    }
    entry->has_fetched = true;
    entry->last_fetch_millis = now_millis;
    entry->last_result = result;

    if (result == FetchResult::UPDATE || result == FetchResult::NO_CHANGE) {
        entry->has_ever_succeeded = true;
        entry->last_success_millis = now_millis;
        entry->stale = false;
        if (result == FetchResult::UPDATE) {
            entry->last_fetch_updated = true;
        }
    } else {
        uint32_t poll_ms = effectivePollIntervalMs(*entry);
        uint32_t effective_stale = std::max(settings_.stale_time_ms, poll_ms * 2);
        if (entry->has_ever_succeeded &&
            static_cast<uint32_t>(now_millis - entry->last_success_millis) > effective_stale) {
            entry->stale = true;
        }
    }
}

void DisplayScheduler::clearLastFetchFlags() {
    for (auto& entry : entries_) {
        entry.last_fetch_updated = false;
    }
}

std::string DisplayScheduler::formatMessage(const std::string& raw) const {
    if (raw.size() >= num_modules_) {
        return raw.substr(0, num_modules_);
    }
    std::string padded = raw;
    padded.append(num_modules_ - raw.size(), ' ');
    return padded;
}

SchedulerAction DisplayScheduler::buildAction(const std::string& raw_text,
                                              bool force_redraw,
                                              bool cycled_by_timer) {
    SchedulerAction action;
    std::string formatted = formatMessage(raw_text);
    bool text_changed = !has_displayed_ || (formatted != last_displayed_text_);
    if (text_changed || force_redraw || (cycled_by_timer && settings_.force_full_rotation)) {
        action.update_display = true;
        action.text = formatted;
        action.force_full_rotation = cycled_by_timer && settings_.force_full_rotation;
        has_displayed_ = true;
        last_displayed_text_ = formatted;
    }
    return action;
}

SchedulerAction DisplayScheduler::evaluateDisplay(uint32_t now_millis, bool force_redraw) {
    // Phase 1: Interrupt tier (first enabled, non-stale provider with non-empty messages wins)
    Entry* selected_interrupt = nullptr;
    std::vector<std::string> selected_messages;
    for (auto& entry : entries_) {
        if (!entry.config.enabled || entry.config.tier != ProviderTier::TIER_INTERRUPT || entry.stale) {
            continue;
        }
        std::vector<std::string> msgs = entry.provider->getMessages();
        if (!msgs.empty()) {
            selected_interrupt = &entry;
            selected_messages.swap(msgs);
            break;
        }
    }

    if (selected_interrupt != nullptr) {
        const ProviderMetadata& meta = selected_interrupt->provider->getMetadata();
        bool switching_provider = (active_provider_id_ != selected_interrupt->config.id) || is_blank_;
        bool messages_changed = selected_interrupt->last_fetch_updated ||
                                (selected_messages != active_messages_);
        bool cycled_by_timer = false;

        if (switching_provider) {
            active_provider_id_ = selected_interrupt->config.id;
            active_provider_name_ = meta.name;
            active_tier_ = ProviderTier::TIER_INTERRUPT;
            active_messages_ = selected_messages;
            current_message_index_ = 0;
            last_message_change_millis_ = now_millis;
            is_blank_ = false;
        } else if (messages_changed) {
            active_messages_ = selected_messages;
            current_message_index_ = 0;
            last_message_change_millis_ = now_millis;
        } else if (active_messages_.size() > 1 &&
                   static_cast<uint32_t>(now_millis - last_message_change_millis_) >=
                       settings_.message_cycle_interval_ms) {
            current_message_index_ = (current_message_index_ + 1) % active_messages_.size();
            last_message_change_millis_ = now_millis;
            cycled_by_timer = true;
        }

        if (current_message_index_ >= active_messages_.size()) {
            current_message_index_ = 0;
        }

        clearLastFetchFlags();
        return buildAction(active_messages_[current_message_index_], force_redraw, cycled_by_timer);
    }

    // Phase 2: Rotation tier (only active when no interrupt provider has messages)
    struct ActiveRot {
        Entry* entry;
        std::vector<std::string> messages;
    };
    std::vector<ActiveRot> active_rot;
    for (auto& entry : entries_) {
        if (!entry.config.enabled || entry.config.tier != ProviderTier::TIER_ROTATION || entry.stale) {
            continue;
        }
        std::vector<std::string> msgs = entry.provider->getMessages();
        if (!msgs.empty()) {
            active_rot.push_back({&entry, std::move(msgs)});
        }
    }

    if (active_rot.empty()) {
        bool was_blank = is_blank_;
        active_provider_id_.clear();
        active_provider_name_.clear();
        active_tier_ = ProviderTier::TIER_INTERRUPT;
        active_messages_.clear();
        current_message_index_ = 0;
        is_blank_ = true;
        last_message_change_millis_ = now_millis;
        clearLastFetchFlags();

        std::string blank(num_modules_, ' ');
        if (!was_blank || !has_displayed_ || force_redraw) {
            return buildAction(blank, force_redraw || !was_blank, false);
        }
        return SchedulerAction{};
    }

    int current_rot_idx = -1;
    if (!is_blank_ && active_tier_ == ProviderTier::TIER_ROTATION) {
        for (size_t i = 0; i < active_rot.size(); i++) {
            if (active_rot[i].entry->config.id == active_provider_id_) {
                current_rot_idx = static_cast<int>(i);
                break;
            }
        }
    }

    bool cycled_by_timer = false;
    if (current_rot_idx < 0) {
        size_t chosen = rotation_cursor_ % active_rot.size();
        rotation_cursor_ = chosen;
        active_provider_id_ = active_rot[chosen].entry->config.id;
        active_provider_name_ = active_rot[chosen].entry->provider->getMetadata().name;
        active_tier_ = ProviderTier::TIER_ROTATION;
        active_messages_ = active_rot[chosen].messages;
        current_message_index_ = 0;
        last_message_change_millis_ = now_millis;
        is_blank_ = false;
    } else {
        ActiveRot& cur = active_rot[current_rot_idx];
        bool timer_elapsed = static_cast<uint32_t>(now_millis - last_message_change_millis_) >=
                             settings_.message_cycle_interval_ms;

        if (timer_elapsed) {
            cycled_by_timer = true;
            last_message_change_millis_ = now_millis;
            if (current_message_index_ + 1 < cur.messages.size()) {
                active_messages_ = cur.messages;
                current_message_index_++;
            } else {
                size_t next = (static_cast<size_t>(current_rot_idx) + 1) % active_rot.size();
                rotation_cursor_ = next;
                active_provider_id_ = active_rot[next].entry->config.id;
                active_provider_name_ = active_rot[next].entry->provider->getMetadata().name;
                active_tier_ = ProviderTier::TIER_ROTATION;
                active_messages_ = active_rot[next].messages;
                current_message_index_ = 0;
            }
        } else {
            // Update messages in place without disrupting current rotation slot
            active_messages_ = cur.messages;
            if (current_message_index_ >= active_messages_.size()) {
                current_message_index_ = 0;
            }
        }
    }

    clearLastFetchFlags();
    return buildAction(active_messages_[current_message_index_], force_redraw, cycled_by_timer);
}

SchedulerAction DisplayScheduler::tick(uint32_t now_millis, bool force_poll) {
    std::vector<MessageProvider*> due = collectDueProviders(now_millis, force_poll);
    for (MessageProvider* provider : due) {
        FetchResult res = provider->fetchData();
        recordFetchResult(provider->getMetadata().id, res, now_millis);
    }
    return evaluateDisplay(now_millis, false);
}

SchedulerSnapshot DisplayScheduler::getSnapshot(uint32_t now_millis) const {
    SchedulerSnapshot snap;
    snap.active_provider_id = active_provider_id_;
    snap.active_provider_name = active_provider_name_;
    snap.active_tier = active_tier_;
    snap.current_message = last_displayed_text_.empty()
                               ? std::string(num_modules_, ' ')
                               : last_displayed_text_;
    snap.current_message_index = current_message_index_;
    snap.total_messages = active_messages_.size();
    snap.is_blank = is_blank_;

    snap.providers.reserve(entries_.size());
    for (const auto& entry : entries_) {
        const ProviderMetadata& meta = entry.provider->getMetadata();
        ProviderStatus st = entry.provider->getStatus();

        ProviderRuntimeSnapshot ps;
        ps.id = meta.id;
        ps.name = meta.name;
        ps.enabled = entry.config.enabled;
        ps.tier = entry.config.tier;
        ps.poll_interval_ms = entry.config.poll_interval_ms;
        ps.active = !is_blank_ && (active_provider_id_ == ps.id);
        ps.healthy = st.healthy;
        ps.stale = entry.stale;
        ps.last_error = st.last_error;
        ps.summary = st.summary;
        ps.message_count = entry.stale ? 0 : st.message_count;
        ps.has_fetched = entry.has_fetched;
        ps.last_fetch_ago_ms = entry.has_fetched
                                   ? static_cast<uint32_t>(now_millis - entry.last_fetch_millis)
                                   : 0;
        snap.providers.push_back(ps);
    }
    return snap;
}
