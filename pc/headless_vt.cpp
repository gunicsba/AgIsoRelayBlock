// A Virtual Terminal without a screen and an AUX-N joystick next to it, for testing over the hub.
// From the AgIsoStripTill project (MIT, same author), with the joystick added. Reads commands from the standard input:
//   key <id> [ms]           press a soft key object, keep it pressed for ms
//   get <id>                print the value of a string, or the fill type of a fill attributes object
//   assign <function> <in>  assign an auxiliary function to the joystick's input
//   unassign <function>
//   aux <in> <0|1>          the joystick's input goes on or off
//   dm1                     print the last DM1 since the previous dm1 command, or none
//   connect                 wait for the pool, 30 s at most
//   wait <ms>
#include "isobus/hardware_integration/can_hardware_interface.hpp"
#include "isobus/hardware_integration/proemion_canlink_interface.hpp"
#include "isobus/isobus/can_network_manager.hpp"
#include "isobus/isobus/isobus_virtual_terminal_server.hpp"

#include "isobus/utility/system_timing.hpp"

#include <array>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

using namespace isobus;
using Client = std::shared_ptr<VirtualTerminalServerManagedWorkingSet>;

class HeadlessVT : public VirtualTerminalServer
{
public:
	explicit HeadlessVT(std::shared_ptr<InternalControlFunction> cf) :
	  VirtualTerminalServer(cf) {}
	using VirtualTerminalServer::update;
	bool get_is_enough_memory(std::uint32_t) const override { return true; }
	VTVersion get_version() const override { return VTVersion::Version4; }
	std::uint8_t get_number_of_navigation_soft_keys() const override { return 0; }
	std::uint8_t get_soft_key_descriptor_x_pixel_width() const override { return 60; }
	std::uint8_t get_soft_key_descriptor_y_pixel_height() const override { return 60; }
	std::uint8_t get_number_of_possible_virtual_soft_keys_in_soft_key_mask() const override { return 64; }
	std::uint8_t get_number_of_physical_soft_keys() const override { return 12; }
	std::uint16_t get_data_mask_area_size_x_pixels() const override { return 480; }
	std::uint16_t get_data_mask_area_size_y_pixels() const override { return 480; }
	void suspend_working_set(Client) override { std::cout << "POOL REFUSED" << std::endl; }
	SupportedWideCharsErrorCode get_supported_wide_chars(std::uint8_t, std::uint16_t, std::uint16_t, std::uint8_t &count, std::vector<std::uint8_t> &) override
	{
		count = 0;
		return SupportedWideCharsErrorCode::AnyOtherError;
	}
	std::vector<std::array<std::uint8_t, 7>> get_versions(NAME) override { return {}; }
	std::vector<std::uint8_t> get_supported_objects() const override
	{
		std::vector<std::uint8_t> all;
		for (std::uint8_t i = 0; i < 30; i++)
			all.push_back(i);
		return all;
	}
	std::vector<std::uint8_t> load_version(const std::vector<std::uint8_t> &, NAME) override { return {}; }
	bool save_version(const std::vector<std::uint8_t> &, const std::vector<std::uint8_t> &, NAME) override { return true; }
	bool delete_version(const std::vector<std::uint8_t> &, NAME) override { return true; }
	bool delete_all_versions(NAME) override { return true; }
	bool delete_object_pool(NAME) override { return true; }
	Client current() const
	{
		return managedWorkingSetList.empty() ? nullptr : managedWorkingSetList.front();
	}
};

