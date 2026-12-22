#pragma once

#include "inventory.hpp"
#include "settings.hpp"

#include <filesystem>
#include <span>
#include <vector>

namespace horizon::app {

struct Profile {
    Inventory inventory;
    Settings settings;
};

enum class LoadError { none, missing, recovered, corrupt, io };
struct LoadedProfile {
    LoadError status;
    std::optional<Profile> profile;
};

std::vector<std::uint8_t> encodeProfile(const Profile& profile);
std::optional<Profile> decodeProfile(std::span<const std::uint8_t> contents);

class SaveStore {
public:
    explicit SaveStore(std::filesystem::path main);
    LoadedProfile load() const;
    bool write(const Profile& profile) const;

private:
    std::filesystem::path main_;
    std::filesystem::path backup_;
    std::filesystem::path temporary_;
    std::filesystem::path backupTemporary_;
};

namespace save_io {
bool writeFile(const std::filesystem::path& path, std::span<const std::uint8_t> data);
bool replaceFile(const std::filesystem::path& source, const std::filesystem::path& destination);
} // namespace save_io

} // namespace horizon::app
