#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

struct PicoBatteryValue {
    bool active = false;
    int percentage = 0;
};

struct PicoBatterySnapshot {
    std::optional<PicoBatteryValue> headset;
    std::optional<PicoBatteryValue> left_controller;
    std::optional<PicoBatteryValue> right_controller;
    std::chrono::system_clock::time_point timestamp{};
    std::filesystem::path source;
};

// Tails PICO Connect's logs for battery events.
//
// PICO Connect has moved the event between releases, so nothing is pinned to
// one file name:
//   - 10.x (data folder "PICO Connect") logged it to pico_connect_sdk.log as
//     "receive event DeviceBatteryVolumesEvent, ... json_str= {...}" and to
//     pico_connect<N>.log as "receive json event, type:
//     DeviceBatteryVolumesEvent, content: {...}".
//   - 20.x installs as "PICO Connect TMP", so its data folder is
//     "PICO Connect TMP", and only the second shape is still written.
// The reader scans every "PICO Connect*" data folder, follows every log file
// that is being written in it (including rotations), and parses every shape.
class BatteryLogReader {
public:
    // base_directory is where PICO Connect keeps its per-user data folders.
    explicit BatteryLogReader(
        std::filesystem::path base_directory,
        std::chrono::milliseconds rescan_interval = std::chrono::seconds(2));

    static std::filesystem::path DefaultBaseDirectory();

    // "<base>/PICO Connect*/logs" for each existing data folder.
    static std::vector<std::filesystem::path> DiscoverLogDirectories(
        const std::filesystem::path& base_directory);

    static bool ParseEventLine(const std::string& line,
                               PicoBatterySnapshot& snapshot);

    bool Poll();
    bool IsFresh(std::chrono::seconds maximum_age) const;
    const std::optional<PicoBatterySnapshot>& latest() const;
    const std::string& last_error() const;

private:
    struct FileTail {
        std::uintmax_t offset = 0;
        bool positioned = false;
        bool discard_partial_line = false;
        std::string pending;
    };

    void RefreshFiles();
    void Follow(const std::filesystem::path& path, FileTail& tail);
    void ProcessCompleteLines(FileTail& tail,
                              const std::filesystem::path& path);

    std::filesystem::path base_directory_;
    std::chrono::milliseconds rescan_interval_;
    std::unordered_map<std::string, FileTail> tails_;
    std::optional<PicoBatterySnapshot> latest_;
    std::chrono::steady_clock::time_point next_refresh_{};
    std::string last_error_;
};
