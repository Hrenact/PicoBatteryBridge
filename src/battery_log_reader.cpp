#include "battery_log_reader.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace {

constexpr std::uintmax_t kInitialTailBytes = 256U * 1024U;
constexpr std::size_t kMaximumPendingBytes = 1024U * 1024U;

std::optional<std::string> ExtractString(const std::string& object,
                                         const std::string& field) {
    const std::string marker = "\"" + field + "\":\"";
    const std::size_t begin = object.find(marker);
    if (begin == std::string::npos) {
        return std::nullopt;
    }
    const std::size_t value_begin = begin + marker.size();
    const std::size_t value_end = object.find('"', value_begin);
    if (value_end == std::string::npos) {
        return std::nullopt;
    }
    return object.substr(value_begin, value_end - value_begin);
}

std::optional<bool> ExtractBool(const std::string& object,
                                const std::string& field) {
    const std::string marker = "\"" + field + "\":";
    const std::size_t begin = object.find(marker);
    if (begin == std::string::npos) {
        return std::nullopt;
    }
    const std::size_t value_begin = begin + marker.size();
    if (object.compare(value_begin, 4, "true") == 0) {
        return true;
    }
    if (object.compare(value_begin, 5, "false") == 0) {
        return false;
    }
    return std::nullopt;
}

std::optional<int> ExtractInt(const std::string& object,
                              const std::string& field) {
    const std::string marker = "\"" + field + "\":";
    const std::size_t begin = object.find(marker);
    if (begin == std::string::npos) {
        return std::nullopt;
    }
    const std::size_t value_begin = begin + marker.size();
    std::size_t consumed = 0;
    try {
        const int value = std::stoi(object.substr(value_begin), &consumed);
        if (consumed == 0) {
            return std::nullopt;
        }
        return value;
    } catch (...) {
        return std::nullopt;
    }
}

bool ParseTimestamp(const std::string& line,
                    std::chrono::system_clock::time_point& timestamp) {
    if (line.size() < 25 || line.front() != '[' || line[20] != '.') {
        return false;
    }

    std::tm local_time{};
    std::istringstream input(line.substr(1, 19));
    input >> std::get_time(&local_time, "%Y-%m-%d %H:%M:%S");
    if (input.fail()) {
        return false;
    }
    local_time.tm_isdst = -1;

    int milliseconds = 0;
    try {
        milliseconds = std::stoi(line.substr(21, 3));
    } catch (...) {
        return false;
    }

    const std::time_t seconds = std::mktime(&local_time);
    if (seconds == static_cast<std::time_t>(-1)) {
        return false;
    }
    timestamp = std::chrono::system_clock::from_time_t(seconds) +
                std::chrono::milliseconds(milliseconds);
    return true;
}

}  // namespace

BatteryLogReader::BatteryLogReader(std::filesystem::path log_path)
    : log_path_(std::move(log_path)) {}

std::filesystem::path BatteryLogReader::DefaultLogPath() {
    const char* app_data = std::getenv("APPDATA");
    if (app_data == nullptr || *app_data == '\0') {
        return {};
    }
    return std::filesystem::path(app_data) / "PICO Connect" / "logs" /
           "pico_connect_sdk.log";
}

