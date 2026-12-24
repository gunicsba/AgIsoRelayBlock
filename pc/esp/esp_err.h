#pragma once
// The few ESP-IDF names the shared firmware files use, for the PC build.
using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0, ESP_FAIL = -1;
inline const char* esp_err_to_name(esp_err_t err) { return ESP_OK == err ? "ESP_OK" : "ESP_FAIL"; }
