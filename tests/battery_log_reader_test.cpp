#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "battery_log_reader.h"

namespace {

int failures = 0;
const char* scenario = "";

void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL[" << scenario << "]: " << message << '\n';
        ++failures;
    }
}

std::tm LocalTime(int year,
                  int month,
                  int day,
                  int hour,
                  int minute,
                  int second) {
    std::tm local_time{};
    local_time.tm_year = year - 1900;
    local_time.tm_mon = month - 1;
    local_time.tm_mday = day;
    local_time.tm_hour = hour;
    local_time.tm_min = minute;
    local_time.tm_sec = second;
    local_time.tm_isdst = -1;
    return local_time;
}

std::string Pad(int value, int width) {
    const std::string text = std::to_string(value);
    return std::string(width - text.size(), '0') + text;
}

// "[Dec-04-2026 01:15:20.497]": the Electron log of both releases.
std::string ElectronTimestamp(const std::tm& local_time, int milliseconds) {
    static constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr",
                                              "May", "Jun", "Jul", "Aug",
                                              "Sep", "Oct", "Nov", "Dec"};
    return std::string(kMonths[local_time.tm_mon]) + "-" +
           Pad(local_time.tm_mday, 2) + "-" +
           std::to_string(local_time.tm_year + 1900) + " " +
           Pad(local_time.tm_hour, 2) + ":" + Pad(local_time.tm_min, 2) + ":" +
           Pad(local_time.tm_sec, 2) + "." + Pad(milliseconds, 3);
}

// "[2026-10-27 00:39:19.973]": pico_connect_sdk.log.
std::string SdkTimestamp(const std::tm& local_time, int milliseconds) {
    return std::to_string(local_time.tm_year + 1900) + "-" +
           Pad(local_time.tm_mon + 1, 2) + "-" + Pad(local_time.tm_mday, 2) +
           " " + Pad(local_time.tm_hour, 2) + ":" +
           Pad(local_time.tm_min, 2) + ":" + Pad(local_time.tm_sec, 2) + "." +
           Pad(milliseconds, 3);
}

std::string Controller(bool active, int percentage) {
    return std::string("\"active\":") + (active ? "true" : "false") +
           ",\"battery_percent\":" + std::to_string(percentage);
}

std::string CallbackController(const char* side, bool active, int percentage) {
    return std::string("{\"deviceType\":\"kDeviceTypeHandController\",\"side\":\"") +
           side + "\",\"active\":" + (active ? "true" : "false") +
           ",\"percentage\":" + std::to_string(percentage) + "}";
}

// A controller is reported active only while it is switched on.
std::string EventJson(int headset, int left, int right) {
    return "{\"device_battery_volume\":[{\"device_type\":\"kDeviceTypeHead\"," +
           Controller(true, headset) + "},{\"device_type\":\"kDeviceTypeHandController\"," +
           Controller(left > 0, left) +
           ",\"hand_side\":\"kSideLeft\"},{\"device_type\":\"kDeviceTypeHandController\"," +
           Controller(right > 0, right) + ",\"hand_side\":\"kSideRight\"}]}";
}

std::string CallbackJson(int headset, int left, int right) {
    return std::string("[{\"deviceType\":\"kDeviceTypeHead\",\"active\":true,\"percentage\":") +
           std::to_string(headset) + "}," +
           CallbackController("kSideLeft", left > 0, left) + "," +
           CallbackController("kSideRight", right > 0, right) + "]";
}

// "receive json event, type: DeviceBatteryVolumesEvent, content: {...}":
// pico_connect<N>.log, the only shape PICO Connect 20.x writes.
std::string ElectronEventLine(const std::tm& local_time,
                              int milliseconds,
                              int headset,
                              int left,
                              int right) {
    return "[" + ElectronTimestamp(local_time, milliseconds) +
           "] [info]  receive json event, type: DeviceBatteryVolumesEvent, content: " +
           EventJson(headset, left, right) + "\n";
}

// "update battery info callback, battery_info: [...]": the UI callback that
// repeats the event in the same log.
std::string CallbackLine(const std::tm& local_time,
                         int milliseconds,
                         int headset,
                         int left,
                         int right) {
    return "[" + ElectronTimestamp(local_time, milliseconds) +
           "] [info]  update battery info callback, battery_info: " +
           CallbackJson(headset, left, right) + "\n";
}

