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
#include <vector>

struct FlightConfig {
    std::string adsb_url = "http://raspberrypi:8080/data/aircraft.json";
    std::string route_api_url = "https://api.adsbdb.com/v0/callsign/";
    double lat = -33.9429;
    double lng = 151.2562;
    double max_distance_km = 2.5;
    double max_alt_ft = 7000.0;
    double low_alt_ft = 1000.0;
    double low_max_distance_km = 1.0;
    bool prefer_commercial = true;
};

struct AircraftSample {
    std::string hex;
    std::string callsign;
    double lat = 0.0;
    double lon = 0.0;
    double alt_ft = 0.0;
    bool has_flight = false;
    bool has_position = false;
};

struct SelectedFlight {
    bool found = false;
    std::string hex;
    std::string callsign;
    double distance_km = 0.0;
    double alt_ft = 0.0;
};

std::string trimCallsign(const std::string& raw);
bool isCommercialCallsign(const std::string& callsign);
SelectedFlight selectBestFlight(const std::vector<AircraftSample>& samples, const FlightConfig& cfg);
