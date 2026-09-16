#pragma once

#include <chrono>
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
        bool native_battery_support = false;
        float last_written_percentage = -1.0F;
    };

    void ScanAndApply(const PicoBatterySnapshot& snapshot);
    void ApplyBattery(const std::string& serial,
                      vr::PropertyContainerHandle_t container,
                      float percentage);
    void RestoreDevice(const std::string& serial, DeviceState& state);
    void RestoreProperties();
    void LogSnapshot(const PicoBatterySnapshot& snapshot) const;
    void Log(const std::string& message) const;

    std::unique_ptr<BatteryLogReader> log_reader_;
    std::unordered_map<std::string, DeviceState> devices_;
    std::chrono::steady_clock::time_point next_poll_{};
    bool source_was_fresh_ = false;
    std::string last_reader_error_;
};
