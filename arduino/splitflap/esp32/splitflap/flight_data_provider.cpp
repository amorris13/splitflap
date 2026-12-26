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
#if HTTP
#include "flight_data_provider.h"

#include <HTTPClient.h>
#include <stdio.h>
#include <time.h>

#include "../core/arduino_json.h"
#include "../core/semaphore_guard.h"

FlightDataProvider::FlightDataProvider(DisplayTask& display_task, Logger& logger)
    : display_task_(display_task),
      logger_(logger),
      metadata_{
          "flight",
          "Nearby Flights",
          "Displays nearby aircraft callsign and route from local ADS-B feed",
          true,
          ProviderTier::TIER_INTERRUPT,
          "",
          {
              {"adsb_url", "ADS-B Feed URL", ConfigFieldType::STRING, "",
               "Local dump1090 / tar1090 aircraft.json endpoint", false, 0, false, 0},
              {"route_api_url", "Route Lookup URL", ConfigFieldType::STRING, "",
               "Prefix URL appended with callsign (e.g. https://api.adsbdb.com/v0/callsign/)",
               false, 0, false, 0},
              {"lat", "Home Latitude", ConfigFieldType::NUMBER, "deg",
               "Decimal latitude of the display location", true, -90.0, true, 90.0},
              {"lng", "Home Longitude", ConfigFieldType::NUMBER, "deg",
               "Decimal longitude of the display location", true, -180.0, true, 180.0},
              {"max_distance_km", "Max Distance", ConfigFieldType::NUMBER, "km",
               "Maximum horizontal radius to detect aircraft", true, 0.1, true, 500.0},
              {"max_alt_ft", "Max Altitude", ConfigFieldType::NUMBER, "ft",
               "Ignore aircraft flying above this geometric altitude", true, 100.0, true, 60000.0},
              {"low_alt_ft", "Low Altitude Threshold", ConfigFieldType::NUMBER, "ft",
               "Aircraft below this altitude must be within Low Alt Max Distance", true, 0.0, true, 60000.0},
              {"low_max_distance_km", "Low Alt Max Distance", ConfigFieldType::NUMBER, "km",
               "Tighter radius for low-flying aircraft", true, 0.1, true, 500.0},
              {"prefer_commercial", "Prefer Commercial Flights", ConfigFieldType::BOOLEAN, "",
               "Prioritize airline callsigns (e.g. QFA401) over general aviation", false, 0, false, 0},
          },
      },
      mutex_(xSemaphoreCreateMutex()) {
    assert(mutex_ != NULL);
    status_.summary = "Not yet polled";
}

FlightDataProvider::~FlightDataProvider() {
    if (mutex_ != NULL) {
        vSemaphoreDelete(mutex_);
    }
}

const ProviderMetadata& FlightDataProvider::getMetadata() const {
    return metadata_;
}

void FlightDataProvider::serializeConfig(JsonObject out) const {
    SemaphoreGuard lock(mutex_);
    out["adsb_url"] = config_.adsb_url.c_str();
    out["route_api_url"] = config_.route_api_url.c_str();
    out["lat"] = config_.lat;
    out["lng"] = config_.lng;
    out["max_distance_km"] = config_.max_distance_km;
    out["max_alt_ft"] = config_.max_alt_ft;
    out["low_alt_ft"] = config_.low_alt_ft;
    out["low_max_distance_km"] = config_.low_max_distance_km;
    out["prefer_commercial"] = config_.prefer_commercial;
}

static bool readBoundedDouble(JsonObjectConst in,
                              const char* key,
                              double min_val,
                              double max_val,
                              double& out,
                              std::string& error_out) {
    if (!in.containsKey(key)) {
        return true;
    }
    if (!in[key].is<double>() && !in[key].is<float>() && !in[key].is<int>() &&
        !in[key].is<long>()) {
        error_out = std::string(key) + " must be a number";
        return false;
    }
    double val = in[key].as<double>();
    if (val < min_val || val > max_val) {
        error_out = std::string(key) + " out of allowed range";
        return false;
    }
    out = val;
    return true;
}

