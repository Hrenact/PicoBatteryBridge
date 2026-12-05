#pragma once

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>

#include <openvr_driver.h>

#include "battery_log_reader.h"

class DeviceProvider final : public vr::IServerTrackedDeviceProvider {
public:
    vr::EVRInitError Init(vr::IVRDriverContext* driver_context) override;
    void Cleanup() override;
    const char* const* GetInterfaceVersions() override;
    void RunFrame() override;
    bool ShouldBlockStandbyMode() override;
    void EnterStandby() override;
    void LeaveStandby() override;

private:
    struct OriginalProperty {
        bool was_set = false;
        bool bool_value = false;
        float float_value = 0.0F;
    };

    struct DeviceState {
        vr::PropertyContainerHandle_t container = vr::k_ulInvalidPropertyContainer;
        OriginalProperty provides_battery;
        OriginalProperty battery_percentage;
        OriginalProperty charging;
        bool native_battery_support = false;
        float last_written_percentage = -1.0F;
        bool last_written_charging = false;
        // Whether the bridge itself wrote Prop_DeviceIsCharging_Bool, whatever
        // the value: a written "not charging" has to be undone as well.
        bool charging_written = false;
        int last_seen_percentage = -1;
        bool charging_state = false;
    };

    void ScanAndApply(const PicoBatterySnapshot& snapshot);
    void ApplyBattery(const std::string& serial,
                      vr::PropertyContainerHandle_t container,
                      const PicoBatteryValue& battery);
    void RestoreDevice(const std::string& serial, DeviceState& state);
    void RestoreProperties();
    void LogSnapshot(const PicoBatterySnapshot& snapshot) const;
    void Log(const std::string& message) const;

    std::unique_ptr<BatteryLogReader> log_reader_;
    std::unordered_map<std::string, DeviceState> devices_;
    std::chrono::steady_clock::time_point next_poll_{};
    bool source_was_fresh_ = false;
    std::filesystem::path last_source_;
    std::string last_reader_error_;
};
