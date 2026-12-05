// End-to-end test of the built driver DLL without SteamVR: loads the DLL the
// way vrserver does, hosts it against mock OpenVR server interfaces, feeds it
// battery events through log files in a temporary PICO Connect data folder,
// and checks the device properties it writes.
//
// Usage: driver_host_test.exe [path to driver_picobatterybridge.dll]
#include <windows.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include <openvr_driver.h>

namespace {

int failures = 0;

void Expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

bool Contains(const std::vector<std::string>& lines, const std::string& part) {
    for (const auto& line : lines) {
        if (line.find(part) != std::string::npos) {
            return true;
        }
    }
    return false;
}

// The DLL has its own copy of the version table, so compare the strings.
bool SameInterfaceVersions(const char* const* left, const char* const* right) {
    for (; *left != nullptr || *right != nullptr; ++left, ++right) {
        if (*left == nullptr || *right == nullptr ||
            std::strcmp(*left, *right) != 0) {
            return false;
        }
    }
    return true;
}

std::string Pad(int value, int width) {
    const std::string text = std::to_string(value);
    return std::string(width - text.size(), '0') + text;
}

// "Dec-04-2026 01:15:20.497": the Electron log of PICO Connect 20.x.
std::string Timestamp(const std::tm& local_time) {
    static constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr",
                                              "May", "Jun", "Jul", "Aug",
                                              "Sep", "Oct", "Nov", "Dec"};
    return std::string("[") + kMonths[local_time.tm_mon] + "-" +
           Pad(local_time.tm_mday, 2) + "-" +
           std::to_string(local_time.tm_year + 1900) + " " +
           Pad(local_time.tm_hour, 2) + ":" + Pad(local_time.tm_min, 2) + ":" +
           Pad(local_time.tm_sec, 2) + ".000] ";
}

std::string Controller(bool active, int percentage) {
    return std::string("{\"device_type\":\"kDeviceTypeHandController\",\"active\":") +
           (active ? "true" : "false") + ",\"battery_percent\":" +
           std::to_string(percentage);
}

// One battery event as PICO Connect writes it; a controller with 0 % is off.
std::string EventLine(std::time_t seconds, int headset, int left, int right) {
    std::tm local_time{};
    localtime_s(&local_time, &seconds);
    return Timestamp(local_time) +
           "[info]  receive json event, type: DeviceBatteryVolumesEvent, "
           "content: {\"device_battery_volume\":[{\"device_type\":"
           "\"kDeviceTypeHead\",\"active\":true,\"battery_percent\":" +
           std::to_string(headset) + "}," +
           Controller(left > 0, left) + ",\"hand_side\":\"kSideLeft\"}," +
           Controller(right > 0, right) + ",\"hand_side\":\"kSideRight\"}]}\n";
}

// A property store that behaves like the one in vrserver.
class MockProperties final : public vr::IVRProperties {
public:
    struct Value {
        vr::PropertyTypeTag_t tag = 0;
        std::vector<unsigned char> bytes;
        vr::ETrackedPropertyError error = vr::TrackedProp_Success;
    };

    std::map<std::uint32_t, vr::PropertyContainerHandle_t> containers;
    std::map<vr::PropertyContainerHandle_t,
             std::map<vr::ETrackedDeviceProperty, Value>>
        store;
    int writes = 0;

    void SetSerial(vr::PropertyContainerHandle_t container, const char* serial) {
        SetString(container, vr::Prop_SerialNumber_String, serial);
    }

    void SetString(vr::PropertyContainerHandle_t container,
                   vr::ETrackedDeviceProperty property,
                   const char* text) {
        Value value;
        value.tag = vr::k_unStringPropertyTag;
        value.bytes.assign(text, text + std::strlen(text) + 1);
        store[container][property] = std::move(value);
    }

