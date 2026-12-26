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

#include <string>
#include <vector>

#include "../core/arduino_json.h"
#include "provider_types.h"

enum class FetchResult {
    ERROR,
    NO_CHANGE,
    UPDATE,
};

class MessageProvider {
public:
    virtual ~MessageProvider() = default;

    virtual const ProviderMetadata& getMetadata() const = 0;
    virtual FetchResult fetchData() = 0;
    virtual std::vector<std::string> getMessages() const = 0;

    // Optional provider-specific default poll interval (0 = use global request_interval_ms)
    virtual uint32_t getDefaultPollIntervalMs() const { return 0; }

    // Return true for providers that perform blocking network I/O in fetchData()
    // and manage their own internal synchronization. Local providers are fetched
    // under the scheduler mutex to prevent concurrent mutation races.
    virtual bool isNetworkBound() const { return false; }

    // Provider-specific settings serialization & validation
    virtual void serializeConfig(JsonObject out) const { (void)out; }
    virtual bool applyConfig(JsonObjectConst in, std::string& error_out) {
        (void)in;
        (void)error_out;
        return true;
    }

    // Runtime diagnostics for web UI status badges
    virtual ProviderStatus getStatus() const = 0;

    // Called when disabled, reset, or factory-resetting configuration
    virtual void resetState() {}
    virtual void resetConfigToDefaults() {}
};
