#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>

struct PicoBatteryValue {
    bool active = false;
    int percentage = 0;
};

struct PicoBatterySnapshot {
    std::optional<PicoBatteryValue> headset;
    std::optional<PicoBatteryValue> left_controller;
    std::optional<PicoBatteryValue> right_controller;
    std::chrono::system_clock::time_point timestamp{};
};

class BatteryLogReader {
public:
    explicit BatteryLogReader(std::filesystem::path log_path);

    static std::filesystem::path DefaultLogPath();
    static bool ParseEventLine(const std::string& line,
                               PicoBatterySnapshot& snapshot);

    bool Poll();
    bool IsFresh(std::chrono::seconds maximum_age) const;
    const std::optional<PicoBatterySnapshot>& latest() const;
    const std::filesystem::path& path() const;
    const std::string& last_error() const;

private:
    void ProcessCompleteLines();

    std::filesystem::path log_path_;
    std::uintmax_t offset_ = 0;
    bool initialized_ = false;
    bool discard_initial_partial_line_ = false;
    std::string pending_;
    std::optional<PicoBatterySnapshot> latest_;
    std::string last_error_;
};
