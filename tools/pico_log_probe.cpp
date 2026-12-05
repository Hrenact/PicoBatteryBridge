#include <chrono>
#include <cstring>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>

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

std::string Describe(const PicoBatterySnapshot& snapshot) {
    const auto describe = [](const char* name,
                             const std::optional<PicoBatteryValue>& value) {
        std::ostringstream stream;
        stream << ' ' << name << '=';
        if (!value) {
            stream << "missing";
        } else {
            stream << value->percentage << '%'
                   << (value->active ? "" : "(off)");
        }
        return stream.str();
    };
    const auto age =
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now() - snapshot.timestamp)
            .count();
    std::ostringstream stream;
    stream << snapshot.source.filename().string() << " age=" << age << "s"
           << describe("HMD", snapshot.headset)
           << describe("L", snapshot.left_controller)
           << describe("R", snapshot.right_controller);
    return stream.str();
}

}  // namespace

int main(int argc, char** argv) {
    const bool watch = argc > 1 && std::strcmp(argv[1], "--watch") == 0;
    const auto base_directory = BatteryLogReader::DefaultBaseDirectory();
    BatteryLogReader reader(base_directory);

    if (watch) {
        // Prints one line per new event until interrupted.
        std::string last_key;
        std::string last_error;
        for (;;) {
            reader.Poll();
            if (reader.last_error() != last_error) {
                last_error = reader.last_error();
                if (!last_error.empty()) {
                    std::cerr << last_error << '\n';
                }
            }
            if (reader.latest()) {
                const auto& snapshot = *reader.latest();
                const std::time_t seconds =
                    std::chrono::system_clock::to_time_t(snapshot.timestamp);
                std::string key = snapshot.source.string() +
                                  std::to_string(static_cast<long long>(seconds)) +
                                  std::to_string(
                                      snapshot.timestamp.time_since_epoch().count() %
                                      1000);
                if (key != last_key) {
                    last_key = std::move(key);
                    std::tm local_time{};
                    localtime_s(&local_time, &seconds);
                    std::cout << std::put_time(&local_time, "%H:%M:%S") << ' '
                              << Describe(snapshot) << std::endl;
                }
            }
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
    }

    reader.Poll();
    std::cout << "base=" << base_directory.u8string() << '\n';
    for (const auto& directory :
         BatteryLogReader::DiscoverLogDirectories(base_directory)) {
        std::cout << "logs=" << directory.u8string() << '\n';
    }
    if (!reader.last_error().empty()) {
        std::cerr << reader.last_error() << '\n';
        return 1;
    }
    if (!reader.latest()) {
        std::cerr << "no battery event found\n";
        return 2;
    }
    std::cout << "source=" << reader.latest()->source.u8string() << '\n';
    PrintValue("HMD", reader.latest()->headset);
    PrintValue("LEFT", reader.latest()->left_controller);
    PrintValue("RIGHT", reader.latest()->right_controller);
    std::cout << "fresh="
              << (reader.IsFresh(std::chrono::seconds(90)) ? "true" : "false")
              << '\n';
    return 0;
}
