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
#include "timed_message_store.h"

#include <algorithm>

constexpr const char* TimedMessageStore::TIMED_MESSAGES_PATH;
constexpr size_t TimedMessageStore::MAX_TIMED_MESSAGES;

bool TimedMessageStore::validate(const TimedMessage& msg, std::string& error_out) {
    if (msg.start_time <= 0) {
        error_out = "start_time must be a positive Unix epoch timestamp";
        return false;
    }
    if (msg.duration_seconds <= 0 || msg.duration_seconds > 86400 * 365) {
        error_out = "duration_seconds must be between 1 and 31536000";
        return false;
    }
    if (msg.messages.empty()) {
        error_out = "At least one message is required";
        return false;
    }
    if (msg.messages.size() > 20) {
        error_out = "At most 20 messages are allowed per entry";
        return false;
    }
    for (const auto& m : msg.messages) {
        if (m.empty()) {
            error_out = "Messages cannot be empty";
            return false;
        }
    }
    return true;
}

void TimedMessageStore::sortEntries() {
    std::sort(entries_.begin(), entries_.end(),
              [](const TimedMessage& a, const TimedMessage& b) {
                  if (a.start_time != b.start_time) {
                      return a.start_time < b.start_time;
                  }
                  return a.id < b.id;
              });
}

void TimedMessageStore::serializeTimedMessage(const TimedMessage& msg, JsonObject out) {
    out["id"] = msg.id;
    out["label"] = msg.label.c_str();
    out["start_time"] = msg.start_time;
    out["duration_seconds"] = msg.duration_seconds;
    out["enabled"] = msg.enabled;
    JsonArray arr = out.createNestedArray("messages");
    for (const auto& m : msg.messages) {
        arr.add(m.c_str());
    }
}

bool TimedMessageStore::deserializeTimedMessage(JsonObjectConst in,
                                                TimedMessage& out,
                                                std::string& error_out,
                                                bool require_id) {
    out = TimedMessage();
    if (in.containsKey("id")) {
        out.id = in["id"].as<uint32_t>();
    } else if (require_id) {
        error_out = "Missing id";
        return false;
    }

    const char* label = in["label"] | "";
    out.label = label;
    if (out.label.size() > 64) {
        out.label.resize(64);
    }

    if (!in.containsKey("start_time")) {
        error_out = "Missing start_time";
        return false;
    }
    out.start_time = in["start_time"].as<int64_t>();
    out.duration_seconds = in["duration_seconds"] | 60;
    out.enabled = in["enabled"] | true;

    if (in.containsKey("messages") && in["messages"].is<JsonArrayConst>()) {
        JsonArrayConst arr = in["messages"].as<JsonArrayConst>();
        for (JsonVariantConst v : arr) {
            const char* s = v.as<const char*>();
            if (s && s[0] != '\0') {
                out.messages.emplace_back(s);
            }
        }
    } else if (in.containsKey("message")) {
        const char* s = in["message"].as<const char*>();
        if (s && s[0] != '\0') {
            out.messages.emplace_back(s);
        }
    }

    return validate(out, error_out);
}

bool TimedMessageStore::load(StorageIO& io) {
    entries_.clear();
    next_id_ = 1;

    bool exists = false;
    auto on_line = [this](const std::string& line) -> bool {
        if (line.empty()) {
            return true;
        }
        if (entries_.size() >= MAX_TIMED_MESSAGES) {
            return false;
        }
        StaticJsonDocument<512> doc;
        DeserializationError err = deserializeJson(doc, line.c_str());
        if (err) {
            // Skip malformed line gracefully
            return true;
        }
        JsonObjectConst obj = doc.as<JsonObjectConst>();
        if (obj.isNull()) {
            return true;
        }
        TimedMessage msg;
        std::string parse_err;
        if (!deserializeTimedMessage(obj, msg, parse_err, false)) {
            return true;
        }
        if (msg.id == 0) {
            msg.id = next_id_++;
        } else if (msg.id >= next_id_) {
            next_id_ = msg.id + 1;
        }
        entries_.push_back(msg);
        return true;
    };

    bool ok = io.forEachLine(TIMED_MESSAGES_PATH, on_line, &exists);
    if (!ok) {
        return !exists;
    }
    sortEntries();
    return true;
}

