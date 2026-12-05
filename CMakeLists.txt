cmake_minimum_required(VERSION 3.21)

project(PicoBatteryBridge VERSION 0.1.0 LANGUAGES CXX)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "PicoBatteryBridge currently requires 64-bit Windows")
endif()

set(OPENVR_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/openvr")
set(OPENVR_INCLUDE_DIR "${OPENVR_ROOT}/headers")
set(OPENVR_LIBRARY "${OPENVR_ROOT}/lib/win64/openvr_api.lib")

if(NOT EXISTS "${OPENVR_INCLUDE_DIR}/openvr_driver.h")
    message(FATAL_ERROR "OpenVR SDK is missing. Run: git submodule update --init --recursive")
endif()

set(DRIVER_NAME picobatterybridge)
set(DRIVER_PACKAGE_DIR "${CMAKE_BINARY_DIR}/${DRIVER_NAME}")

add_library(pico_battery_source STATIC
    src/battery_log_reader.cpp
    src/battery_log_reader.h
)
target_compile_features(pico_battery_source PUBLIC cxx_std_17)
target_include_directories(pico_battery_source PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_library(driver_picobatterybridge SHARED
    src/device_provider.cpp
    src/device_provider.h
    src/driver_factory.cpp
)

target_compile_features(driver_picobatterybridge PRIVATE cxx_std_17)
target_compile_definitions(driver_picobatterybridge PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(driver_picobatterybridge PRIVATE "${OPENVR_INCLUDE_DIR}")
target_link_libraries(driver_picobatterybridge PRIVATE pico_battery_source "${OPENVR_LIBRARY}")

set_target_properties(driver_picobatterybridge PROPERTIES
    OUTPUT_NAME "driver_${DRIVER_NAME}"
    RUNTIME_OUTPUT_DIRECTORY "${DRIVER_PACKAGE_DIR}/bin/win64"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${DRIVER_PACKAGE_DIR}/bin/win64"
)

add_custom_command(TARGET driver_picobatterybridge POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/driver/driver.vrdrivermanifest"
            "${DRIVER_PACKAGE_DIR}/driver.vrdrivermanifest"
    VERBATIM
)

add_executable(openvr_battery_probe tools/openvr_battery_probe.cpp)
target_compile_features(openvr_battery_probe PRIVATE cxx_std_17)
target_compile_definitions(openvr_battery_probe PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(openvr_battery_probe PRIVATE "${OPENVR_INCLUDE_DIR}")
target_link_libraries(openvr_battery_probe PRIVATE "${OPENVR_LIBRARY}")
set_target_properties(openvr_battery_probe PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/tools"
)
add_custom_command(TARGET openvr_battery_probe POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${OPENVR_ROOT}/bin/win64/openvr_api.dll"
            "$<TARGET_FILE_DIR:openvr_battery_probe>/openvr_api.dll"
    VERBATIM
)

add_executable(pico_log_probe tools/pico_log_probe.cpp)
target_link_libraries(pico_log_probe PRIVATE pico_battery_source)
set_target_properties(pico_log_probe PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/tools"
)

enable_testing()
add_executable(battery_log_reader_test tests/battery_log_reader_test.cpp)
target_link_libraries(battery_log_reader_test PRIVATE pico_battery_source)
add_test(NAME battery_log_reader_test COMMAND battery_log_reader_test)

# Loads the built driver the way vrserver does and checks the properties it
# writes, so the whole bridge is tested without a running SteamVR.
add_executable(driver_host_test tools/driver_host_test.cpp)
target_compile_features(driver_host_test PRIVATE cxx_std_17)
target_compile_definitions(driver_host_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(driver_host_test PRIVATE "${OPENVR_INCLUDE_DIR}")
add_test(NAME driver_host_test COMMAND driver_host_test
    "$<TARGET_FILE:driver_picobatterybridge>")
