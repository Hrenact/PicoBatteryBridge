#include "device_provider.h"

#include <cstring>

#if defined(_WIN32)
#define DRIVER_EXPORT extern "C" __declspec(dllexport)
#else
#define DRIVER_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {
DeviceProvider g_device_provider;
}

DRIVER_EXPORT void* HmdDriverFactory(const char* interface_name,
                                     int* return_code) {
    if (std::strcmp(interface_name,
                    vr::IServerTrackedDeviceProvider_Version) == 0) {
        return &g_device_provider;
    }

    if (return_code != nullptr) {
        *return_code = vr::VRInitError_Init_InterfaceNotFound;
    }
    return nullptr;
}