    void SetScalar(vr::PropertyContainerHandle_t container,
                   vr::ETrackedDeviceProperty property,
                   vr::PropertyTypeTag_t tag,
                   const void* data,
                   std::size_t size) {
        Value value;
        value.tag = tag;
        const auto* bytes = static_cast<const unsigned char*>(data);
        value.bytes.assign(bytes, bytes + size);
        store[container][property] = std::move(value);
    }

    bool Has(vr::PropertyContainerHandle_t container,
             vr::ETrackedDeviceProperty property) const {
        const auto device = store.find(container);
        return device != store.end() && device->second.count(property) != 0;
    }

    vr::ETrackedPropertyError Error(vr::PropertyContainerHandle_t container,
                                    vr::ETrackedDeviceProperty property) const {
        const auto device = store.find(container);
        if (device == store.end()) {
            return vr::TrackedProp_UnknownProperty;
        }
        const auto value = device->second.find(property);
        return value == device->second.end() ? vr::TrackedProp_UnknownProperty
                                             : value->second.error;
    }

    template <typename T>
    T ValueOf(vr::PropertyContainerHandle_t container,
              vr::ETrackedDeviceProperty property) const {
        const auto device = store.find(container);
        if (device == store.end()) {
            return T{};
        }
        const auto value = device->second.find(property);
        if (value == device->second.end() || value->second.bytes.size() != sizeof(T)) {
            return T{};
        }
        T result{};
        std::memcpy(&result, value->second.bytes.data(), sizeof(T));
        return result;
    }

    vr::ETrackedPropertyError ReadPropertyBatch(
        vr::PropertyContainerHandle_t container,
        vr::PropertyRead_t* batch,
        std::uint32_t count) override {
        for (std::uint32_t index = 0; index < count; ++index) {
            vr::PropertyRead_t& read = batch[index];
            read.eError = vr::TrackedProp_UnknownProperty;
            read.unRequiredBufferSize = 0;
            const auto device = store.find(container);
            if (device == store.end()) {
                continue;
            }
            const auto value = device->second.find(read.prop);
            if (value == device->second.end()) {
                continue;
            }
            read.eError = value->second.error;
            read.unRequiredBufferSize =
                static_cast<std::uint32_t>(value->second.bytes.size());
            if (value->second.error != vr::TrackedProp_Success) {
                continue;
            }
            if (read.unBufferSize < value->second.bytes.size()) {
                read.eError = vr::TrackedProp_BufferTooSmall;
                continue;
            }
            std::memcpy(read.pvBuffer, value->second.bytes.data(),
                        value->second.bytes.size());
            read.unTag = value->second.tag;
        }
        return vr::TrackedProp_Success;
    }

    vr::ETrackedPropertyError WritePropertyBatch(
        vr::PropertyContainerHandle_t container,
        vr::PropertyWrite_t* batch,
        std::uint32_t count) override {
        auto& device = store[container];
        for (std::uint32_t index = 0; index < count; ++index) {
            vr::PropertyWrite_t& write = batch[index];
            ++writes;
            write.eError = vr::TrackedProp_Success;
            switch (write.writeType) {
                case vr::PropertyWrite_Set: {
                    Value value;
                    value.tag = write.unTag;
                    const auto* bytes = static_cast<const unsigned char*>(write.pvBuffer);
                    value.bytes.assign(bytes, bytes + write.unBufferSize);
                    device[write.prop] = std::move(value);
                    break;
                }
                case vr::PropertyWrite_Erase:
                    device.erase(write.prop);
                    break;
                case vr::PropertyWrite_SetError: {
                    Value value;
                    value.error = write.eSetError;
                    device[write.prop] = std::move(value);
                    break;
                }
            }
        }
        return vr::TrackedProp_Success;
    }

    const char* GetPropErrorNameFromEnum(vr::ETrackedPropertyError) override {
        return "mock";
    }

    vr::PropertyContainerHandle_t TrackedDeviceToPropertyContainer(
        vr::TrackedDeviceIndex_t device) override {
        const auto container = containers.find(device);
        return container == containers.end()
                   ? vr::k_ulInvalidPropertyContainer
                   : container->second;
    }
};