// "NotifyReceiveEvent: receive event DeviceBatteryVolumesEvent, {...},
// json_str= {...}": pico_connect_sdk.log as written by PICO Connect 10.x.
std::string SdkEventLine(const std::tm& local_time,
                         int milliseconds,
                         int headset,
                         int left,
                         int right) {
    return "[" + SdkTimestamp(local_time, milliseconds) +
           "] [PSS] [debug] [29428|45300]pico_connect_external.cpp:148 "
           "NotifyReceiveEvent: receive event DeviceBatteryVolumesEvent, "
           "{device_battery_volume { device_type: kDeviceTypeHead active: true "
           "battery_percent: " + std::to_string(headset) +
           " }}, json_str= " + EventJson(headset, left, right) +
           ", this= 0x20c8b9f2510\n";
}

void WriteFile(const std::filesystem::path& path,
               const std::string& content,
               bool append = false) {
    std::ofstream output(path, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    output << content;
}

int HeadsetPercentage(const BatteryLogReader& reader) {
    return reader.latest() && reader.latest()->headset
               ? reader.latest()->headset->percentage
               : -1;
}

std::chrono::system_clock::time_point TimePoint(const std::tm& local_time) {
    std::tm copy = local_time;
    return std::chrono::system_clock::from_time_t(std::mktime(&copy));
}

void TestLineParsing() {
    PicoBatterySnapshot snapshot;

    // 10.x SDK log shape.
    const std::string sdk_line =
        R"([2026-09-17 00:31:01.178] [PSS] [debug] NotifyReceiveEvent: receive event DeviceBatteryVolumesEvent, json_str= {"device_battery_volume":[{"device_type":"kDeviceTypeHead","active":true,"battery_percent":72},{"device_type":"kDeviceTypeHandController","active":true,"battery_percent":100,"hand_side":"kSideLeft"},{"device_type":"kDeviceTypeHandController","active":true,"battery_percent":60,"hand_side":"kSideRight"}]})";
    Expect(BatteryLogReader::ParseEventLine(sdk_line, snapshot),
           "SDK log shape parses");
    Expect(snapshot.headset && snapshot.headset->active &&
               snapshot.headset->percentage == 72,
           "SDK log shape: headset value parses");
    Expect(snapshot.left_controller && snapshot.left_controller->active &&
               snapshot.left_controller->percentage == 100,
           "SDK log shape: left controller value parses");
    Expect(snapshot.right_controller && snapshot.right_controller->active &&
               snapshot.right_controller->percentage == 60,
           "SDK log shape: right controller value parses");
    Expect(snapshot.timestamp == TimePoint(LocalTime(2026, 9, 17, 0, 31, 1)) +
                               std::chrono::milliseconds(178),
           "SDK log shape: timestamp parses");

    // 20.x Electron log shape.
    const std::string electron_line =
        R"([Dec-04-2026 01:15:20.497] [info]  receive json event, type: DeviceBatteryVolumesEvent, content: {"device_battery_volume":[{"device_type":"kDeviceTypeHead","active":true,"battery_percent":64},{"device_type":"kDeviceTypeHandController","active":false,"battery_percent":0,"hand_side":"kSideLeft"},{"device_type":"kDeviceTypeHandController","active":true,"battery_percent":41,"hand_side":"kSideRight"}]})";
    Expect(BatteryLogReader::ParseEventLine(electron_line, snapshot),
           "Electron log shape parses");
    Expect(snapshot.headset && snapshot.headset->active &&
               snapshot.headset->percentage == 64,
           "Electron log shape: headset value parses");
    Expect(snapshot.left_controller && !snapshot.left_controller->active &&
               snapshot.left_controller->percentage == 0,
           "Electron log shape: switched-off controller stays inactive");
    Expect(snapshot.right_controller && snapshot.right_controller->active &&
               snapshot.right_controller->percentage == 41,
           "Electron log shape: right controller value parses");
    Expect(snapshot.timestamp == TimePoint(LocalTime(2026, 12, 4, 1, 15, 20)) +
                               std::chrono::milliseconds(497),
           "Electron log shape: timestamp parses");

    // The UI callback that repeats the event.
    const std::string callback_line =
        R"([Dec-04-2026 01:15:20.497] [info]  update battery info callback, battery_info: [{"deviceType":"kDeviceTypeHead","active":true,"percentage":63},{"deviceType":"kDeviceTypeHandController","side":"kSideLeft","active":true,"percentage":100},{"deviceType":"kDeviceTypeHandController","side":"kSideRight","active":false,"percentage":0}])";
    Expect(BatteryLogReader::ParseEventLine(callback_line, snapshot),
           "callback shape parses");
    Expect(snapshot.headset && snapshot.headset->percentage == 63 &&
               snapshot.left_controller &&
               snapshot.left_controller->percentage == 100 &&
               snapshot.right_controller && !snapshot.right_controller->active,
           "callback shape: values parse");
    Expect(snapshot.timestamp == TimePoint(LocalTime(2026, 12, 4, 1, 15, 20)) +
                               std::chrono::milliseconds(497),
           "callback shape: timestamp parses");

    // Both timestamp shapes order against each other.
    const auto december = snapshot.timestamp;
    Expect(BatteryLogReader::ParseEventLine(sdk_line, snapshot) &&
               december > snapshot.timestamp,
           "timestamps of both shapes compare correctly");

    // Rejections.
    const std::string inactive_line =
        R"([2026-09-17 00:32:01.178] DeviceBatteryVolumesEvent json_str= {"device_battery_volume":[{"device_type":"kDeviceTypeHandController","active":false,"battery_percent":0,"hand_side":"kSideRight"}]})";
    Expect(BatteryLogReader::ParseEventLine(inactive_line, snapshot) &&
               snapshot.right_controller &&
               !snapshot.right_controller->active,
           "inactive state is preserved");
    const std::string invalid_percentage =
        R"([2026-09-17 00:32:01.178] DeviceBatteryVolumesEvent json_str= {"device_battery_volume":[{"device_type":"kDeviceTypeHead","active":true,"battery_percent":101}]})";
    Expect(!BatteryLogReader::ParseEventLine(invalid_percentage, snapshot),
           "out-of-range percentage is rejected");
    Expect(!BatteryLogReader::ParseEventLine(
               R"(receive json event, type: DeviceBatteryVolumesEvent, content: {"device_battery_volume":[{"device_type":"kDeviceTypeHead","active":true,"battery_percent":50}]})",
               snapshot),
           "a line without a timestamp is rejected");
    Expect(!BatteryLogReader::ParseEventLine("unrelated log line", snapshot),
           "unrelated line is rejected");
}

// The whole following scenario, run once per base path.
void RunFollowingScenario(const std::filesystem::path& base) {
    std::filesystem::remove_all(base);
    const std::filesystem::path legacy_logs = base / "PICO Connect" / "logs";
    const std::filesystem::path current_logs =
        base / "PICO Connect TMP" / "logs";
    std::filesystem::create_directories(legacy_logs);
    std::filesystem::create_directories(current_logs);
    std::filesystem::create_directories(base / "Another App" / "logs");

    const auto directories =
        BatteryLogReader::DiscoverLogDirectories(base);
    Expect(directories.size() == 2,
           "finds the log folders of both releases and nothing else");

    // Leftovers of an older release are not mistaken for live data.
    const std::filesystem::path legacy_sdk =
        legacy_logs / "pico_connect_sdk.log";
    WriteFile(legacy_sdk,
              SdkEventLine(LocalTime(2026, 10, 27, 0, 39, 19), 973, 72, 100, 60));
    std::filesystem::last_write_time(
        legacy_sdk, std::filesystem::file_time_type::clock::now() -
                        std::chrono::hours(24));

    BatteryLogReader reader(base, std::chrono::milliseconds(0));
    reader.Poll();
    Expect(!reader.latest(), "stale logs of an older release are ignored");
    Expect(reader.last_error().empty(), "existing log folders are not an error");

    // Log lines are stamped with the current local time, as PICO Connect does.
    const std::time_t now = std::time(nullptr);
    const std::tm now_local = *std::localtime(&now);
    auto later = now_local;
    later.tm_sec += 30;
    std::mktime(&later);

    // The Electron log of the current release is discovered and followed.
    const std::filesystem::path first =
        current_logs / "pico_connect18.log";
    WriteFile(first, ElectronEventLine(now_local, 0, 100, 0, 0));
    reader.Poll();
    Expect(reader.latest() && reader.latest()->source == first,
           "the current release's Electron log becomes the source");
    Expect(HeadsetPercentage(reader) == 100, "headset value is read");
    Expect(reader.latest() && reader.latest()->left_controller &&
               !reader.latest()->left_controller->active,
           "controller reported as off is kept inactive");
    Expect(reader.IsFresh(std::chrono::seconds(90)),
           "an event written just now is fresh");

    // Appended events are followed; CRLF line endings are tolerated.
    WriteFile(first, ElectronEventLine(later, 500, 99, 80, 81), true);
    reader.Poll();
    Expect(HeadsetPercentage(reader) == 99 &&
               reader.latest()->left_controller->active &&
               reader.latest()->left_controller->percentage == 80 &&
               reader.latest()->right_controller->percentage == 81,
           "appended events are followed");

    // Rotation to a new file name is followed.
    auto rotated = later;
    rotated.tm_sec += 30;
    std::mktime(&rotated);
    const std::filesystem::path second =
        current_logs / "pico_connect19.log";
    WriteFile(second, ElectronEventLine(rotated, 0, 98, 80, 81));
    reader.Poll();
    Expect(reader.latest()->source == second && HeadsetPercentage(reader) == 98,
           "rotation to a new log file is followed");

    // An older event appended to the rotated-out file never wins.
    WriteFile(first, ElectronEventLine(now_local, 0, 10, 10, 10), true);
    reader.Poll();
    Expect(reader.latest()->source == second && HeadsetPercentage(reader) == 98,
           "older events in another file are ignored");

    // The SDK log shape is accepted as well.
    auto sdk_time = rotated;
    sdk_time.tm_sec += 30;
    std::mktime(&sdk_time);
    const std::filesystem::path sdk = current_logs / "pico_connect_sdk.log";
    WriteFile(sdk, "unrelated filler line\n" +
                       SdkEventLine(sdk_time, 973, 77, 55, 66));
    reader.Poll();
    Expect(reader.latest()->source == sdk && HeadsetPercentage(reader) == 77,
           "the SDK log shape is accepted");

    // The UI callback shape is accepted as well.
    auto callback_time = sdk_time;
    callback_time.tm_sec += 30;
    std::mktime(&callback_time);
    WriteFile(second, CallbackLine(callback_time, 5, 76, 55, 66), true);
    reader.Poll();
    Expect(reader.latest()->source == second && HeadsetPercentage(reader) == 76,
           "the callback shape is accepted");

    // A file that shrinks (truncated or replaced) is re-read from its start.
    auto truncated_time = callback_time;
    truncated_time.tm_sec += 30;
    std::mktime(&truncated_time);
    WriteFile(sdk, SdkEventLine(truncated_time, 0, 75, 55, 66));
    reader.Poll();
    Expect(reader.latest()->source == sdk && HeadsetPercentage(reader) == 75,
           "a truncated log file is re-read");

    // A line that is still being written waits for its newline.
    auto partial_time = truncated_time;
    partial_time.tm_sec += 30;
    std::mktime(&partial_time);
    const std::string partial =
        ElectronEventLine(partial_time, 0, 74, 55, 66);
    WriteFile(second, partial.substr(0, 60), true);
    reader.Poll();
    Expect(HeadsetPercentage(reader) == 75, "an unfinished line is not parsed");
    WriteFile(second, partial.substr(60), true);
    reader.Poll();
    Expect(reader.latest()->source == second && HeadsetPercentage(reader) == 74,
           "the line is parsed once it is complete");

    // A release that goes back to the old folder is followed there too.
    auto revived_time = partial_time;
    revived_time.tm_sec += 30;
    std::mktime(&revived_time);
    WriteFile(legacy_sdk, SdkEventLine(revived_time, 0, 73, 55, 66), true);
    reader.Poll();
    Expect(reader.latest()->source == legacy_sdk &&
               HeadsetPercentage(reader) == 73,
           "a release writing to the old folder again is followed");

    // A large log that is being written is opened from its tail window.
    const std::filesystem::path large = current_logs / "pico_connect20.log";
    std::string large_content;
    for (int index = 0; index < 11000; ++index) {
        large_content +=
            "filler line that pushes the events beyond the tail window\n";
    }
    auto large_time = revived_time;
    large_time.tm_sec += 30;
    std::mktime(&large_time);
    large_content += ElectronEventLine(large_time, 0, 72, 55, 66);
    WriteFile(large, large_content);
    reader.Poll();
    Expect(reader.latest()->source == large && HeadsetPercentage(reader) == 72,
           "a large log being written is opened from its tail");


    // Nothing to search is reported instead of crashing.
    BatteryLogReader missing(base / "does not exist",
                             std::chrono::milliseconds(0));
    missing.Poll();
    Expect(!missing.latest() && !missing.last_error().empty(),
           "a missing base folder is reported");

    std::filesystem::remove_all(base);
}

void TestLogFileFollowing() {
    const std::filesystem::path temporary =
        std::filesystem::temp_directory_path();

    scenario = "ascii base path";
    RunFollowingScenario(temporary / "picobatterybridge_reader_test");

    // A user name written in Chinese (code page 936): nothing may throw and
    // the logs must still be found.
    scenario = "non-ASCII base path";
    std::filesystem::path non_ascii = temporary / L"picobatterybridge_5f20_4e09";
    non_ascii += static_cast<std::filesystem::path::value_type>(0x5f20);
    non_ascii += static_cast<std::filesystem::path::value_type>(0x4e09);
    RunFollowingScenario(non_ascii);
}

}  // namespace

int main() {
    TestLineParsing();
    TestLogFileFollowing();

    if (failures == 0) {
        std::cout << "battery log parser tests passed\n";
    }
    return failures == 0 ? 0 : 1;
}
