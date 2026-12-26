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

#include <stdint.h>

#include <functional>
#include <string>
#include <vector>

#include "message_provider.h"

struct ManualOverrideInfo {
    bool active = false;
    std::vector<std::string> messages;
    uint32_t duration_seconds = 0;
    uint32_t remaining_seconds = 0;
};

class ManualMessageProvider : public MessageProvider {
public:
    explicit ManualMessageProvider(std::function<uint32_t()> millis_fn = nullptr);

    const ProviderMetadata& getMetadata() const override;
    FetchResult fetchData() override;
    std::vector<std::string> getMessages() const override;
    uint32_t getDefaultPollIntervalMs() const override { return 500; }
    ProviderStatus getStatus() const override;
    void resetState() override;

    bool setOverride(const std::vector<std::string>& messages,
                     uint32_t duration_seconds,
                     uint32_t now_ms,
                     std::string& error_out);
    void clearOverride();
    ManualOverrideInfo getOverrideInfo(uint32_t now_ms) const;

private:
    uint32_t nowMillis() const;
    bool isExpired(uint32_t now_ms) const;

    std::function<uint32_t()> millis_fn_;
    ProviderMetadata metadata_;

    bool active_ = false;
    bool dirty_ = false;
    std::vector<std::string> messages_;
    uint32_t set_at_ms_ = 0;
    uint32_t duration_seconds_ = 0;  // 0 = indefinite
    uint32_t last_fetch_ms_ = 0;
    uint32_t last_success_ms_ = 0;
};
