#pragma once

#include <atomic>
#include <cstdint>

// The simulated Waveshare board under the firmware's own drivers: the TCA9554PWR relay expander on I2C,
// the opto-isolated inputs on GPIO4..GPIO11, the buzzer and the WiFi AP.
namespace sim {

extern std::atomic<uint8_t> inputs;      // bit 0 = DI1, set = the input is driven
extern std::atomic<bool> i2c_broken;     // the relay expander doesn't answer
extern std::atomic<uint32_t> buzzes;     // buzzer pulses since the start

uint8_t relays();                        // bit 0 = relay 1, from the expander's pins

}  // namespace sim
