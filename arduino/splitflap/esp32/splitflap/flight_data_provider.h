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

#include <Arduino.h>
#include <WiFi.h>

#include <string>
#include <vector>

#include "../core/arduino_json.h"
#include "../core/logger.h"
#include "display_task.h"
#include "flight_filter.h"
#include "message_provider.h"

class FlightDataProvider : public MessageProvider {
public:
    FlightDataProvider(DisplayTask& display_task, Logger& logger);
    ~FlightDataProvider();

    const ProviderMetadata& getMetadata() const override;
    FetchResult fetchData() override;
    std::vector<std::string> getMessages() const override;
    bool isNetworkBound() const override { return true; }

    void serializeConfig(JsonObject out) const override;
    bool applyConfig(JsonObjectConst in, std::string& error_out) override;

    ProviderStatus getStatus() const override;
    void resetState() override;
    void resetConfigToDefaults() override;

private:
    FetchResult handleData(const DynamicJsonDocument& json, const FlightConfig& cfg);
    std::vector<std::string> fetchRouteMessages(const std::string& callsign,
                                                const std::string& route_api_url,
                                                std::string& route_error_out);

    DisplayTask& display_task_;
    Logger& logger_;
    ProviderMetadata metadata_;
    SemaphoreHandle_t mutex_;

    FlightConfig config_;
    std::vector<std::string> messages_;
    std::string current_callsign_;
    ProviderStatus status_;
};
