#include "sim_board.hpp"

#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "io/buzzer_driver.hpp"
#include "io/i2c_bus.hpp"
#include "net/wifi_ap.hpp"

namespace sim {
std::atomic<uint8_t> inputs{0};
std::atomic<bool> i2c_broken{false};
std::atomic<uint32_t> buzzes{0};

namespace {
// TCA9554PWR registers after power-on: all pins are inputs
std::atomic<uint8_t> output_port{0xFF}, configuration{0xFF};
}  // namespace

uint8_t relays() { return static_cast<uint8_t>(output_port & ~configuration); }
}  // namespace sim

void pc_log(char level, const char* tag, const char* format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    static std::mutex lock;
    const std::lock_guard<std::mutex> guard(lock);
    std::printf("%c %s: %s\n", level, tag, text);
    std::fflush(stdout);
}

// The opto pulls the pin low while the input is driven
int gpio_get_level(gpio_num_t pin) { return (sim::inputs >> (pin - GPIO_NUM_4)) & 1 ? 0 : 1; }

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus, const i2c_device_config_t* config, i2c_master_dev_handle_t* device) {
    if (config->device_address != 0x20) {
        return ESP_FAIL;
    }
    *device = bus;
    return ESP_OK;
}

esp_err_t i2c_master_transmit(i2c_master_dev_handle_t, const uint8_t* data, size_t size, int) {
    if (sim::i2c_broken || size != 2) {
        return ESP_FAIL;
    }
    switch (data[0]) {
        case 0x01: sim::output_port = data[1]; return ESP_OK;
        case 0x03: sim::configuration = data[1]; return ESP_OK;
        default: return ESP_FAIL;
    }
}

namespace io::i2c_bus {
i2c_master_bus_handle_t handle() {
    static int bus;
    return &bus;
}
}  // namespace io::i2c_bus

namespace io::buzzer_driver {
void init() {}
void pulse(uint32_t) {
    ++sim::buzzes;
    ESP_LOGI("buzzer", "beep");
}
}  // namespace io::buzzer_driver

// No WiFi here, only what the VT panel shows and changes
namespace net::wifi_ap {
namespace {
std::mutex g_lock;
bool g_enabled = true;
std::string g_password = "virtual-demo";
}  // namespace

void init() {}
bool is_enabled() {
    const std::lock_guard<std::mutex> guard(g_lock);
    return g_enabled;
}
void set_enabled(bool enabled) {
    const std::lock_guard<std::mutex> guard(g_lock);
    g_enabled = enabled;
}
std::string get_ssid() { return "AgIsoBlock-DEMO"; }
std::string get_password() {
    const std::lock_guard<std::mutex> guard(g_lock);
    return g_password;
}
bool set_password(const std::string& password) {
    if (password.size() < 8) {
        return false;
    }
    const std::lock_guard<std::mutex> guard(g_lock);
    g_password = password;
    return true;
}
uint8_t get_connected_client_count() { return 0; }
}  // namespace net::wifi_ap