bool FlightDataProvider::applyConfig(JsonObjectConst in, std::string& error_out) {
    FlightConfig next;
    {
        SemaphoreGuard lock(mutex_);
        next = config_;
    }

    if (in.containsKey("adsb_url")) {
        const char* url = in["adsb_url"];
        if (!url || url[0] == '\0') {
            error_out = "adsb_url must be non-empty";
            return false;
        }
        std::string url_str(url);
        if (url_str.size() > 256 ||
            (url_str.find("http://") != 0 && url_str.find("https://") != 0)) {
            error_out = "adsb_url must start with http:// or https://";
            return false;
        }
        next.adsb_url = url_str;
    }

    if (in.containsKey("route_api_url")) {
        const char* url = in["route_api_url"];
        if (!url) {
            error_out = "route_api_url must be a string";
            return false;
        }
        std::string url_str(url);
        if (!url_str.empty() &&
            (url_str.size() > 256 ||
             (url_str.find("http://") != 0 && url_str.find("https://") != 0))) {
            error_out = "route_api_url must be empty or start with http:// or https://";
            return false;
        }
        next.route_api_url = url_str;
    }

    if (!readBoundedDouble(in, "lat", -90.0, 90.0, next.lat, error_out) ||
        !readBoundedDouble(in, "lng", -180.0, 180.0, next.lng, error_out) ||
        !readBoundedDouble(in, "max_distance_km", 0.1, 500.0, next.max_distance_km, error_out) ||
        !readBoundedDouble(in, "max_alt_ft", 100.0, 60000.0, next.max_alt_ft, error_out) ||
        !readBoundedDouble(in, "low_alt_ft", 0.0, 60000.0, next.low_alt_ft, error_out) ||
        !readBoundedDouble(in, "low_max_distance_km", 0.1, 500.0, next.low_max_distance_km,
                           error_out)) {
        return false;
    }

    if (in.containsKey("prefer_commercial")) {
        if (!in["prefer_commercial"].is<bool>()) {
            error_out = "prefer_commercial must be a boolean";
            return false;
        }
        next.prefer_commercial = in["prefer_commercial"].as<bool>();
    }

    {
        SemaphoreGuard lock(mutex_);
        config_ = next;
        // Clear cached flight so new filter rules apply immediately on the next poll
        current_callsign_.clear();
        messages_.clear();
        status_.active = false;
        status_.message_count = 0;
    }
    return true;
}

void FlightDataProvider::resetConfigToDefaults() {
    SemaphoreGuard lock(mutex_);
    config_ = FlightConfig();
}

void FlightDataProvider::resetState() {
    SemaphoreGuard lock(mutex_);
    current_callsign_.clear();
    messages_.clear();
    status_.active = false;
    status_.message_count = 0;
}

std::vector<std::string> FlightDataProvider::getMessages() const {
    SemaphoreGuard lock(mutex_);
    return messages_;
}

ProviderStatus FlightDataProvider::getStatus() const {
    SemaphoreGuard lock(mutex_);
    return status_;
}

FetchResult FlightDataProvider::fetchData() {
    FlightConfig cfg;
    {
        SemaphoreGuard lock(mutex_);
        cfg = config_;
    }

    uint32_t start = millis();
    (void)start;
    HTTPClient http;
    http.setTimeout(3000);

    // Perform network I/O outside mutex
    http.begin(cfg.adsb_url.c_str());
    http.useHTTP10(true);

    log_d("Sending adsb request to %s", cfg.adsb_url.c_str());
    int http_code = http.GET();
    log_d("Finished request in %lu millis.", millis() - start);

    if (http_code > 0 && http_code < 400) {
        log_d("Response code: %d Data length: %d", http_code, http.getSize());

        StaticJsonDocument<200> filter;
        filter["aircraft"][0]["hex"] = true;
        filter["aircraft"][0]["flight"] = true;
        filter["aircraft"][0]["alt_geom"] = true;
        filter["aircraft"][0]["lat"] = true;
        filter["aircraft"][0]["lon"] = true;

        DynamicJsonDocument doc(4096);
        DeserializationError err =
            deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
        http.end();

        if (err) {
            SemaphoreGuard lock(mutex_);
            status_.last_fetch_millis = millis();
            status_.healthy = false;
            status_.last_error = std::string("ADS-B JSON parse error: ") + err.c_str();
            status_.summary = "JSON parse error";
            log_d("Error parsing response! %s", err.c_str());
            return FetchResult::ERROR;
        }

        return handleData(doc, cfg);
    }

    std::string err_msg;
    if (http_code <= 0) {
        err_msg = std::string("ADS-B HTTP ") + intToString(http_code) + ": " +
                  http.errorToString(http_code).c_str();
    } else {
        err_msg = std::string("ADS-B HTTP status ") + intToString(http_code);
    }
    http.end();

    SemaphoreGuard lock(mutex_);
    status_.last_fetch_millis = millis();
    status_.healthy = false;
    status_.last_error = err_msg;
    status_.summary = err_msg;
    log_d("%s", err_msg.c_str());
    return FetchResult::ERROR;
}

