#include "device_provider.h"

#include <array>
#include <cmath>
#include <sstream>

namespace {

struct TestBattery {
    const char* serial;
    float percentage;
};

constexpr std::array<TestBattery, 3> kTestBatteries{{
    {"PICO_HMD", 0.72F},
    {"PICO_CONTROLLER_LEFT", 1.00F},
    {"PICO_CONTROLLER_RIGHT", 0.60F},
}};

const TestBattery* FindTestBattery(const std::string& serial) {
    for (const auto& battery : kTestBatteries) {
        if (serial == battery.serial) {
            return &battery;
        }
    }
    return nullptr;
}

bool NearlyEqual(float left, float right) {
    return std::fabs(left - right) < 0.0001F;
}

}  // namespace

vr::EVRInitError DeviceProvider::Init(vr::IVRDriverContext* driver_context) {
    VR_INIT_SERVER_DRIVER_CONTEXT(driver_context);
    next_scan_ = std::chrono::steady_clock::now();
    Log("initialized fixed-value battery property test");
    return vr::VRInitError_None;
}

void DeviceProvider::Cleanup() {
    RestoreProperties();
    devices_.clear();
    Log("cleaned up");
    VR_CLEANUP_SERVER_DRIVER_CONTEXT();
}

const char* const* DeviceProvider::GetInterfaceVersions() {
    return vr::k_InterfaceVersions;
}

void DeviceProvider::RunFrame() {
    const auto now = std::chrono::steady_clock::now();
    if (now >= next_scan_) {
        ScanAndApply();
        next_scan_ = now + std::chrono::seconds(1);
    }
}

bool DeviceProvider::ShouldBlockStandbyMode() {
    return false;
}

void DeviceProvider::EnterStandby() {}

void DeviceProvider::LeaveStandby() {}

void DeviceProvider::ScanAndApply() {
    for (vr::TrackedDeviceIndex_t index = 0;
         index < vr::k_unMaxTrackedDeviceCount;
         ++index) {
        const auto container =
            vr::VRProperties()->TrackedDeviceToPropertyContainer(index);
        if (container == vr::k_ulInvalidPropertyContainer) {
            continue;
        }

        vr::ETrackedPropertyError error = vr::TrackedProp_Success;
        const std::string serial = vr::VRProperties()->GetStringProperty(
            container, vr::Prop_SerialNumber_String, &error);
        if (error != vr::TrackedProp_Success) {
            continue;
        }

        const TestBattery* battery = FindTestBattery(serial);
        if (battery == nullptr) {
            continue;
        }

        ApplyBattery(serial, container, battery->percentage);
    }
}

void DeviceProvider::ApplyBattery(const std::string& serial,
                                  vr::PropertyContainerHandle_t container,
                                  float percentage) {
    auto [iterator, inserted] = devices_.try_emplace(serial);
    DeviceState& state = iterator->second;

    if (inserted || state.container != container) {
        state = DeviceState{};
        state.container = container;

        vr::ETrackedPropertyError error = vr::TrackedProp_Success;
        state.provides_battery.bool_value = vr::VRProperties()->GetBoolProperty(
            container, vr::Prop_DeviceProvidesBatteryStatus_Bool, &error);
        state.provides_battery.was_set = (error == vr::TrackedProp_Success);

        error = vr::TrackedProp_Success;
        state.battery_percentage.float_value =
            vr::VRProperties()->GetFloatProperty(
                container, vr::Prop_DeviceBatteryPercentage_Float, &error);
        state.battery_percentage.was_set = (error == vr::TrackedProp_Success);

        std::ostringstream stream;
        stream << "attached to " << serial
               << ", original battery support="
               << (state.provides_battery.was_set
                       ? (state.provides_battery.bool_value ? "true" : "false")
                       : "unset");
        Log(stream.str());
    }

    if (NearlyEqual(state.last_written_percentage, percentage)) {
        return;
    }

    const auto provides_error = vr::VRProperties()->SetBoolProperty(
        container, vr::Prop_DeviceProvidesBatteryStatus_Bool, true);
    const auto percentage_error = vr::VRProperties()->SetFloatProperty(
        container, vr::Prop_DeviceBatteryPercentage_Float, percentage);

    if (provides_error == vr::TrackedProp_Success &&
        percentage_error == vr::TrackedProp_Success) {
        state.last_written_percentage = percentage;
        std::ostringstream stream;
        stream << "set " << serial << " battery to "
               << static_cast<int>(percentage * 100.0F + 0.5F) << "%";
        Log(stream.str());
    } else {
        std::ostringstream stream;
        stream << "failed to set " << serial << " battery; errors="
               << static_cast<int>(provides_error) << ","
               << static_cast<int>(percentage_error);
        Log(stream.str());
    }
}

void DeviceProvider::RestoreProperties() {
    for (const auto& [serial, state] : devices_) {
        if (state.container == vr::k_ulInvalidPropertyContainer) {
            continue;
        }

        vr::ETrackedPropertyError error = vr::TrackedProp_Success;
        const float current_percentage = vr::VRProperties()->GetFloatProperty(
            state.container, vr::Prop_DeviceBatteryPercentage_Float, &error);
        if (error == vr::TrackedProp_Success &&
            NearlyEqual(current_percentage, state.last_written_percentage)) {
            if (state.battery_percentage.was_set) {
                vr::VRProperties()->SetFloatProperty(
                    state.container,
                    vr::Prop_DeviceBatteryPercentage_Float,
                    state.battery_percentage.float_value);
            } else {
                vr::VRProperties()->EraseProperty(
                    state.container, vr::Prop_DeviceBatteryPercentage_Float);
            }
        }

        error = vr::TrackedProp_Success;
        const bool current_provides = vr::VRProperties()->GetBoolProperty(
            state.container, vr::Prop_DeviceProvidesBatteryStatus_Bool, &error);
        if (error == vr::TrackedProp_Success && current_provides) {
            if (state.provides_battery.was_set) {
                vr::VRProperties()->SetBoolProperty(
                    state.container,
                    vr::Prop_DeviceProvidesBatteryStatus_Bool,
                    state.provides_battery.bool_value);
            } else {
                vr::VRProperties()->EraseProperty(
                    state.container,
                    vr::Prop_DeviceProvidesBatteryStatus_Bool);
            }
        }

        Log("restored original properties for " + serial);
    }
}

void DeviceProvider::Log(const std::string& message) const {
    if (vr::VRDriverLog() != nullptr) {
        const std::string line = "[PicoBatteryBridge] " + message;
        vr::VRDriverLog()->Log(line.c_str());
    }
}