class MockDriverLog final : public vr::IVRDriverLog {
public:
    std::vector<std::string> lines;

    void Log(const char* message) override {
        lines.emplace_back(message);
        std::cout << "    [driver] " << message << '\n';
    }
};

// Interfaces the driver must be handed but never calls for this bridge.
class MockServerDriverHost final : public vr::IVRServerDriverHost {
public:
    bool TrackedDeviceAdded(const char*, vr::ETrackedDeviceClass,
                            vr::ITrackedDeviceServerDriver*) override {
        return false;
    }
    void TrackedDevicePoseUpdated(std::uint32_t, const vr::DriverPose_t&,
                                  std::uint32_t) override {}
    void VsyncEvent(double) override {}
    void VendorSpecificEvent(std::uint32_t, vr::EVREventType,
                             const vr::VREvent_Data_t&, double) override {}
    bool IsExiting() override { return false; }
    bool PollNextEvent(vr::VREvent_t*, std::uint32_t) override { return false; }
    void GetRawTrackedDevicePoses(float, vr::TrackedDevicePose_t*,
                                  std::uint32_t) override {}
    void RequestRestart(const char*, const char*, const char*,
                        const char*) override {}
    std::uint32_t GetFrameTimings(vr::Compositor_FrameTiming*,
                                  std::uint32_t) override {
        return 0;
    }
    void SetDisplayEyeToHead(std::uint32_t, const vr::HmdMatrix34_t&,
                             const vr::HmdMatrix34_t&) override {}
    void SetDisplayProjectionRaw(std::uint32_t, const vr::HmdRect2_t&,
                                 const vr::HmdRect2_t&) override {}
    void SetRecommendedRenderTargetSize(std::uint32_t, std::uint32_t,
                                        std::uint32_t) override {}
};

class MockSettings final : public vr::IVRSettings {
public:
    const char* GetSettingsErrorNameFromEnum(vr::EVRSettingsError) override {
        return "mock";
    }
    void SetBool(const char*, const char*, bool,
                 vr::EVRSettingsError* error) override {
        *error = vr::VRSettingsError_None;
    }
    void SetInt32(const char*, const char*, std::int32_t,
                  vr::EVRSettingsError* error) override {
        *error = vr::VRSettingsError_None;
    }
    void SetFloat(const char*, const char*, float,
                  vr::EVRSettingsError* error) override {
        *error = vr::VRSettingsError_None;
    }
    void SetString(const char*, const char*, const char*,
                   vr::EVRSettingsError* error) override {
        *error = vr::VRSettingsError_None;
    }
    bool GetBool(const char*, const char*, vr::EVRSettingsError* error) override {
        *error = vr::VRSettingsError_UnsetSettingHasNoDefault;
        return false;
    }
    std::int32_t GetInt32(const char*, const char*,
                          vr::EVRSettingsError* error) override {
        *error = vr::VRSettingsError_UnsetSettingHasNoDefault;
        return 0;
    }
    float GetFloat(const char*, const char*, vr::EVRSettingsError* error) override {
        *error = vr::VRSettingsError_UnsetSettingHasNoDefault;
        return 0.0F;
    }
    void GetString(const char*, const char*, char* value, std::uint32_t,
                   vr::EVRSettingsError* error) override {
        *error = vr::VRSettingsError_UnsetSettingHasNoDefault;
        value[0] = '\0';
    }
    void RemoveSection(const char*, vr::EVRSettingsError* error) override {
        *error = vr::VRSettingsError_None;
    }
    void RemoveKeyInSection(const char*, const char*,
                            vr::EVRSettingsError* error) override {
        *error = vr::VRSettingsError_None;
    }
};

