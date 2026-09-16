#include <chrono>
#include <iostream>

#include "battery_log_reader.h"

namespace {

void PrintValue(const char* name, const std::optional<PicoBatteryValue>& value) {
    std::cout << name << '=';
    if (!value) {
        std::cout << "missing";
    } else {
        std::cout << value->percentage << "% active="
                  << (value->active ? "true" : "false");
    }
    std::cout << '\n';
}

}  // namespace

int main() {
    BatteryLogReader reader(BatteryLogReader::DefaultLogPath());
    reader.Poll();
    std::cout << "source=" << reader.path().u8string() << '\n';
    if (!reader.last_error().empty()) {
        std::cerr << reader.last_error() << '\n';
        return 1;
    }
    if (!reader.latest()) {
        std::cerr << "no battery event found\n";
        return 2;
    }
    PrintValue("HMD", reader.latest()->headset);
    PrintValue("LEFT", reader.latest()->left_controller);
    PrintValue("RIGHT", reader.latest()->right_controller);
    std::cout << "fresh="
              << (reader.IsFresh(std::chrono::seconds(90)) ? "true" : "false")
              << '\n';
    return 0;
}
