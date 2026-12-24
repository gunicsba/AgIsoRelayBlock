# The virtual relay block: the firmware's own code on a PC with a simulated board, on the bus of can-tcp-hub.
#   cmake -S pc -B build/pc && cmake --build build/pc --config Release
cmake_minimum_required(VERSION 3.18)
project(AgIsoRelayBlockPC CXX C)
# One exe that starts on a clean Windows, without the Visual C++ runtime installed
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(REPO ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(MAIN ${REPO}/firmware/main)
find_package(Git REQUIRED)
find_package(Threads REQUIRED)

# The firmware's AgIsoStack++: the commit of the submodule, with the patches of firmware/patches
include(FetchContent)
set(CAN_DRIVER "VirtualCAN" CACHE STRING "" FORCE)
FetchContent_Declare(AgIsoStack
  GIT_REPOSITORY https://github.com/Open-Agriculture/AgIsoStack-plus-plus.git
  GIT_TAG 795aa4981992cec4ce8ea23ca36a79d50f4f9244
  UPDATE_DISCONNECTED TRUE
  PATCH_COMMAND ${GIT_EXECUTABLE} checkout -- .
  COMMAND ${GIT_EXECUTABLE} apply --ignore-whitespace ${REPO}/firmware/patches/0001-nm-keep-claim-state-when-binding-partner.patch)
FetchContent_MakeAvailable(AgIsoStack)

# That version doesn't have the CANlink driver yet: take only its two files from a later one
set(canlink_url https://raw.githubusercontent.com/Open-Agriculture/AgIsoStack-plus-plus/7518c62923f8c50c0eab045ce35b8e454d04ac15/hardware_integration)
set(canlink ${CMAKE_CURRENT_BINARY_DIR}/canlink)
file(DOWNLOAD ${canlink_url}/include/isobus/hardware_integration/proemion_canlink_interface.hpp
     ${canlink}/proemion_canlink_interface.hpp.in
     EXPECTED_HASH SHA256=6680cbbbad4426f29835227ce1fcf8c657dc9bc339ced8421c7ae9ffe828b830)
file(DOWNLOAD ${canlink_url}/src/proemion_canlink_interface.cpp ${canlink}/proemion_canlink_interface.cpp
     EXPECTED_HASH SHA256=6aeb469d5cf24231eb73465a8aa98845c2a3b618262e214ce362c2cff81f6348)
# get_last_error() isn't in the older base class
file(READ ${canlink}/proemion_canlink_interface.hpp.in header)
string(REPLACE "get_last_error() const override;" "get_last_error() const;" header "${header}")
file(CONFIGURE OUTPUT ${canlink}/isobus/hardware_integration/proemion_canlink_interface.hpp CONTENT "${header}" @ONLY)

set(IOP ${MAIN}/isobus/object_pool.iop)
set(POOL ${CMAKE_CURRENT_BINARY_DIR}/pool.cpp)
add_custom_command(OUTPUT ${POOL}
  COMMAND ${CMAKE_COMMAND} -DIN=${IOP} -DOUT=${POOL} -DNAME=RELAYBLOCK_POOL -P ${CMAKE_CURRENT_SOURCE_DIR}/pool.cmake
  DEPENDS ${IOP} pool.cmake)
# The title on the VT shows it, like ESP-IDF's version on the board
execute_process(COMMAND ${GIT_EXECUTABLE} describe --always --dirty WORKING_DIRECTORY ${REPO}
  OUTPUT_VARIABLE version OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT version)
  set(version unknown)
endif()

add_executable(AgIsoRelayBlock main.cpp sim_board.cpp pool_symbols.cpp ${POOL}
  ${MAIN}/automation/interlock.cpp ${MAIN}/io/input_driver.cpp ${MAIN}/io/relay_driver.cpp
  ${MAIN}/isobus/diagnostics.cpp ${MAIN}/isobus/vt_app.cpp)
target_compile_definitions(AgIsoRelayBlock PRIVATE RELAYBLOCK_VERSION="${version}")
# Test program: a Virtual Terminal without a screen, and an AUX-N joystick
add_executable(HeadlessVT EXCLUDE_FROM_ALL headless_vt.cpp)
foreach(target AgIsoRelayBlock HeadlessVT)
  target_sources(${target} PRIVATE ${canlink}/proemion_canlink_interface.cpp)
  target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/esp ${MAIN} ${canlink})
  target_link_libraries(${target} PRIVATE isobus::Isobus isobus::HardwareIntegration isobus::Utility Threads::Threads)
  if(WIN32)
    target_link_libraries(${target} PRIVATE ws2_32)
  endif()
  if(MSVC)
    target_compile_options(${target} PRIVATE /utf-8)
    target_compile_definitions(${target} PRIVATE NOMINMAX)
  endif()
endforeach()
