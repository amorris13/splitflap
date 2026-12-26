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

#include "../core/arduino_json.h"
#include "provider_types.h"

struct TimedMessage {
    uint32_t id = 0;
    std::string label;
    int64_t start_time = 0;
    int32_t duration_seconds = 60;
    std::vector<std::string> messages;
    bool enabled = true;
};

class TimedMessageStore {
public:
    static constexpr const char* TIMED_MESSAGES_PATH = "/timed_msgs.json";
    static constexpr size_t MAX_TIMED_MESSAGES = 500;

    bool load(StorageIO& io);
    bool save(StorageIO& io) const;

    const std::vector<TimedMessage>& list() const { return entries_; }

    bool add(TimedMessage msg, uint32_t& out_id, std::string& error_out, StorageIO* io = nullptr);
    bool update(const TimedMessage& msg, std::string& error_out, StorageIO* io = nullptr);
    bool remove(uint32_t id, StorageIO* io = nullptr);
    void removeAll(StorageIO* io = nullptr);
    size_t removeExpired(int64_t now_epoch, StorageIO* io = nullptr);
    bool importBatch(const std::vector<TimedMessage>& entries,
                     bool replace,
                     size_t& imported_count,
                     std::string& error_out,
                     StorageIO* io = nullptr);

    const TimedMessage* findActive(int64_t now_epoch) const;
    size_t countUpcoming(int64_t now_epoch) const;

    static void serializeTimedMessage(const TimedMessage& msg, JsonObject out);
    static bool deserializeTimedMessage(JsonObjectConst in,
                                        TimedMessage& out,
                                        std::string& error_out,
                                        bool require_id = false);

private:
    static bool validate(const TimedMessage& msg, std::string& error_out);
    void sortEntries();

    std::vector<TimedMessage> entries_;
    uint32_t next_id_ = 1;
};