class MockDriverManager final : public vr::IVRDriverManager {
public:
    std::uint32_t GetDriverCount() const override { return 0; }
    std::uint32_t GetDriverName(vr::DriverId_t, char* value,
                                std::uint32_t) override {
        if (value != nullptr) {
            value[0] = '\0';
        }
        return 0;
    }
    vr::DriverHandle_t GetDriverHandle(const char*) override { return 0; }
    bool IsEnabled(vr::DriverId_t) const override { return false; }
};

class MockResources final : public vr::IVRResources {
public:
    std::uint32_t LoadSharedResource(const char*, char*, std::uint32_t) override {
        return 0;
    }
    std::uint32_t GetResourceFullPath(const char*, const char*, char*,
                                      std::uint32_t) override {
        return 0;
    }
};

// What vrserver hands the driver in Init().
class MockDriverContext final : public vr::IVRDriverContext {
public:
    MockProperties properties;
    MockDriverLog log;
    MockServerDriverHost server_host;
    MockSettings settings;
    MockDriverManager driver_manager;
    MockResources resources;

    void* GetGenericInterface(const char* version,
                              vr::EVRInitError* error) override {
        void* implementation = nullptr;
        if (std::strcmp(version, vr::IVRServerDriverHost_Version) == 0) {
            implementation = &server_host;
        } else if (std::strcmp(version, vr::IVRSettings_Version) == 0) {
            implementation = &settings;
        } else if (std::strcmp(version, vr::IVRProperties_Version) == 0) {
            implementation = &properties;
        } else if (std::strcmp(version, vr::IVRDriverLog_Version) == 0) {
            implementation = &log;
        } else if (std::strcmp(version, vr::IVRDriverManager_Version) == 0) {
            implementation = &driver_manager;
        } else if (std::strcmp(version, vr::IVRResources_Version) == 0) {
            implementation = &resources;
        }
        if (error != nullptr) {
            *error = implementation != nullptr
                         ? vr::VRInitError_None
                         : vr::VRInitError_Init_InterfaceNotFound;
        }
        return implementation;
    }

    vr::DriverHandle_t GetDriverHandle() override { return 1; }
};

bool Nearly(float value, float expected) {
    return std::fabs(value - expected) < 0.0001F;
}

}  // namespace

