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

#include <time.h>

#include <functional>
#include <string>
#include <vector>

#include "message_provider.h"
#include "timed_message_store.h"

class TimedMessageProvider : public MessageProvider {
public:
    TimedMessageProvider(TimedMessageStore& store,
                         std::function<time_t()> time_fn = nullptr,
                         std::function<uint32_t()> millis_fn = nullptr);

    const ProviderMetadata& getMetadata() const override;
    FetchResult fetchData() override;
    std::vector<std::string> getMessages() const override;
    uint32_t getDefaultPollIntervalMs() const override { return 1000; }
    ProviderStatus getStatus() const override;
    void resetState() override;

private:
    TimedMessageStore& store_;
    std::function<time_t()> time_fn_;
    std::function<uint32_t()> millis_fn_;
    ProviderMetadata metadata_;

    std::vector<std::string> current_messages_;
    uint32_t current_entry_id_ = 0;
    ProviderStatus status_;
};
