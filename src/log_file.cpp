#include "steam_tunnel/log_file.hpp"
#include "steam_tunnel/session_nonce.hpp"

#include <Windows.h>
#include <spdlog/sinks/base_sink.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <limits>
#include <mutex>
#include <share.h>
#include <utility>

namespace steam_tunnel {
namespace {
struct FileHandle {
    HANDLE value{INVALID_HANDLE_VALUE};
    ~FileHandle() {
        if (value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
    FileHandle() = default;
    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;
};

std::string file_identity(HANDLE file) {
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file, &info) ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        throw LogError("log_unavailable");
    return std::to_string(info.dwVolumeSerialNumber) + "." + std::to_string(info.nFileIndexHigh) +
           "." + std::to_string(info.nFileIndexLow);
}

class FileSink final : public spdlog::sinks::base_sink<std::mutex> {
  public:
    explicit FileSink(std::filesystem::path path) : path_{std::move(path)} {
        file_ = _wfsopen(path_.c_str(), L"ab", _SH_DENYNO);
        if (!file_)
            throw LogError("log_unavailable");
    }
    ~FileSink() override { std::fclose(file_); }
    LogSnapshot snapshot() {
        std::scoped_lock lock{mutex_};
        flush_();
        // Hold the writer's lock until both the file identity and committed length are captured.
        return LogSnapshot{path_};
    }

