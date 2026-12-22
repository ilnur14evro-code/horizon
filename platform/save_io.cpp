#include "save.hpp"
#include <cstdio>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace horizon::app::save_io {

bool writeFile(const std::filesystem::path& path, std::span<const std::uint8_t> data) {
#ifdef _WIN32
    const auto file = CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool success = data.size() <= MAXDWORD &&
        WriteFile(file,data.data(),static_cast<DWORD>(data.size()),&written,nullptr) &&
        written == data.size() && FlushFileBuffers(file);
    const bool closed = CloseHandle(file) != 0;
    return success && closed;
#else
    const int file = open(path.c_str(),O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);
    if (file < 0) return false;
    while (!data.empty()) {
        const auto count = write(file,data.data(),data.size());
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        data = data.subspan(static_cast<std::size_t>(count));
    }
    int flushed = -1;
    if (data.empty()) {
        do { flushed = fsync(file); } while (flushed < 0 && errno == EINTR);
    }
    const bool closed = close(file) == 0;
    return flushed == 0 && closed;
#endif
}

bool replaceFile(const std::filesystem::path& source,const std::filesystem::path& destination) {
#ifdef _WIN32
    return MoveFileExW(source.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH) != 0;
#else
    const auto parent = destination.parent_path().empty() ? std::filesystem::path(".") : destination.parent_path();
    const int directory = open(parent.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if (directory < 0) return false;
    const bool replaced = rename(source.c_str(),destination.c_str()) == 0;
    int flushed = -1;
    if (replaced) {
        do { flushed = fsync(directory); } while (flushed < 0 && errno == EINTR);
    }
    const bool closed = close(directory) == 0;
    return replaced && flushed == 0 && closed;
#endif
}

} // namespace horizon::app::save_io