bool BatteryLogReader::ParseEventLine(const std::string& line,
                                      PicoBatterySnapshot& snapshot) {
    constexpr const char* kEventName = "DeviceBatteryVolumesEvent";
    constexpr const char* kJsonMarker = "json_str= ";
    constexpr const char* kArrayMarker = "\"device_battery_volume\":[";

    if (line.find(kEventName) == std::string::npos) {
        return false;
    }
    const std::size_t json_position = line.find(kJsonMarker);
    if (json_position == std::string::npos) {
        return false;
    }
    const std::size_t array_position = line.find(kArrayMarker, json_position);
    if (array_position == std::string::npos) {
        return false;
    }

    PicoBatterySnapshot parsed;
    if (!ParseTimestamp(line, parsed.timestamp)) {
        return false;
    }

    std::size_t position = array_position + std::char_traits<char>::length(kArrayMarker);
    bool found_device = false;
    while (true) {
        const std::size_t object_begin = line.find('{', position);
        const std::size_t array_end = line.find(']', position);
        if (object_begin == std::string::npos ||
            (array_end != std::string::npos && object_begin > array_end)) {
            break;
        }
        const std::size_t object_end = line.find('}', object_begin);
        if (object_end == std::string::npos) {
            break;
        }

        const std::string object =
            line.substr(object_begin, object_end - object_begin + 1);
        const auto device_type = ExtractString(object, "device_type");
        const auto active = ExtractBool(object, "active");
        const auto percentage = ExtractInt(object, "battery_percent");
        if (!device_type || !active || !percentage ||
            *percentage < 0 || *percentage > 100) {
            position = object_end + 1;
            continue;
        }

        const PicoBatteryValue value{*active, *percentage};
        if (*device_type == "kDeviceTypeHead") {
            parsed.headset = value;
            found_device = true;
        } else if (*device_type == "kDeviceTypeHandController") {
            const auto side = ExtractString(object, "hand_side");
            if (side && *side == "kSideLeft") {
                parsed.left_controller = value;
                found_device = true;
            } else if (side && *side == "kSideRight") {
                parsed.right_controller = value;
                found_device = true;
            }
        }
        position = object_end + 1;
    }

    if (!found_device) {
        return false;
    }
    snapshot = parsed;
    return true;
}

bool BatteryLogReader::Poll() {
    last_error_.clear();
    std::error_code filesystem_error;
    const std::uintmax_t file_size =
        std::filesystem::file_size(log_path_, filesystem_error);
    if (filesystem_error) {
        last_error_ = "cannot read log file size: " + filesystem_error.message();
        return false;
    }

    if (!initialized_) {
        offset_ = file_size > kInitialTailBytes
                      ? file_size - kInitialTailBytes
                      : 0;
        discard_initial_partial_line_ = offset_ != 0;
        initialized_ = true;
    } else if (file_size < offset_) {
        offset_ = 0;
        pending_.clear();
        discard_initial_partial_line_ = false;
    }

    if (file_size == offset_) {
        return false;
    }

    std::ifstream input(log_path_, std::ios::binary);
    if (!input) {
        last_error_ = "cannot open log file";
        return false;
    }
    input.seekg(static_cast<std::streamoff>(offset_), std::ios::beg);
    std::string bytes(static_cast<std::size_t>(file_size - offset_), '\0');
    input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    const std::streamsize bytes_read = input.gcount();
    if (bytes_read <= 0) {
        return false;
    }

    bytes.resize(static_cast<std::size_t>(bytes_read));
    offset_ += static_cast<std::uintmax_t>(bytes_read);
    pending_.append(bytes);
    if (pending_.size() > kMaximumPendingBytes) {
        pending_.erase(0, pending_.size() - kMaximumPendingBytes);
        discard_initial_partial_line_ = true;
    }

    const auto previous_timestamp =
        latest_ ? latest_->timestamp : std::chrono::system_clock::time_point{};
    ProcessCompleteLines();
    return latest_ && latest_->timestamp != previous_timestamp;
}

bool BatteryLogReader::IsFresh(std::chrono::seconds maximum_age) const {
    if (!latest_) {
        return false;
    }
    const auto age = std::chrono::system_clock::now() - latest_->timestamp;
    return age >= -std::chrono::minutes(5) && age <= maximum_age;
}

const std::optional<PicoBatterySnapshot>& BatteryLogReader::latest() const {
    return latest_;
}

const std::filesystem::path& BatteryLogReader::path() const {
    return log_path_;
}

const std::string& BatteryLogReader::last_error() const {
    return last_error_;
}

void BatteryLogReader::ProcessCompleteLines() {
    if (discard_initial_partial_line_) {
        const std::size_t newline = pending_.find('\n');
        if (newline == std::string::npos) {
            return;
        }
        pending_.erase(0, newline + 1);
        discard_initial_partial_line_ = false;
    }

    std::size_t consumed = 0;
    while (true) {
        const std::size_t newline = pending_.find('\n', consumed);
        if (newline == std::string::npos) {
            break;
        }
        std::string line = pending_.substr(consumed, newline - consumed);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        PicoBatterySnapshot snapshot;
        if (ParseEventLine(line, snapshot)) {
            latest_ = snapshot;
        }
        consumed = newline + 1;
    }
    pending_.erase(0, consumed);
}