int main(int argc, char** argv) {
    // Without a path, the installed driver is tested.
    std::filesystem::path driver_path =
        std::filesystem::path(std::getenv("LOCALAPPDATA")) / "PicoBatteryBridge" /
        "picobatterybridge" / "bin" / "win64" / "driver_picobatterybridge.dll";
    if (argc > 1) {
        driver_path = std::filesystem::path(argv[1]);
    }
    std::cout << "driver: " << driver_path.string() << '\n';

    // A temporary PICO Connect data folder with one log file.
    const std::filesystem::path base =
        std::filesystem::temp_directory_path() / "picobatterybridge_driver_host_test";
    std::filesystem::remove_all(base);
    const std::filesystem::path logs = base / "PICO Connect TMP" / "logs";
    std::filesystem::create_directories(logs);
    const std::filesystem::path log_file = logs / "pico_connect1.log";
    // Must be set before the DLL is loaded: its run-time snapshots the
    // environment when it attaches to the process.
    _wputenv_s(L"APPDATA", base.c_str());

    MockDriverContext context;
    // Devices as PICO's own driver registers them: no battery properties.
    constexpr vr::PropertyContainerHandle_t kHeadset = 100;
    constexpr vr::PropertyContainerHandle_t kLeft = 101;
    constexpr vr::PropertyContainerHandle_t kRight = 102;
    constexpr vr::PropertyContainerHandle_t kOther = 103;
    context.properties.containers[0] = kHeadset;
    context.properties.containers[9] = kLeft;
    context.properties.containers[10] = kRight;
    context.properties.containers[3] = kOther;
    context.properties.SetSerial(kHeadset, "PICO_HMD");
    context.properties.SetSerial(kLeft, "PICO_CONTROLLER_LEFT");
    context.properties.SetSerial(kRight, "PICO_CONTROLLER_RIGHT");
    context.properties.SetSerial(kOther, "LHR-OTHERDEVICE");
    // An unrelated headset that reports its own battery must be left alone.
    const bool native_provides = true;
    const float native_percentage = 0.55F;
    context.properties.SetScalar(kOther, vr::Prop_DeviceProvidesBatteryStatus_Bool,
                                 vr::k_unBoolPropertyTag, &native_provides,
                                 sizeof(native_provides));
    context.properties.SetScalar(kOther, vr::Prop_DeviceBatteryPercentage_Float,
                                 vr::k_unFloatPropertyTag, &native_percentage,
                                 sizeof(native_percentage));

    HMODULE module = LoadLibraryW(driver_path.c_str());
    if (module == nullptr) {
        std::cerr << "FAIL: cannot load the driver: " << GetLastError() << '\n';
        return 1;
    }
    using Factory = void* (*)(const char*, int*);
    const auto factory = reinterpret_cast<Factory>(
        GetProcAddress(module, "HmdDriverFactory"));
    Expect(factory != nullptr, "HmdDriverFactory is exported");
    if (factory == nullptr) {
        return 1;
    }
    int return_code = 0;
    auto* provider = static_cast<vr::IServerTrackedDeviceProvider*>(
        factory(vr::IServerTrackedDeviceProvider_Version, &return_code));
    Expect(provider != nullptr && return_code == vr::VRInitError_None,
           "the driver hands out IServerTrackedDeviceProvider_Version");

    std::cout << "Init\n";
    const vr::EVRInitError init_error = provider->Init(&context);
    Expect(init_error == vr::VRInitError_None,
           "Init succeeds with vrserver's interfaces");
    Expect(SameInterfaceVersions(provider->GetInterfaceVersions(),
                                 vr::k_InterfaceVersions),
           "GetInterfaceVersions reports the OpenVR interface versions");
    Expect(Contains(context.log.lines, "watching " + logs.string()),
           "Init logs the PICO Connect log folder it follows");
    Expect(!context.properties.Has(kHeadset, vr::Prop_DeviceBatteryPercentage_Float),
           "nothing is written before a battery event");

    // The provider polls the logs once a second, so every step waits past
    // that before handing it a new event.
    const auto step = [&](const std::string& line) {
        std::ofstream output(log_file, std::ios::binary | std::ios::app);
        output << line;
        output.close();
        std::this_thread::sleep_for(std::chrono::milliseconds(1200));
        std::cout << "RunFrame\n";
        provider->RunFrame();
    };
    const auto& properties = context.properties;
    const std::time_t now = std::time(nullptr);

    std::cout << "-- first event: HMD 40, left 80, right 90\n";
    step(EventLine(now, 40, 80, 90));
    Expect(Nearly(properties.ValueOf<float>(kHeadset, vr::Prop_DeviceBatteryPercentage_Float), 0.40F),
           "headset battery is written");
    Expect(properties.ValueOf<bool>(kHeadset, vr::Prop_DeviceProvidesBatteryStatus_Bool),
           "headset is flagged as providing battery status");
    Expect(!properties.Has(kHeadset, vr::Prop_DeviceIsCharging_Bool),
           "no charging state is claimed before the trend is known");
    Expect(Nearly(properties.ValueOf<float>(kLeft, vr::Prop_DeviceBatteryPercentage_Float), 0.80F) &&
               properties.ValueOf<bool>(kLeft, vr::Prop_DeviceProvidesBatteryStatus_Bool),
           "left controller battery is written");
    Expect(Nearly(properties.ValueOf<float>(kRight, vr::Prop_DeviceBatteryPercentage_Float), 0.90F) &&
               properties.ValueOf<bool>(kRight, vr::Prop_DeviceProvidesBatteryStatus_Bool),
           "right controller battery is written");
    Expect(Contains(context.log.lines, "battery source: " + log_file.string()),
           "the driver logs which file the events come from");
    Expect(Contains(context.log.lines, "set PICO_HMD battery to 40%"),
           "the driver logs the value it wrote");
    const float other_percentage = properties.ValueOf<float>(
        kOther, vr::Prop_DeviceBatteryPercentage_Float);
    Expect(Nearly(other_percentage, 0.55F) && !properties.Has(kOther, vr::Prop_DeviceIsCharging_Bool),
           "a device with its own battery reporting is left untouched");

    std::cout << "-- headset rises to 41\n";
    step(EventLine(now + 30, 41, 80, 90));
    Expect(Nearly(properties.ValueOf<float>(kHeadset, vr::Prop_DeviceBatteryPercentage_Float), 0.41F),
           "headset battery follows the event");
    Expect(properties.ValueOf<bool>(kHeadset, vr::Prop_DeviceIsCharging_Bool),
           "a rising percentage is reported as charging");

    std::cout << "-- headset falls to 40\n";
    step(EventLine(now + 60, 40, 80, 90));
    Expect(Nearly(properties.ValueOf<float>(kHeadset, vr::Prop_DeviceBatteryPercentage_Float), 0.40F),
           "headset battery follows the event");
    Expect(properties.Has(kHeadset, vr::Prop_DeviceIsCharging_Bool) &&
               !properties.ValueOf<bool>(kHeadset, vr::Prop_DeviceIsCharging_Bool),
           "a falling percentage is reported as not charging");
    Expect(!properties.Has(kLeft, vr::Prop_DeviceIsCharging_Bool) &&
               !properties.Has(kRight, vr::Prop_DeviceIsCharging_Bool),
           "steady controllers keep no charging claim");

    std::cout << "-- left controller switched off\n";
    step(EventLine(now + 90, 40, 0, 90));
    Expect(!properties.Has(kLeft, vr::Prop_DeviceBatteryPercentage_Float) &&
               !properties.Has(kLeft, vr::Prop_DeviceProvidesBatteryStatus_Bool),
           "an inactive controller gets its original (empty) properties back");
    Expect(Nearly(properties.ValueOf<float>(kRight, vr::Prop_DeviceBatteryPercentage_Float), 0.90F),
           "the other controller is kept");
    Expect(Contains(context.log.lines, "restored original properties for PICO_CONTROLLER_LEFT"),
           "the restore is logged");

    std::cout << "-- events stop (last one is 10 minutes old)\n";
    step(EventLine(now - 600, 40, 0, 90));
    Expect(!properties.Has(kHeadset, vr::Prop_DeviceBatteryPercentage_Float) &&
               !properties.Has(kHeadset, vr::Prop_DeviceIsCharging_Bool) &&
               !properties.Has(kRight, vr::Prop_DeviceBatteryPercentage_Float),
           "stale events restore every PICO device");
    Expect(Contains(context.log.lines, "battery event is stale"),
           "going stale is logged");

    std::cout << "-- events resume\n";
    step(EventLine(now + 120, 60, 70, 75));
    Expect(Nearly(properties.ValueOf<float>(kHeadset, vr::Prop_DeviceBatteryPercentage_Float), 0.60F) &&
               Nearly(properties.ValueOf<float>(kLeft, vr::Prop_DeviceBatteryPercentage_Float), 0.70F) &&
               Nearly(properties.ValueOf<float>(kRight, vr::Prop_DeviceBatteryPercentage_Float), 0.75F),
           "battery is written again after the source recovers");

    std::cout << "Cleanup\n";
    provider->Cleanup();
    Expect(Contains(context.log.lines, "cleaned up"), "Cleanup logs and returns");
    Expect(Nearly(properties.ValueOf<float>(kOther, vr::Prop_DeviceBatteryPercentage_Float), 0.55F),
           "the unrelated device is still untouched at the end");

    FreeLibrary(module);
    std::filesystem::remove_all(base);

    if (failures == 0) {
        std::cout << "driver host tests passed\n";
    }
    return failures == 0 ? 0 : 1;
}