FetchResult FlightDataProvider::handleData(const DynamicJsonDocument& json,
                                           const FlightConfig& cfg) {
    JsonArrayConst aircrafts = json["aircraft"].as<JsonArrayConst>();
    std::vector<AircraftSample> samples;
    samples.reserve(aircrafts.size());

    for (JsonObjectConst aircraft : aircrafts) {
        AircraftSample sample;
        const char* hex = aircraft["hex"] | "";
        sample.hex = hex;

        const char* flight = aircraft["flight"];
        if (flight && flight[0] != '\0') {
            sample.has_flight = true;
            sample.callsign = flight;
        }

        if (aircraft.containsKey("lat") && aircraft.containsKey("lon")) {
            sample.has_position = true;
            sample.lat = aircraft["lat"].as<double>();
            sample.lon = aircraft["lon"].as<double>();
        }
        sample.alt_ft = aircraft["alt_geom"] | 0.0;
        samples.push_back(sample);
    }

    SelectedFlight best = selectBestFlight(samples, cfg);
    size_t total_tracked = aircrafts.size();
    uint32_t now_ms = millis();

    if (!best.found) {
        char sum_buf[64];
        snprintf(sum_buf, sizeof(sum_buf), "No nearby planes (%u tracked)",
                 static_cast<unsigned>(total_tracked));

        SemaphoreGuard lock(mutex_);
        status_.last_fetch_millis = now_ms;
        status_.last_success_millis = now_ms;
        status_.healthy = true;
        status_.last_error.clear();
        status_.active = false;
        status_.message_count = 0;
        status_.summary = sum_buf;

        bool had_messages = !messages_.empty();
        // Always clear current_callsign_ so a returning plane with the same callsign is detected
        current_callsign_.clear();
        messages_.clear();
        return had_messages ? FetchResult::UPDATE : FetchResult::NO_CHANGE;
    }

    log_d("Nearest plane %s %s at %.2fkm", best.hex.c_str(), best.callsign.c_str(),
          best.distance_km);

    bool already_showing = false;
    {
        SemaphoreGuard lock(mutex_);
        already_showing = (!current_callsign_.empty() && best.callsign == current_callsign_ &&
                           !messages_.empty());
    }

    char sum_buf[80];
    snprintf(sum_buf, sizeof(sum_buf), "%s (%.1fkm) - %u tracked", best.callsign.c_str(),
             best.distance_km, static_cast<unsigned>(total_tracked));

    if (already_showing) {
        SemaphoreGuard lock(mutex_);
        status_.last_fetch_millis = now_ms;
        status_.last_success_millis = now_ms;
        status_.healthy = true;
        status_.last_error.clear();
        status_.active = true;
        status_.message_count = messages_.size();
        status_.summary = sum_buf;
        return FetchResult::NO_CHANGE;
    }

    // Lookup route outside mutex
    std::string route_err;
    std::vector<std::string> next_msgs =
        fetchRouteMessages(best.callsign, cfg.route_api_url, route_err);
    if (next_msgs.empty()) {
        next_msgs.push_back(best.callsign);
    }

    SemaphoreGuard lock(mutex_);
    current_callsign_ = best.callsign;
    messages_ = next_msgs;
    status_.last_fetch_millis = now_ms;
    status_.last_success_millis = now_ms;
    status_.healthy = true;
    status_.last_error = route_err;
    status_.active = true;
    status_.message_count = messages_.size();
    status_.summary = sum_buf;
    return FetchResult::UPDATE;
}

std::vector<std::string> FlightDataProvider::fetchRouteMessages(const std::string& callsign,
                                                                const std::string& route_api_url,
                                                                std::string& route_error_out) {
    std::vector<std::string> result;
    if (route_api_url.empty()) {
        result.push_back(callsign);
        return result;
    }

    uint32_t start = millis();
    (void)start;
    HTTPClient http;
    http.setTimeout(3000);

    std::string full_url = route_api_url + callsign;
    http.begin(full_url.c_str());
    http.useHTTP10(true);

    log_d("Sending route request: %s", full_url.c_str());
    int http_code = http.GET();
    log_d("Finished route request in %lu millis.", millis() - start);

    if (http_code > 0 && http_code < 400) {
        StaticJsonDocument<200> filter;
        filter["response"]["flightroute"]["callsign_iata"] = true;
        filter["response"]["flightroute"]["origin"]["iata_code"] = true;
        filter["response"]["flightroute"]["destination"]["iata_code"] = true;

        DynamicJsonDocument doc(2048);
        DeserializationError err =
            deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
        http.end();

        if (err) {
            route_error_out = std::string("Route parse error: ") + err.c_str();
            result.push_back(callsign);
            return result;
        }

        JsonObjectConst route = doc["response"]["flightroute"].as<JsonObjectConst>();
        if (route.isNull()) {
            log_d("No flight route for callsign %s", callsign.c_str());
            result.push_back(callsign);
            return result;
        }

        const char* callsign_iata = route["callsign_iata"] | "";
        if (callsign_iata[0] != '\0') {
            result.emplace_back(callsign_iata);
        } else {
            result.push_back(callsign);
        }

        const char* origin = route["origin"]["iata_code"] | "";
        const char* destination = route["destination"]["iata_code"] | "";
        if (origin[0] != '\0' || destination[0] != '\0') {
            result.push_back(std::string(origin) + std::string(destination));
        }
        return result;
    }

    route_error_out = "Route lookup HTTP " + intToString(http_code);
    http.end();
    result.push_back(callsign);
    return result;
}
#endif
