#pragma once
// The I2C calls of io/relay_driver.cpp, talking to the simulated TCA9554PWR (sim_board.cpp).
#include <cstddef>
#include <cstdint>
#include "esp_err.h"
using i2c_master_bus_handle_t = void*;
using i2c_master_dev_handle_t = void*;
enum i2c_addr_bit_len_t { I2C_ADDR_BIT_LEN_7 };
struct i2c_device_config_t {
    i2c_addr_bit_len_t dev_addr_length;
    uint16_t device_address;
    uint32_t scl_speed_hz;
};
esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus, const i2c_device_config_t* config, i2c_master_dev_handle_t* device);
esp_err_t i2c_master_transmit(i2c_master_dev_handle_t device, const uint8_t* data, size_t size, int timeout_ms);
