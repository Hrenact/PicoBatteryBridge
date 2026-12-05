#include "battery_log_reader.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <string_view>

namespace {

// A file first seen while it is being written is opened this far from its end
// so that the latest event is available without replaying the whole file.
constexpr std::uintmax_t kInitialTailBytes = 512U * 1024U;
constexpr auto kRecentlyWritten = std::chrono::seconds(120);
// After a long pause (standby, a busy frame) only the newest bytes are read.
constexpr std::uintmax_t kMaximumReadBytes = 4U * 1024U * 1024U;
constexpr std::size_t kMaximumPendingBytes = 1024U * 1024U;

// Field names of the two JSON shapes the event is logged in: the event itself
// and the UI callback that repeats it.
struct FieldNames {
    const char* device_type;
    const char* side;
    const char* percentage;
};

constexpr FieldNames kEventFields{"device_type", "hand_side",
                                  "battery_percent"};
constexpr FieldNames kCallbackFields{"deviceType", "side", "percentage"};

bool ReadChar(std::string_view text, std::size_t& position, char expected) {
    if (position >= text.size() || text[position] != expected) {
        return false;
    }
    ++position;
    return true;
}

bool ReadDigits(std::string_view text,
                std::size_t& position,
                std::size_t count,
                int& value) {
    if (text.size() < position + count) {
        return false;
    }
    int parsed = 0;
    for (std::size_t index = 0; index < count; ++index) {
        const char digit = text[position + index];
        if (digit < '0' || digit > '9') {
            return false;
        }
        parsed = parsed * 10 + (digit - '0');
    }
    position += count;
    value = parsed;
    return true;
}

// Parses the two leading shapes PICO Connect uses:
//   "[2026-10-27 00:39:19.973]" (SDK log)
//   "[Oct-17-2026 01:32:13.942]" (Electron log)
// Month names are matched literally so that the result does not depend on the
// process locale, which another driver loaded into vrserver may change.
bool ParseTimestamp(const std::string& line,
                    std::chrono::system_clock::time_point& timestamp) {
    static constexpr std::array<const std::string_view, 12> kMonths = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

    const std::string_view text(line);
    std::size_t position = 0;
    std::tm local_time{};
    if (!ReadChar(text, position, '[')) {
        return false;
    }

    if (line.size() > 3 &&
        std::isalpha(static_cast<unsigned char>(line[1])) != 0) {
        std::size_t month = kMonths.size();
        for (std::size_t index = 0; index < kMonths.size(); ++index) {
            if (text.substr(1, 3) == kMonths[index]) {
                month = index;
                break;
            }
        }
        if (month == kMonths.size()) {
            return false;
        }
        local_time.tm_mon = static_cast<int>(month);
        position = 4;
        if (!ReadChar(text, position, '-') ||
            !ReadDigits(text, position, 2, local_time.tm_mday) ||
            !ReadChar(text, position, '-') ||
            !ReadDigits(text, position, 4, local_time.tm_year) ||
            !ReadChar(text, position, ' ')) {
            return false;
        }
    } else {
        if (!ReadDigits(text, position, 4, local_time.tm_year) ||
            !ReadChar(text, position, '-') ||
            !ReadDigits(text, position, 2, local_time.tm_mon) ||
            !ReadChar(text, position, '-') ||
            !ReadDigits(text, position, 2, local_time.tm_mday) ||
            !ReadChar(text, position, ' ')) {
            return false;
        }
        local_time.tm_mon -= 1;
    }

    int milliseconds = 0;
    if (!ReadDigits(text, position, 2, local_time.tm_hour) ||
        !ReadChar(text, position, ':') ||
        !ReadDigits(text, position, 2, local_time.tm_min) ||
        !ReadChar(text, position, ':') ||
        !ReadDigits(text, position, 2, local_time.tm_sec) ||
        !ReadChar(text, position, '.') ||
        !ReadDigits(text, position, 3, milliseconds) ||
        !ReadChar(text, position, ']')) {
        return false;
    }

    local_time.tm_year -= 1900;
    local_time.tm_isdst = -1;
    const std::time_t seconds = std::mktime(&local_time);
    if (seconds == static_cast<std::time_t>(-1)) {
        return false;
    }
    timestamp = std::chrono::system_clock::from_time_t(seconds) +
                std::chrono::milliseconds(milliseconds);
    return true;
}

std::optional<std::string> ExtractString(const std::string& object,
                                         const char* field) {
    const std::string marker = std::string("\"") + field + "\":\"";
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

std::optional<bool> ExtractBool(const std::string& object, const char* field) {
    const std::string marker = std::string("\"") + field + "\":";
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

std::optional<int> ExtractInt(const std::string& object, const char* field) {
    const std::string marker = std::string("\"") + field + "\":";
    const std::size_t begin = object.find(marker);
    if (begin == std::string::npos) {
        return std::nullopt;
    }
    const std::size_t value_begin = begin + marker.size();
    // Limit the parse to digits so that "100}" does not run past the value.
    std::size_t digits = 0;
    while (value_begin + digits < object.size() &&
           object[value_begin + digits] >= '0' &&
           object[value_begin + digits] <= '9') {
        ++digits;
    }
    if (digits == 0 || digits > 9) {
        return std::nullopt;
    }
    int value = 0;
    const char* first = object.data() + value_begin;
    const auto result =
        std::from_chars(first, first + digits, value);
    if (result.ec != std::errc() || result.ptr != first + digits) {
        return std::nullopt;
    }
    return value;
}

bool EqualsIgnoreCase(std::string_view left, std::string_view right) {
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t index = 0; index < left.size(); ++index) {
        if (std::tolower(static_cast<unsigned char>(left[index])) !=
            std::tolower(static_cast<unsigned char>(right[index]))) {
            return false;
        }
    }
    return true;
}

bool IsPicoConnectFolder(const std::filesystem::path& path) {
    static constexpr std::string_view kPrefix = "PICO Connect";
    const std::string name = path.filename().string();
    return name.size() >= kPrefix.size() &&
           EqualsIgnoreCase(std::string_view(name).substr(0, kPrefix.size()),
                            kPrefix);
}

}  // namespace

BatteryLogReader::BatteryLogReader(std::filesystem::path base_directory,
                                   std::chrono::milliseconds rescan_interval)
    : base_directory_(std::move(base_directory)),
      rescan_interval_(rescan_interval) {}

std::filesystem::path BatteryLogReader::DefaultBaseDirectory() {
#if defined(_WIN32)
    // Read as UTF-16: the narrow environment holds the ANSI code page, and a
    // user name outside it cannot be converted into a path.
    const wchar_t* app_data = _wgetenv(L"APPDATA");
    if (app_data == nullptr || *app_data == L'\0') {
        return {};
    }
    return std::filesystem::path(app_data);
#else
    const char* app_data = std::getenv("APPDATA");
    if (app_data == nullptr || *app_data == '\0') {
        return {};
    }
    return std::filesystem::path(app_data);
#endif
}

std::vector<std::filesystem::path> BatteryLogReader::DiscoverLogDirectories(
    const std::filesystem::path& base_directory) {
    std::vector<std::filesystem::path> directories;
    if (base_directory.empty()) {
        return directories;
    }

    std::error_code error;
    std::filesystem::directory_iterator entry(base_directory, error);
    for (std::filesystem::directory_iterator end; !error && entry != end;
         entry.increment(error)) {
        std::error_code attribute_error;
        if (!entry->is_directory(attribute_error) ||
            !IsPicoConnectFolder(entry->path())) {
            continue;
        }
        std::filesystem::path logs = entry->path() / "logs";
        if (std::filesystem::is_directory(logs, attribute_error)) {
            directories.push_back(std::move(logs));
        }
    }
    return directories;
}

bool BatteryLogReader::ParseEventLine(const std::string& line,
                                      PicoBatterySnapshot& snapshot) {
    static constexpr std::string_view kEventName = "DeviceBatteryVolumesEvent";
    static constexpr std::string_view kArrayMarker =
        "\"device_battery_volume\":[";
    static constexpr std::string_view kCallbackMarker = "battery_info:";

    const FieldNames* fields = nullptr;
    std::size_t array_position = std::string::npos;
    if (std::size_t marker = line.find(kArrayMarker);
        marker != std::string::npos &&
        line.find(kEventName) != std::string::npos) {
        fields = &kEventFields;
        array_position = marker + kArrayMarker.size();
    } else if (std::size_t callback_marker = line.find(kCallbackMarker);
               callback_marker != std::string::npos) {
        fields = &kCallbackFields;
        array_position = line.find('[', callback_marker);
    }
    if (fields == nullptr || array_position == std::string::npos) {
        return false;
    }

    PicoBatterySnapshot parsed;
    if (!ParseTimestamp(line, parsed.timestamp)) {
        return false;
    }

    std::size_t position = array_position;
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
        const auto device_type = ExtractString(object, fields->device_type);
        const auto active = ExtractBool(object, "active");
        const auto percentage = ExtractInt(object, fields->percentage);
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
            const auto side = ExtractString(object, fields->side);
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
    snapshot = std::move(parsed);
    return true;
}

bool BatteryLogReader::Poll() {
    last_error_.clear();
    const auto now = std::chrono::steady_clock::now();
    if (now >= next_refresh_) {
        RefreshFiles();
        if (tails_.empty() && !base_directory_.empty()) {
            last_error_ = "no PICO Connect log folder with log files found under " +
                          base_directory_.string();
        }
    }

    const auto previous_timestamp =
        latest_ ? latest_->timestamp : std::chrono::system_clock::time_point{};
    for (auto& [path, tail] : tails_) {
        Follow(path, tail);
    }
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

const std::string& BatteryLogReader::last_error() const {
    return last_error_;
}

void BatteryLogReader::RefreshFiles() {
    next_refresh_ = std::chrono::steady_clock::now() + rescan_interval_;

    std::unordered_map<std::string, FileTail> tails;
    for (const auto& directory : DiscoverLogDirectories(base_directory_)) {
        std::error_code error;
        std::filesystem::directory_iterator entry(directory, error);
        for (std::filesystem::directory_iterator end; !error && entry != end;
             entry.increment(error)) {
            std::error_code attribute_error;
            if (!entry->is_regular_file(attribute_error) ||
                !EqualsIgnoreCase(entry->path().extension().string(), ".log")) {
                continue;
            }
            std::string key = entry->path().string();
            auto existing = tails_.find(key);
            if (existing != tails_.end()) {
                tails.emplace(std::move(key), std::move(existing->second));
            } else {
                tails.emplace(std::move(key), FileTail{});
            }
        }
    }
    tails_.swap(tails);
}

void BatteryLogReader::Follow(const std::filesystem::path& path,
                              FileTail& tail) {
    std::error_code error;
    const std::uintmax_t file_size = std::filesystem::file_size(path, error);
    if (error) {
        // It vanished between the listing and now; the next refresh drops it.
        return;
    }

    if (!tail.positioned) {
        // Quiet files are picked up from their end. A file that is being
        // written is opened kInitialTailBytes from its end (or from its start
        // when it is shorter) so that the latest event is seen right away.
        tail.offset = file_size;
        tail.pending.clear();
        std::error_code time_error;
        const auto last_write = std::filesystem::last_write_time(path, time_error);
        if (!time_error &&
            std::filesystem::file_time_type::clock::now() - last_write <=
                kRecentlyWritten) {
            tail.offset =
                file_size > kInitialTailBytes ? file_size - kInitialTailBytes : 0;
        }
        // Only a position strictly inside the file can split a line.
        tail.discard_partial_line = tail.offset != 0 && tail.offset != file_size;
        tail.positioned = true;
    } else if (file_size < tail.offset) {
        // The file was truncated or replaced.
        tail.offset = 0;
        tail.pending.clear();
        tail.discard_partial_line = false;
    }

    std::uintmax_t length = file_size - tail.offset;
    if (length == 0) {
        return;
    }
    if (length > kMaximumReadBytes) {
        tail.offset = file_size - kMaximumReadBytes;
        tail.pending.clear();
        tail.discard_partial_line = true;
        length = kMaximumReadBytes;
    }

    std::ifstream input(path, std::ios::binary);
    if (!input) {
        tail.positioned = false;
        return;
    }
    input.seekg(static_cast<std::streamoff>(tail.offset), std::ios::beg);
    std::string bytes(static_cast<std::size_t>(length), '\0');
    input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    const std::streamsize bytes_read = input.gcount();
    if (bytes_read <= 0) {
        tail.positioned = false;
        return;
    }

    tail.offset += static_cast<std::uintmax_t>(bytes_read);
    tail.pending.append(bytes, 0, static_cast<std::size_t>(bytes_read));
    if (tail.pending.size() > kMaximumPendingBytes) {
        tail.pending.erase(0, tail.pending.size() - kMaximumPendingBytes);
        tail.discard_partial_line = true;
    }
    ProcessCompleteLines(tail, path);
}

void BatteryLogReader::ProcessCompleteLines(FileTail& tail,
                                            const std::filesystem::path& path) {
    if (tail.discard_partial_line) {
        const std::size_t newline = tail.pending.find('\n');
        if (newline == std::string::npos) {
            return;
        }
        tail.pending.erase(0, newline + 1);
        tail.discard_partial_line = false;
    }

    std::size_t consumed = 0;
    while (true) {
        const std::size_t newline = tail.pending.find('\n', consumed);
        if (newline == std::string::npos) {
            break;
        }
        std::string line = tail.pending.substr(consumed, newline - consumed);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        PicoBatterySnapshot snapshot;
        if (ParseEventLine(line, snapshot)) {
            snapshot.source = path;
            // The file behind the current snapshot keeps winning in file
            // order, which survives clock adjustments. Any other file has to
            // bring a newer event, so replayed or rotated-out data never wins.
            if (!latest_ || latest_->source == path ||
                snapshot.timestamp >= latest_->timestamp) {
                latest_ = std::move(snapshot);
            }
        }
        consumed = newline + 1;
    }
    tail.pending.erase(0, consumed);
}
