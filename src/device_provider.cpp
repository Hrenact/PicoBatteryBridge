#include "device_provider.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace {

constexpr auto kMaximumEventAge = std::chrono::seconds(90);

const PicoBatteryValue* FindBattery(const PicoBatterySnapshot& snapshot,
                                   const std::string& serial) {
    if (serial == "PICO_HMD" && snapshot.headset) {
        return &*snapshot.headset;
    }
    if (serial == "PICO_CONTROLLER_LEFT" && snapshot.left_controller) {
        return &*snapshot.left_controller;
    }
    if (serial == "PICO_CONTROLLER_RIGHT" && snapshot.right_controller) {
        return &*snapshot.right_controller;
    }
    return nullptr;
}

bool IsPicoSerial(const std::string& serial) {
    return serial == "PICO_HMD" ||
           serial == "PICO_CONTROLLER_LEFT" ||
           serial == "PICO_CONTROLLER_RIGHT";
}

bool NearlyEqual(float left, float right) {
    return std::fabs(left - right) < 0.0001F;
}

}  // namespace

vr::EVRInitError DeviceProvider::Init(vr::IVRDriverContext* driver_context) {
    VR_INIT_SERVER_DRIVER_CONTEXT(driver_context);
    const auto base_directory = BatteryLogReader::DefaultBaseDirectory();
    log_reader_ = std::make_unique<BatteryLogReader>(base_directory);
    next_poll_ = std::chrono::steady_clock::now();
    Log("initialized real-time battery bridge; searching PICO Connect logs under " +
        base_directory.u8string());
    for (const auto& directory :
         BatteryLogReader::DiscoverLogDirectories(base_directory)) {
        Log("watching " + directory.u8string());
    }
    return vr::VRInitError_None;
}

void DeviceProvider::Cleanup() {
    RestoreProperties();
    devices_.clear();
    log_reader_.reset();
    Log("cleaned up");
    VR_CLEANUP_SERVER_DRIVER_CONTEXT();
}

const char* const* DeviceProvider::GetInterfaceVersions() {
    return vr::k_InterfaceVersions;
}

void DeviceProvider::RunFrame() {
    const auto now = std::chrono::steady_clock::now();
    if (now < next_poll_) {
        return;
    }
    next_poll_ = now + std::chrono::seconds(1);

    const bool updated = log_reader_->Poll();
    if (!log_reader_->last_error().empty() &&
        log_reader_->last_error() != last_reader_error_) {
        last_reader_error_ = log_reader_->last_error();
        Log("battery source unavailable: " + last_reader_error_);
    } else if (log_reader_->last_error().empty()) {
        last_reader_error_.clear();
    }
    if (log_reader_->latest() &&
        log_reader_->latest()->source != last_source_) {
        // Visible in vrserver.txt, so a future PICO Connect update that moves
        // the event again can be diagnosed from the log alone.
        last_source_ = log_reader_->latest()->source;
        Log("battery source: " + last_source_.u8string());
    }

    const bool fresh = log_reader_->IsFresh(kMaximumEventAge);
    if (updated && log_reader_->latest()) {
        LogSnapshot(*log_reader_->latest());
    }
    if (fresh && log_reader_->latest()) {
        ScanAndApply(*log_reader_->latest());
    } else if (source_was_fresh_) {
        Log("battery event is stale; restoring original SteamVR properties");
        RestoreProperties();
    }
    source_was_fresh_ = fresh;
}

bool DeviceProvider::ShouldBlockStandbyMode() {
    return false;
}

void DeviceProvider::EnterStandby() {}

void DeviceProvider::LeaveStandby() {}

void DeviceProvider::ScanAndApply(const PicoBatterySnapshot& snapshot) {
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
        if (error != vr::TrackedProp_Success || !IsPicoSerial(serial)) {
            continue;
        }

        const PicoBatteryValue* battery = FindBattery(snapshot, serial);
        if (battery != nullptr && battery->active) {
            ApplyBattery(serial, container, *battery);
        } else {
            const auto state = devices_.find(serial);
            if (state != devices_.end()) {
                RestoreDevice(serial, state->second);
            }
        }
    }
}

