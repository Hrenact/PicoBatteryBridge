#include <iomanip>
#include <iostream>
#include <string>

#include <openvr.h>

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

    for (vr::TrackedDeviceIndex_t index = 0;
         index < vr::k_unMaxTrackedDeviceCount;
         ++index) {
        if (!system->IsTrackedDeviceConnected(index)) {
            continue;
        }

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

        std::cout << serial
                  << " index=" << index
                  << " provides=" << std::boolalpha << provides
                  << " provides_error=" << static_cast<int>(provides_error)
                  << " battery=" << std::fixed << std::setprecision(0)
                  << battery * 100.0F << "%"
                  << " battery_error=" << static_cast<int>(battery_error)
                  << '\n';
    }

    vr::VR_Shutdown();
    return 0;
}
