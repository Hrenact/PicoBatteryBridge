#include <iostream>
#include <string>

#include "battery_log_reader.h"

namespace {

int failures = 0;

void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

}  // namespace

int main() {
    const std::string active_line =
        R"([2026-09-17 00:31:01.178] [PSS] [debug] NotifyReceiveEvent: receive event DeviceBatteryVolumesEvent, json_str= {"device_battery_volume":[{"device_type":"kDeviceTypeHead","active":true,"battery_percent":72},{"device_type":"kDeviceTypeHandController","active":true,"battery_percent":100,"hand_side":"kSideLeft"},{"device_type":"kDeviceTypeHandController","active":true,"battery_percent":60,"hand_side":"kSideRight"}]})";
    PicoBatterySnapshot snapshot;
    Expect(BatteryLogReader::ParseEventLine(active_line, snapshot),
           "valid event parses");
    Expect(snapshot.headset && snapshot.headset->active &&
               snapshot.headset->percentage == 72,
           "headset value parses");
    Expect(snapshot.left_controller && snapshot.left_controller->active &&
               snapshot.left_controller->percentage == 100,
           "left controller value parses");
    Expect(snapshot.right_controller && snapshot.right_controller->active &&
               snapshot.right_controller->percentage == 60,
           "right controller value parses");

    const std::string inactive_line =
        R"([2026-09-17 00:32:01.178] DeviceBatteryVolumesEvent json_str= {"device_battery_volume":[{"device_type":"kDeviceTypeHandController","active":false,"battery_percent":0,"hand_side":"kSideRight"}]})";
    Expect(BatteryLogReader::ParseEventLine(inactive_line, snapshot),
           "inactive event parses");
    Expect(snapshot.right_controller && !snapshot.right_controller->active &&
               snapshot.right_controller->percentage == 0,
           "inactive state is preserved");

    const std::string invalid_percentage =
        R"([2026-09-17 00:32:01.178] DeviceBatteryVolumesEvent json_str= {"device_battery_volume":[{"device_type":"kDeviceTypeHead","active":true,"battery_percent":101}]})";
    Expect(!BatteryLogReader::ParseEventLine(invalid_percentage, snapshot),
           "out-of-range percentage is rejected");
    Expect(!BatteryLogReader::ParseEventLine("unrelated log line", snapshot),
           "unrelated line is rejected");

    if (failures == 0) {
        std::cout << "battery log parser tests passed\n";
    }
    return failures == 0 ? 0 : 1;
}
