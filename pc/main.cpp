// The relay block on a PC: the firmware's VT, AUX-N, interlock and driver code on a simulated board, on the bus of can-tcp-hub.
#include "keyboard.hpp"
#include "sim_board.hpp"

#include "automation/interlock.hpp"
#include "esp_log.h"
#include "io/buzzer_driver.hpp"
#include "io/input_driver.hpp"
#include "io/relay_driver.hpp"
#include "isobus/diagnostics.hpp"
#include "isobus/hardware_integration/can_hardware_interface.hpp"
#include "isobus/hardware_integration/proemion_canlink_interface.hpp"
#include "isobus/isobus/can_NAME.hpp"
#include "isobus/isobus/can_network_manager.hpp"
#include "isobus/isobus/can_stack_logger.hpp"
#include "isobus/vt_app.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

namespace {
std::atomic_bool running{true};

class Logger : public isobus::CANStackLogger {
    void sink_CAN_stack_log(LoggingLevel level, const std::string& text) override {
        pc_log(level >= LoggingLevel::Error ? 'E' : level == LoggingLevel::Warning ? 'W' : 'I', "stack", "%s", text.c_str());
    }
};

// The NAME of isobus/ecu_identity.cpp, with a fixed identity number in place of the one from the MAC
std::shared_ptr<isobus::InternalControlFunction> create_ecu() {
    constexpr uint32_t kIdentity = 0x1FDE80;
    isobus::NAME name(0);
    name.set_arbitrary_address_capable(true);
    name.set_industry_group(static_cast<uint8_t>(isobus::NAME::IndustryGroup::AgriculturalAndForestryEquipment));
    name.set_device_class(static_cast<uint8_t>(isobus::NAME::DeviceClass::NonSpecific));
    name.set_function_code(static_cast<uint8_t>(isobus::NAME::Function::IOController));
    name.set_manufacturer_code(1407);
    name.set_identity_number(kIdentity);
    return isobus::CANNetworkManager::CANNetwork.create_internal_control_function(name, 0, static_cast<uint8_t>(128 + kIdentity % 100));
}

std::string bits(uint8_t value) {
    std::string text;
    for (int i = 0; i < 8; ++i) {
        text += (value >> i) & 1 ? static_cast<char>('1' + i) : '-';
    }
    return text;
}

void print_status() {
    pc_log(' ', "board", "relays %s  inputs %s  buzzer %u", bits(sim::relays()).c_str(), bits(sim::inputs).c_str(),
           static_cast<unsigned>(sim::buzzes));
}
}  // namespace

int main(int argc, char** argv) {
    std::string address = "127.0.0.1:30004";  // the hub's last port by default; all of them are the same bus
    for (int i = 1; i < argc; ++i) {
        if (std::string("--interface") == argv[i] && i + 1 < argc) {
            address = argv[++i];
        } else {
            std::cout << "Options: --interface <hub or CANlink IP[:port]>\n";
            return 1;
        }
    }
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    keep_console_running();
    std::signal(SIGINT, [](int) { running = false; });

    static Logger logger;
    isobus::CANStackLogger::set_can_stack_logger_sink(&logger);
    isobus::CANStackLogger::set_log_level(isobus::CANStackLogger::LoggingLevel::Info);

    // The same order as app_main.cpp
    io::relay_driver::init();
    io::input_driver::init();
    automation::interlock::init();
    io::buzzer_driver::init();

    auto driver = std::make_shared<isobus::ProemionCANLinkInterface>(address);
    isobus::CANHardwareInterface::set_number_of_can_channels(1);
    isobus::CANHardwareInterface::assign_can_channel_frame_handler(0, driver);
    if (!isobus::CANHardwareInterface::start() || !driver->get_is_valid()) {
        std::cout << "Nincs kapcsolat: " << address << ". Fut a hub? / No connection, is the hub running?" << std::endl;
        return 1;
    }
    auto ecu = create_ecu();
    for (int i = 0; i < 100 && !ecu->get_address_valid(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    iso::diagnostics::init(ecu);
    iso::vt_app::init(ecu);

    std::cout << "\nAgIsoRelayBlock " << RELAYBLOCK_VERSION << ", virtuális relémodul / virtual relay block\n"
              << "1-8  DI1-DI8 bemenet be / ki, tiltja a párját   input on / off, locks its relay\n"
              << "h    relébővítő hiba be / ki (DM1)              relay expander fault on / off (DM1)\n"
              << "a    állapot                                    status\n"
              << "Ctrl+C: kilépés / quit\n" << std::endl;

    // without a console (tests) the same keys come as lines
    Keyboard keyboard;
    std::mutex lock;
    std::string typed;
    if (!keyboard.is_console()) {
        std::thread([&] {
            for (std::string line; std::getline(std::cin, line);) {
                const std::lock_guard<std::mutex> guard(lock);
                typed += line;
            }
        }).detach();
    }

    // From app_main.cpp's loop: the interlock, and the screen after every (re)connect
    bool was_connected = false, ever_connected = false;
    uint8_t shown_relays = sim::relays(), shown_inputs = sim::inputs;
    for (int tick = 0; running; ++tick) {
        std::string keys;
        for (int key = keyboard.read(); key >= 0; key = keyboard.read()) {
            keys += static_cast<char>(key);
        }
        {
            const std::lock_guard<std::mutex> guard(lock);
            keys += typed;
            typed.clear();
        }
        for (const char key : keys) {
            if (key == 3) {
                running = false;  // Ctrl+C, which some consoles hand over as a key
            } else if (key >= '1' && key <= '8') {
                sim::inputs ^= static_cast<uint8_t>(1u << (key - '1'));
            } else if (key == 'h') {
                sim::i2c_broken = !sim::i2c_broken;
                pc_log(' ', "board", "relay expander %s", sim::i2c_broken ? "does not answer" : "works");
            } else if (key == 'a') {
                print_status();
            }
        }

        automation::interlock::update();
        const bool connected = iso::vt_app::is_connected();
        if (connected != was_connected) {
            ESP_LOGI("app_main", "VT connection: %s", connected ? "CONNECTED" : "not connected (client retries automatically)");
            if (connected) {
                iso::vt_app::resync_display();
                ever_connected = true;
                iso::diagnostics::set_vt_connection_lost(false);
            } else if (ever_connected) {
                iso::diagnostics::set_vt_connection_lost(true);
            }
            was_connected = connected;
        }
        if (tick % 100 == 0) {
            iso::vt_app::refresh_wifi_client_count();
        }

        if (shown_relays != sim::relays() || shown_inputs != sim::inputs) {
            shown_relays = sim::relays();
            shown_inputs = sim::inputs;
            print_status();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    isobus::CANHardwareInterface::stop();
    std::cout.flush();
    std::_Exit(0);  // do not wait for the stack's threads
}