int main(int argc, char **argv)
{
	auto driver = std::make_shared<ProemionCANLinkInterface>(argc > 1 ? argv[1] : "127.0.0.1:30000");
	CANHardwareInterface::set_number_of_can_channels(1);
	CANHardwareInterface::assign_can_channel_frame_handler(0, driver);
	if (!CANHardwareInterface::start() || !driver->get_is_valid())
	{
		std::cout << "no connection" << std::endl;
		return 1;
	}
	NAME name(0);
	name.set_arbitrary_address_capable(true);
	name.set_industry_group(2);
	name.set_function_code(static_cast<std::uint8_t>(NAME::Function::VirtualTerminal));
	name.set_identity_number(1);
	name.set_manufacturer_code(1407);
	auto cf = CANNetworkManager::CANNetwork.create_internal_control_function(name, 0, 0x26);
	NAME joystickName(0);
	joystickName.set_arbitrary_address_capable(true);
	joystickName.set_industry_group(2);
	joystickName.set_function_code(static_cast<std::uint8_t>(NAME::Function::AuxiliaryValveControl));
	joystickName.set_identity_number(2);
	joystickName.set_manufacturer_code(1407);
	auto joystick = CANNetworkManager::CANNetwork.create_internal_control_function(joystickName, 0, 0x90);

	constexpr std::uint32_t VT_TO_ECU = 0xE600, ECU_TO_VT = 0xE700, DM1 = 0xFECA;
	static std::mutex dm1Lock;
	static std::string dm1 = "none";
	CANNetworkManager::CANNetwork.add_any_control_function_parameter_group_number_callback(DM1, [](const CANMessage &message, void *) {
		std::ostringstream text;
		for (const auto byte : message.get_data())
			text << std::hex << std::setw(2) << std::setfill('0') << int(byte);
		const std::lock_guard<std::mutex> guard(dm1Lock);
		dm1 = text.str();
	}, nullptr);
	{
		HeadlessVT vt(cf);
		vt.initialize();
		std::map<std::uint16_t, bool> inputs;
		auto sendInput = [&](std::uint16_t input) {
			const std::array<std::uint8_t, 8> status = { 0x26, std::uint8_t(input), std::uint8_t(input >> 8), std::uint8_t(inputs[input]), 0, 0xFF, 0xFF, 0 };
			CANNetworkManager::CANNetwork.send_can_message(VT_TO_ECU, status.data(), 8, joystick, nullptr, CANIdentifier::CANPriority::Priority3);
		};
		std::uint32_t lastAlive = 0, lastInputs = 0;
		bool parsed = false;
		auto run = [&](int ms) {
			const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
			while (std::chrono::steady_clock::now() < end)
			{
				vt.update();
				const auto ws = vt.current();
				if (!parsed && ws && ws->get_object_by_id(1560)) // the last object of the pool
				{
					parsed = true;
					std::cout << "pool parsed: ok, " << ws->get_object_tree().size() << " objects" << std::endl;
				}
				// like a real input unit: alive every 100 ms, and its inputs again every second also when idle
				if (SystemTiming::time_expired_ms(lastAlive, 100))
				{
					lastAlive = SystemTiming::get_timestamp_ms();
					const std::array<std::uint8_t, 8> alive = { 0x23, 1, 0, 1, 0xFF, 0xFF, 0xFF, 0xFF };
					CANNetworkManager::CANNetwork.send_can_message(ECU_TO_VT, alive.data(), 8, joystick, nullptr, CANIdentifier::CANPriority::Priority3);
				}
				if (SystemTiming::time_expired_ms(lastInputs, 1000))
				{
					lastInputs = SystemTiming::get_timestamp_ms();
					for (const auto &input : inputs)
						sendInput(input.first);
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
		};
		auto assign = [&](Client ws, std::uint64_t unit, std::uint8_t type, std::uint16_t input, std::uint16_t function) {
			std::vector<std::uint8_t> command = { 0x24 };
			for (int i = 0; i < 8; i++)
				command.push_back(static_cast<std::uint8_t>(unit >> (8 * i)));
			for (const auto byte : { int(type), input & 0xFF, input >> 8, function & 0xFF, function >> 8 })
				command.push_back(static_cast<std::uint8_t>(byte));
			CANNetworkManager::CANNetwork.send_can_message(VT_TO_ECU, command.data(), 14, cf, ws->get_control_function());
			run(400);
		};
		std::string line;
		while (std::getline(std::cin, line))
		{
			std::istringstream in(line);
			std::string what;
			in >> what;
			auto ws = vt.current();
			long a = 0, b = 0;
			if ("wait" == what)
			{
				in >> a;
				run(a);
			}
			else if ("connect" == what)
			{
				for (int i = 0; i < 300 && !parsed; i++)
					run(100);
				if (!parsed)
					std::cout << "pool parsed: no pool" << std::endl;
			}
			else if ("dm1" == what)
			{
				const std::lock_guard<std::mutex> guard(dm1Lock);
				std::cout << "dm1 " << dm1 << std::endl;
				dm1 = "none";
			}
			else if (!ws)
			{
				std::cout << "no working set" << std::endl;
			}
			else if ("key" == what)
			{
				in >> a >> b;
				auto send = [&](VirtualTerminalBase::KeyActivationCode code) {
					vt.send_soft_key_activation_message(code, static_cast<std::uint16_t>(a), 1100, 1, ws->get_control_function());
				};
				send(VirtualTerminalBase::KeyActivationCode::ButtonPressedOrLatched);
				for (; b > 0; b -= 200)
				{
					run(static_cast<int>(std::min(b, 200L)));
					send(VirtualTerminalBase::KeyActivationCode::ButtonStillHeld);
				}
				run(50);
				send(VirtualTerminalBase::KeyActivationCode::ButtonUnlatchedOrReleased);
				run(200);
			}
			else if ("assign" == what)
			{
				in >> a >> b;
				assign(ws, joystickName.get_full_name(), 2, static_cast<std::uint16_t>(b), static_cast<std::uint16_t>(a)); // 2: momentary
			}
			else if ("unassign" == what)
			{
				in >> a;
				assign(ws, 0xFFFFFFFFFFFFFFFF, 0x1F, NULL_OBJECT_ID, static_cast<std::uint16_t>(a));
			}
			else if ("aux" == what)
			{
				in >> a >> b;
				inputs[static_cast<std::uint16_t>(a)] = b != 0;
				sendInput(static_cast<std::uint16_t>(a));
				run(200);
			}
			else if ("get" == what)
			{
				in >> a;
				auto object = ws->get_object_by_id(static_cast<std::uint16_t>(a));
				std::cout << a << " = ";
				if (auto s = std::dynamic_pointer_cast<OutputString>(object))
					std::cout << s->get_value();
				else if (auto f = std::dynamic_pointer_cast<FillAttributes>(object))
					std::cout << int(f->get_type());
				std::cout << std::endl;
			}
		}
		CANHardwareInterface::stop();
	}
	std::_Exit(0);
}
