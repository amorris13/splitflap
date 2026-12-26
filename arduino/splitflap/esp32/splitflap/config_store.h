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

#include <string>

#include "../core/arduino_json.h"
#include "display_scheduler.h"
#include "provider_types.h"

class ConfigStore {
public:
    static constexpr const char* CONFIG_PATH = "/config.json";
    static constexpr int CONFIG_VERSION = 1;

    static bool load(StorageIO& io, DisplayScheduler& scheduler, std::string& error_out);
    static bool save(StorageIO& io, const DisplayScheduler& scheduler, std::string& error_out);
    static bool resetToDefaults(StorageIO& io, DisplayScheduler& scheduler, std::string& error_out);

    static bool parseAndValidateDisplaySettings(JsonObjectConst in,
                                                DisplaySettings& settings,
                                                std::string& error_out);
    static bool parseProviderEntries(JsonArrayConst in,
                                     std::vector<ProviderEntryConfig>& out,
                                     std::string& error_out);

    static void serializeDisplaySettings(const DisplaySettings& settings, JsonObject out);
    static void serializeConfigForApi(const DisplayScheduler& scheduler, JsonDocument& out);
};