  private:
    void sink_it_(const spdlog::details::log_msg& message) override {
        spdlog::memory_buf_t formatted;
        formatter_->format(message, formatted);
        if (std::fwrite(formatted.data(), 1, formatted.size(), file_) != formatted.size())
            throw LogError("log_write_failed");
    }
    void flush_() override {
        if (std::fflush(file_) != 0)
            throw LogError("log_write_failed");
    }
    std::filesystem::path path_;
    std::FILE* file_{};
};
} // namespace

class LogSnapshot::Impl final {
  public:
    explicit Impl(const std::filesystem::path& source) : path{std::filesystem::absolute(source)} {
        file.value = CreateFileW(path.c_str(), GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file.value == INVALID_HANDLE_VALUE)
            throw LogError("log_unavailable");
        identity = file_identity(file.value);
        LARGE_INTEGER length{};
        if (!GetFileSizeEx(file.value, &length) || length.QuadPart < 0)
            throw LogError("log_read_failed");
        size = static_cast<std::uint64_t>(length.QuadPart);
    }
    FileHandle file;
    std::filesystem::path path;
    std::uint64_t size{};
    std::string identity;
    std::mutex mutex;
};

LogSnapshot::LogSnapshot(const std::filesystem::path& path) : impl_{std::make_shared<Impl>(path)} {}
std::uint64_t LogSnapshot::size() const noexcept { return impl_->size; }
const std::string& LogSnapshot::identity() const noexcept { return impl_->identity; }
std::string LogSnapshot::filename() const {
    const auto value = impl_->path.filename().u8string();
    return std::string(value.begin(), value.end());
}
std::string LogSnapshot::read(std::uint64_t offset, std::size_t count) const {
    if (offset > size())
        throw LogError("log_read_failed");
    count = static_cast<std::size_t>(std::min<std::uint64_t>(count, size() - offset));
    std::string result(count, '\0');
    std::scoped_lock lock{impl_->mutex};
    LARGE_INTEGER position{};
    position.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFilePointerEx(impl_->file.value, position, nullptr, FILE_BEGIN))
        throw LogError("log_read_failed");
    std::size_t total{};
    while (total < count) {
        DWORD received{};
        const DWORD requested = static_cast<DWORD>(std::min<std::size_t>(count - total, 65536U));
        if (!ReadFile(impl_->file.value, result.data() + total, requested, &received, nullptr) ||
            received == 0)
            throw LogError("log_read_failed");
        total += received;
    }
    return result;
}
std::string LogSnapshot::read_all() const {
    if (size() > std::string{}.max_size())
        throw LogError("log_copy_failed");
    return read(0, static_cast<std::size_t>(size()));
}
void LogSnapshot::save(const std::filesystem::path& destination, const std::stop_token stop) const {
    FileHandle existing;
    existing.value = CreateFileW(destination.c_str(), FILE_READ_ATTRIBUTES,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if ((existing.value != INVALID_HANDLE_VALUE && file_identity(existing.value) == identity()) ||
        _wcsicmp(std::filesystem::absolute(destination).lexically_normal().c_str(),
                 impl_->path.lexically_normal().c_str()) == 0)
        throw LogError("log_source_destination");
    if (existing.value != INVALID_HANDLE_VALUE) {
        // A metadata handle can prevent Windows from replacing the destination entry.
        CloseHandle(existing.value);
        existing.value = INVALID_HANDLE_VALUE;
    }
    auto temporary = destination;
    temporary += ".tmp." + encode_session_nonce(generate_session_nonce());
    FileHandle output;
    output.value = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
    if (output.value == INVALID_HANDLE_VALUE)
        throw LogError("log_write_failed");
    try {
        for (std::uint64_t offset = 0; offset < size();) {
            if (stop.stop_requested())
                throw LogError("log_cancelled");
            const auto chunk = read(offset, 65536U);
            DWORD written{};
            if (!WriteFile(output.value, chunk.data(), static_cast<DWORD>(chunk.size()), &written,
                           nullptr) ||
                written != chunk.size())
                throw LogError("log_write_failed");
            offset += chunk.size();
        }
        if (stop.stop_requested())
            throw LogError("log_cancelled");
        if (!FlushFileBuffers(output.value))
            throw LogError("log_write_failed");
        const bool closed = CloseHandle(output.value) != FALSE;
        output.value = INVALID_HANDLE_VALUE;
        if (!closed || !MoveFileExW(temporary.c_str(), destination.c_str(),
                                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw LogError("log_write_failed");
    } catch (...) {
        if (output.value != INVALID_HANDLE_VALUE) {
            CloseHandle(output.value);
            output.value = INVALID_HANDLE_VALUE;
        }
        DeleteFileW(temporary.c_str());
        throw;
    }
}

class LogFile::Impl final {
  public:
    explicit Impl(const std::filesystem::path& path) : sink{std::make_shared<FileSink>(path)} {}
    std::shared_ptr<FileSink> sink;
    std::mutex mutex;
    std::string identity;
    std::uint64_t last_size{};
    std::uint64_t generation{};
};
LogFile::LogFile(const std::filesystem::path& path) : impl_{std::make_shared<Impl>(path)} {}
spdlog::sink_ptr LogFile::sink() const { return impl_->sink; }
LogSnapshot LogFile::snapshot() const { return impl_->sink->snapshot(); }
LogChunk LogFile::read(const std::string_view cursor) const {
    if (cursor.size() > 128 || cursor.find_first_not_of("0123456789.:") != std::string_view::npos)
        throw LogError("invalid_log_cursor");
    std::scoped_lock lock{impl_->mutex};
    const auto file = snapshot();
    if (impl_->identity != file.identity() || file.size() < impl_->last_size)
        ++impl_->generation;
    impl_->identity = file.identity();
    impl_->last_size = file.size();
    const auto prefix = impl_->identity + "." + std::to_string(impl_->generation);
    constexpr std::uint64_t limit = 256U * 1024U;
    auto offset = file.size() > limit ? file.size() - limit : 0;
    bool reset = true;
    if (!cursor.empty()) {
        const auto split = cursor.rfind(':');
        if (split == std::string_view::npos)
            throw LogError("invalid_log_cursor");
        std::uint64_t requested{};
        const auto [end, error] =
            std::from_chars(cursor.data() + split + 1, cursor.data() + cursor.size(), requested);
        if (error != std::errc{} || end != cursor.data() + cursor.size())
            throw LogError("invalid_log_cursor");
        if (cursor.substr(0, split) == prefix && requested <= file.size()) {
            offset = requested;
            reset = false;
        }
    }
    bool truncated = reset && offset > 0;
    if (file.size() - offset > 1024U * 1024U) {
        offset = file.size() - limit;
        reset = truncated = true;
    }
    auto text = file.read(offset, static_cast<std::size_t>(limit));
    if (reset) {
        std::size_t skip{};
        while (skip < text.size() && (static_cast<unsigned char>(text[skip]) & 0xc0U) == 0x80U)
            ++skip;
        text.erase(0, skip);
        offset += skip;
    }
    if (!text.empty() && offset + text.size() < file.size()) {
        auto lead = text.size() - 1;
        while (lead > 0 && (static_cast<unsigned char>(text[lead]) & 0xc0U) == 0x80U)
            --lead;
        const auto byte = static_cast<unsigned char>(text[lead]);
        const auto needed = byte >= 0xf0U ? 4U : byte >= 0xe0U ? 3U : byte >= 0xc0U ? 2U : 1U;
        if (text.size() - lead < needed)
            text.resize(lead);
    }
    return {file.filename(), text, prefix + ":" + std::to_string(offset + text.size()), reset,
            truncated};
}
} // namespace steam_tunnel
