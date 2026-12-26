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
#include "flight_filter.h"

#include <cctype>
#include <cmath>

#include "geo_distance.h"

std::string trimCallsign(const std::string& raw) {
    size_t start = 0;
    while (start < raw.size() && std::isspace(static_cast<unsigned char>(raw[start]))) {
        start++;
    }
    size_t end = raw.size();
    while (end > start && std::isspace(static_cast<unsigned char>(raw[end - 1]))) {
        end--;
    }
    return raw.substr(start, end - start);
}

bool isCommercialCallsign(const std::string& callsign) {
    // Matches 3 ASCII letters followed by at least 1 ASCII digit (e.g. QFA401, VOZ812)
    if (callsign.size() < 4) {
        return false;
    }
    for (size_t i = 0; i < 3; i++) {
        if (!std::isalpha(static_cast<unsigned char>(callsign[i]))) {
            return false;
        }
    }
    return std::isdigit(static_cast<unsigned char>(callsign[3])) != 0;
}

static bool isBetterCandidate(const SelectedFlight& current,
                              double candidate_dist,
                              const std::string& candidate_callsign,
                              bool prefer_commercial) {
    if (!current.found) {
        return true;
    }
    if (prefer_commercial) {
        bool cur_comm = isCommercialCallsign(current.callsign);
        bool cand_comm = isCommercialCallsign(candidate_callsign);
        if (cur_comm != cand_comm) {
            return cand_comm;
        }
    }
    return candidate_dist < current.distance_km;
}

SelectedFlight selectBestFlight(const std::vector<AircraftSample>& samples,
                                const FlightConfig& cfg) {
    SelectedFlight best;

    for (const auto& aircraft : samples) {
        if (!aircraft.has_flight || !aircraft.has_position) {
            continue;
        }
        std::string callsign = trimCallsign(aircraft.callsign);
        if (callsign.empty()) {
            continue;
        }
        if (std::isnan(aircraft.lat) || std::isnan(aircraft.lon)) {
            continue;
        }

        double dist = great_circle_distance(cfg.lat, cfg.lng, aircraft.lat, aircraft.lon);
        if (std::isnan(dist) || dist > cfg.max_distance_km) {
            continue;
        }
        if (aircraft.alt_ft > cfg.max_alt_ft) {
            continue;
        }
        if (aircraft.alt_ft < cfg.low_alt_ft && dist > cfg.low_max_distance_km) {
            continue;
        }

        if (isBetterCandidate(best, dist, callsign, cfg.prefer_commercial)) {
            best.found = true;
            best.hex = aircraft.hex;
            best.callsign = callsign;
            best.distance_km = dist;
            best.alt_ft = aircraft.alt_ft;
        }
    }

    return best;
}