void DeviceProvider::ApplyBattery(const std::string& serial,
                                  vr::PropertyContainerHandle_t container,
                                  const PicoBatteryValue& battery) {
    auto [iterator, inserted] = devices_.try_emplace(serial);
    DeviceState& state = iterator->second;

    if (inserted || state.container != container) {
        state = DeviceState{};
        state.container = container;

        vr::ETrackedPropertyError provides_error = vr::TrackedProp_Success;
        state.provides_battery.bool_value = vr::VRProperties()->GetBoolProperty(
            container,
            vr::Prop_DeviceProvidesBatteryStatus_Bool,
            &provides_error);
        state.provides_battery.was_set =
            (provides_error == vr::TrackedProp_Success);

        vr::ETrackedPropertyError percentage_error = vr::TrackedProp_Success;
        state.battery_percentage.float_value =
            vr::VRProperties()->GetFloatProperty(
                container,
                vr::Prop_DeviceBatteryPercentage_Float,
                &percentage_error);
        state.battery_percentage.was_set =
            (percentage_error == vr::TrackedProp_Success);

        vr::ETrackedPropertyError charging_error = vr::TrackedProp_Success;
        state.charging.bool_value = vr::VRProperties()->GetBoolProperty(
            container, vr::Prop_DeviceIsCharging_Bool, &charging_error);
        state.charging.was_set = (charging_error == vr::TrackedProp_Success);

        state.native_battery_support =
            state.provides_battery.was_set &&
            state.provides_battery.bool_value &&
            state.battery_percentage.was_set &&
            state.battery_percentage.float_value >= 0.0F &&
            state.battery_percentage.float_value <= 1.0F;

        if (state.native_battery_support) {
            Log("native battery support detected for " + serial +
                "; leaving its properties untouched");
        } else {
            Log("attached to " + serial);
        }
    }

    // PICO Connect does not transmit charging state, so infer it: a rising
    // percentage means charging, a falling one means discharging, and a
    // steady value keeps the previous state.
    const float percentage =
        std::clamp(static_cast<float>(battery.percentage) / 100.0F, 0.0F, 1.0F);
    if (state.last_seen_percentage >= 0) {
        if (battery.percentage > state.last_seen_percentage) {
            state.charging_state = true;
        } else if (battery.percentage < state.last_seen_percentage) {
            state.charging_state = false;
        }
    }
    state.last_seen_percentage = battery.percentage;

    if (state.native_battery_support) {
        return;
    }

    const bool battery_changed =
        !NearlyEqual(state.last_written_percentage, percentage);
    const bool charging_changed = state.last_written_charging != state.charging_state;
    if (!battery_changed && !charging_changed) {
        return;
    }

    vr::ETrackedPropertyError provides_error = vr::TrackedProp_Success;
    vr::ETrackedPropertyError percentage_error = vr::TrackedProp_Success;
    vr::ETrackedPropertyError charging_error = vr::TrackedProp_Success;
    if (battery_changed) {
        provides_error = vr::VRProperties()->SetBoolProperty(
            container, vr::Prop_DeviceProvidesBatteryStatus_Bool, true);
        percentage_error = vr::VRProperties()->SetFloatProperty(
            container, vr::Prop_DeviceBatteryPercentage_Float, percentage);
    }
    if (charging_changed) {
        charging_error = vr::VRProperties()->SetBoolProperty(
            container, vr::Prop_DeviceIsCharging_Bool, state.charging_state);
    }

    if (provides_error == vr::TrackedProp_Success &&
        percentage_error == vr::TrackedProp_Success &&
        charging_error == vr::TrackedProp_Success) {
        state.last_written_percentage = percentage;
        state.last_written_charging = state.charging_state;
        state.charging_written = state.charging_written || charging_changed;
        std::ostringstream stream;
        stream << "set " << serial << " battery to "
               << static_cast<int>(percentage * 100.0F + 0.5F) << "%"
               << " charging=" << (state.charging_state ? "true" : "false")
               << " (inferred)";
        Log(stream.str());
    } else {
        std::ostringstream stream;
        stream << "failed to set " << serial << " battery; errors="
               << static_cast<int>(provides_error) << ","
               << static_cast<int>(percentage_error) << ","
               << static_cast<int>(charging_error);
        Log(stream.str());
    }
}

void DeviceProvider::RestoreDevice(const std::string& serial,
                                   DeviceState& state) {
    if (state.native_battery_support ||
        state.container == vr::k_ulInvalidPropertyContainer ||
        state.last_written_percentage < 0.0F) {
        return;
    }

    vr::ETrackedPropertyError error = vr::TrackedProp_Success;
    const float current_percentage = vr::VRProperties()->GetFloatProperty(
        state.container, vr::Prop_DeviceBatteryPercentage_Float, &error);
    const bool still_owns_properties =
        error == vr::TrackedProp_Success &&
        NearlyEqual(current_percentage, state.last_written_percentage);
    if (!still_owns_properties) {
        state.last_written_percentage = -1.0F;
        Log("property ownership changed for " + serial +
            "; leaving current values untouched");
        return;
    }

    if (state.battery_percentage.was_set) {
        vr::VRProperties()->SetFloatProperty(
            state.container,
            vr::Prop_DeviceBatteryPercentage_Float,
            state.battery_percentage.float_value);
    } else {
        vr::VRProperties()->EraseProperty(
            state.container, vr::Prop_DeviceBatteryPercentage_Float);
    }

    if (state.provides_battery.was_set) {
        vr::VRProperties()->SetBoolProperty(
            state.container,
            vr::Prop_DeviceProvidesBatteryStatus_Bool,
            state.provides_battery.bool_value);
    } else {
        vr::VRProperties()->EraseProperty(
            state.container, vr::Prop_DeviceProvidesBatteryStatus_Bool);
    }

    if (state.charging.was_set) {
        vr::VRProperties()->SetBoolProperty(
            state.container,
            vr::Prop_DeviceIsCharging_Bool,
            state.charging.bool_value);
    } else if (state.charging_written) {
        vr::VRProperties()->EraseProperty(
            state.container, vr::Prop_DeviceIsCharging_Bool);
    }

    state.last_written_percentage = -1.0F;
    state.last_written_charging = false;
    state.charging_written = false;
    state.last_seen_percentage = -1;
    Log("restored original properties for " + serial);
}

void DeviceProvider::RestoreProperties() {
    for (auto& [serial, state] : devices_) {
        RestoreDevice(serial, state);
    }
}

void DeviceProvider::LogSnapshot(const PicoBatterySnapshot& snapshot) const {
    std::ostringstream stream;
    stream << "received battery event";
    const auto append = [&stream](const char* name,
                                  const std::optional<PicoBatteryValue>& value) {
        if (value) {
            stream << " " << name << "=" << value->percentage << "%"
                   << (value->active ? "" : "(inactive)");
        }
    };
    append("HMD", snapshot.headset);
    append("L", snapshot.left_controller);
    append("R", snapshot.right_controller);
    Log(stream.str());
}

void DeviceProvider::Log(const std::string& message) const {
    if (vr::VRDriverLog() != nullptr) {
        const std::string line = "[PicoBatteryBridge] " + message;
        vr::VRDriverLog()->Log(line.c_str());
    }
}