bool TimedMessageStore::save(StorageIO& io) const {
    auto producer = [this](const std::function<bool(const std::string&)>& emit) -> bool {
        char line_buf[512];
        for (const auto& msg : entries_) {
            StaticJsonDocument<512> doc;
            serializeTimedMessage(msg, doc.to<JsonObject>());
            if (doc.overflowed()) {
                return false;
            }
            size_t len = serializeJson(doc, line_buf, sizeof(line_buf));
            if (len == 0 || len >= sizeof(line_buf)) {
                return false;
            }
            if (!emit(std::string(line_buf, len))) {
                return false;
            }
        }
        return true;
    };
    return io.writeLinesAtomic(TIMED_MESSAGES_PATH, producer);
}

bool TimedMessageStore::add(TimedMessage msg,
                            uint32_t& out_id,
                            std::string& error_out,
                            StorageIO* io) {
    if (!validate(msg, error_out)) {
        return false;
    }
    if (entries_.size() >= MAX_TIMED_MESSAGES) {
        error_out = "Maximum number of scheduled messages reached (500)";
        return false;
    }
    msg.id = next_id_++;
    out_id = msg.id;
    entries_.push_back(msg);
    sortEntries();
    if (io && !save(*io)) {
        error_out = "Failed to save scheduled messages";
        return false;
    }
    return true;
}

bool TimedMessageStore::update(const TimedMessage& msg,
                               std::string& error_out,
                               StorageIO* io) {
    if (!validate(msg, error_out)) {
        return false;
    }
    for (auto& existing : entries_) {
        if (existing.id == msg.id) {
            TimedMessage backup = existing;
            existing = msg;
            sortEntries();
            if (io && !save(*io)) {
                // Reload / revert would be complex after sort; find by id and restore
                for (auto& e : entries_) {
                    if (e.id == msg.id) {
                        e = backup;
                        break;
                    }
                }
                sortEntries();
                error_out = "Failed to save scheduled messages";
                return false;
            }
            return true;
        }
    }
    error_out = "Scheduled message not found";
    return false;
}

bool TimedMessageStore::remove(uint32_t id, StorageIO* io) {
    auto it = std::find_if(entries_.begin(), entries_.end(),
                           [id](const TimedMessage& m) { return m.id == id; });
    if (it == entries_.end()) {
        return false;
    }
    entries_.erase(it);
    if (io) {
        return save(*io);
    }
    return true;
}

void TimedMessageStore::removeAll(StorageIO* io) {
    entries_.clear();
    next_id_ = 1;
    if (io) {
        save(*io);
    }
}

size_t TimedMessageStore::removeExpired(int64_t now_epoch, StorageIO* io) {
    size_t before = entries_.size();
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [now_epoch](const TimedMessage& m) {
                                      return (m.start_time + m.duration_seconds) <= now_epoch;
                                  }),
                   entries_.end());
    size_t removed = before - entries_.size();
    if (removed > 0 && io) {
        save(*io);
    }
    return removed;
}

bool TimedMessageStore::importBatch(const std::vector<TimedMessage>& entries,
                                    bool replace,
                                    size_t& imported_count,
                                    std::string& error_out,
                                    StorageIO* io) {
    imported_count = 0;
    std::vector<TimedMessage> backup_entries;
    uint32_t backup_next_id = next_id_;
    if (io) {
        backup_entries = entries_;
    }

    if (replace) {
        entries_.clear();
        next_id_ = 1;
    }

    for (const auto& raw : entries) {
        if (entries_.size() >= MAX_TIMED_MESSAGES) {
            error_out = "Import stopped: reached maximum of 500 scheduled messages";
            break;
        }
        std::string val_err;
        if (!validate(raw, val_err)) {
            continue;
        }
        TimedMessage copy = raw;
        copy.id = next_id_++;
        entries_.push_back(copy);
        imported_count++;
    }

    sortEntries();
    if (io && !save(*io)) {
        entries_.swap(backup_entries);
        next_id_ = backup_next_id;
        error_out = "Failed to save imported scheduled messages";
        return false;
    }
    return true;
}

const TimedMessage* TimedMessageStore::findActive(int64_t now_epoch) const {
    for (const auto& m : entries_) {
        if (!m.enabled) {
            continue;
        }
        if (now_epoch >= m.start_time && now_epoch < (m.start_time + m.duration_seconds)) {
            return &m;
        }
    }
    return nullptr;
}

size_t TimedMessageStore::countUpcoming(int64_t now_epoch) const {
    size_t count = 0;
    for (const auto& m : entries_) {
        if (m.enabled && m.start_time > now_epoch) {
            count++;
        }
    }
    return count;
}
