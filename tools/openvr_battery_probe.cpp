#include <iomanip>
#include <iostream>
#include <string>

#include <openvr.h>

namespace {

const char* TrackingResultName(vr::ETrackingResult result) {
    switch (result) {
        case vr::TrackingResult_Uninitialized:
            return "uninitialized";
        case vr::TrackingResult_Calibrating_InProgress:
            return "calibrating";
        case vr::TrackingResult_Calibrating_OutOfRange:
            return "calibrating-out-of-range";
        case vr::TrackingResult_Running_OK:
            return "running-ok";
        case vr::TrackingResult_Running_OutOfRange:
            return "running-out-of-range";
        case vr::TrackingResult_Fallback_RotationOnly:
            return "rotation-only";
        default:
            return "unknown";
    }
}

}  // namespace

int main() {
    vr::EVRInitError init_error = vr::VRInitError_None;
    vr::IVRSystem* system =
        vr::VR_Init(&init_error, vr::VRApplication_Background);
    if (init_error != vr::VRInitError_None || system == nullptr) {
        std::cerr << "OpenVR initialization failed: "
                  << vr::VR_GetVRInitErrorAsEnglishDescription(init_error)
                  << '\n';
        return 1;
    }

    vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount]{};
    system->GetDeviceToAbsoluteTrackingPose(
        vr::TrackingUniverseStanding, 0.0F, poses, vr::k_unMaxTrackedDeviceCount);

    for (vr::TrackedDeviceIndex_t index = 0;
         index < vr::k_unMaxTrackedDeviceCount;
         ++index) {
        const bool system_connected = system->IsTrackedDeviceConnected(index);

        vr::ETrackedPropertyError serial_error = vr::TrackedProp_Success;
        char serial_buffer[256]{};
        system->GetStringTrackedDeviceProperty(
            index,
            vr::Prop_SerialNumber_String,
            serial_buffer,
            sizeof(serial_buffer),
            &serial_error);
        if (serial_error != vr::TrackedProp_Success) {
            continue;
        }

        const std::string serial(serial_buffer);
        if (serial != "PICO_HMD" &&
            serial != "PICO_CONTROLLER_LEFT" &&
            serial != "PICO_CONTROLLER_RIGHT") {
            continue;
        }

        vr::ETrackedPropertyError provides_error = vr::TrackedProp_Success;
        const bool provides = system->GetBoolTrackedDeviceProperty(
            index,
            vr::Prop_DeviceProvidesBatteryStatus_Bool,
            &provides_error);

        vr::ETrackedPropertyError battery_error = vr::TrackedProp_Success;
        const float battery = system->GetFloatTrackedDeviceProperty(
            index,
            vr::Prop_DeviceBatteryPercentage_Float,
            &battery_error);

        vr::ETrackedPropertyError charging_error = vr::TrackedProp_Success;
        const bool charging = system->GetBoolTrackedDeviceProperty(
            index,
            vr::Prop_DeviceIsCharging_Bool,
            &charging_error);

        std::cout << serial
                  << " index=" << index
                  << " provides=" << std::boolalpha << provides
                  << " provides_error=" << static_cast<int>(provides_error)
                  << " battery=" << std::fixed << std::setprecision(0)
                  << battery * 100.0F << "%"
                  << " battery_error=" << static_cast<int>(battery_error)
                  << " charging=" << charging
                  << " charging_error=" << static_cast<int>(charging_error)
                  << " system_connected=" << system_connected
                  << " pose_valid=" << poses[index].bPoseIsValid
                  << " pose_connected=" << poses[index].bDeviceIsConnected
                  << " tracking="
                  << TrackingResultName(poses[index].eTrackingResult)
                  << '\n';
    }

    vr::VR_Shutdown();
    return 0;
}
