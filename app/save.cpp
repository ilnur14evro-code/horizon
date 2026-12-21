#include "save.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <utility>

namespace horizon::app {
namespace {

constexpr std::array<std::uint8_t,4> magic{'H','Z','N','P'};
constexpr std::uint32_t schema = 1;
constexpr std::size_t limit = 64*1024;
constexpr std::size_t row = 28;

std::uint32_t checksum(std::span<const std::uint8_t> bytes) {
    std::uint32_t crc = 0xffffffffu;
    for (const auto byte : bytes) {
        crc ^= byte;
        for (int bit=0;bit<8;++bit) {
            crc = (crc>>1) ^ ((crc&1u)?0xedb88320u:0);
        }
    }
    return ~crc;
}

void word(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned shift=0;shift<32;shift+=8) out.push_back(static_cast<std::uint8_t>(value>>shift));
}

std::uint32_t take(std::span<const std::uint8_t>& bytes) {
    std::uint32_t value = 0;
    for (unsigned i=0;i<4;++i) value |= static_cast<std::uint32_t>(bytes[i])<<(8*i);
    bytes = bytes.subspan(4);
    return value;
}

struct File {
    LoadError status;
    std::vector<std::uint8_t> data;
};

File read(const std::filesystem::path& path) {
    if (path.empty()) return {LoadError::io,{}};
    std::error_code ec;
    const auto size = std::filesystem::file_size(path,ec);
    if (ec == std::errc::no_such_file_or_directory) return {LoadError::missing,{}};
    if (ec) return {LoadError::io,{}};
    if (size > limit) return {LoadError::corrupt,{}};
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    std::ifstream in(path,std::ios::binary);
    if (!in) return {LoadError::io,{}};
    if (!data.empty() && !in.read(reinterpret_cast<char*>(data.data()),static_cast<std::streamsize>(data.size())))
        return {LoadError::io,{}};
    if (in.peek() != std::char_traits<char>::eof()) return {LoadError::corrupt,{}};
    return {LoadError::none,std::move(data)};
}

std::filesystem::path suffixed(std::filesystem::path path,const char* suffix) {
    path += suffix;
    return path;
}

} // namespace

std::vector<std::uint8_t> encodeProfile(const Profile& p) {
    std::vector<std::uint8_t> out(magic.begin(),magic.end());
    out.reserve(36+row*p.inventory.items().size());
    word(out,schema);
    word(out,static_cast<std::uint32_t>(p.inventory.revision()));
    word(out,static_cast<std::uint32_t>(p.inventory.revision()>>32));
    word(out,p.inventory.nextId());
    word(out,static_cast<unsigned>(p.settings.interfacePercent));
    word(out,static_cast<unsigned>(p.settings.textPercent));
    word(out,p.settings.reducedMotion?1u:0u);
    word(out,static_cast<std::uint32_t>(p.inventory.items().size()));
    for (const auto& item : p.inventory.items()) {
        word(out,item.id);
        word(out,static_cast<std::uint32_t>(item.type));
        word(out,item.position.grid);
        word(out,static_cast<std::uint32_t>(item.position.x));
        word(out,static_cast<std::uint32_t>(item.position.y));
        word(out,item.quantity);
        word(out,(item.position.rotated?1u:0u)|(item.pinned?2u:0u)|(item.favorite?4u:0u));
    }
    word(out,checksum(out));
    return out;
}

std::optional<Profile> decodeProfile(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < 40 || bytes.size() > limit || !std::equal(magic.begin(),magic.end(),bytes.begin())) return std::nullopt;
    auto hash = bytes.last(4);
    bytes = bytes.first(bytes.size()-4);
    if (take(hash) != checksum(bytes)) return std::nullopt;
    bytes = bytes.subspan(4);
    if (take(bytes) != schema) return std::nullopt;
    const Revision low = take(bytes);
    const Revision high = take(bytes);
    const Revision revision = low | (high<<32);
    const ItemId next = take(bytes);
    const std::uint32_t ui = take(bytes);
    const std::uint32_t text = take(bytes);
    const std::uint32_t flags = take(bytes);
    const unsigned count = take(bytes);
    if (ui>200 || text>200 || flags>1 || count>Inventory::maxItems ||
        bytes.size()!=static_cast<std::size_t>(count)*row) return std::nullopt;
    const Settings settings{static_cast<int>(ui),static_cast<int>(text),flags!=0};
    if (!SettingsSession::valid(settings)) return std::nullopt;

    std::vector<Item> items;
    items.reserve(count);
    for (unsigned i=0;i<count;++i) {
        const ItemId id = take(bytes);
        const auto code = take(bytes);
        const GridId grid = take(bytes);
        const auto x = take(bytes), y = take(bytes), amount = take(bytes), bits = take(bytes);
        if (code > static_cast<unsigned>(ItemTypeId::secure) || x > 10000 || y > 10000 || bits > 7)
            return std::nullopt;
        items.push_back({id,static_cast<ItemTypeId>(code),{grid,static_cast<int>(x),static_cast<int>(y),
                         (bits&1)!=0},amount,(bits&2)!=0,(bits&4)!=0});
    }
    auto inventory = Inventory::restore(items,revision,next);
    if (!inventory) return std::nullopt;
    return Profile{std::move(*inventory),settings};
}

SaveStore::SaveStore(std::filesystem::path main)
    : main_(std::move(main)), backup_(suffixed(main_,".bak")), temporary_(suffixed(main_,".tmp")),
      backupTemporary_(suffixed(main_,".bak.tmp")) {}

LoadedProfile SaveStore::load() const {
    const auto primary = read(main_);
    if (primary.status == LoadError::none) {
        if (auto profile = decodeProfile(primary.data)) return {LoadError::none,std::move(profile)};
    }
    if (main_.empty()) return {LoadError::io,{}};
    const auto backup = read(backup_);
    if (backup.status == LoadError::none) {
        if (auto profile = decodeProfile(backup.data)) return {LoadError::recovered,std::move(profile)};
    }
    if (primary.status == LoadError::missing && backup.status == LoadError::missing) return {LoadError::missing,{}};
    if (primary.status == LoadError::io || backup.status == LoadError::io) return {LoadError::io,{}};
    return {LoadError::corrupt,{}};
}

bool SaveStore::write(const Profile& profile) const {
    if (main_.empty()) return false;
    const auto bytes = encodeProfile(profile);
    if (!decodeProfile(bytes)) return false;
    std::error_code ec;
    const auto parent = main_.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent,ec);
        if (ec) return false;
    }
    const auto primary = read(main_);
    if (primary.status == LoadError::io) return false;
    if (primary.status == LoadError::none && decodeProfile(primary.data)) {
        if (primary.data == bytes) return true;
        if (!save_io::writeFile(backupTemporary_,primary.data) || !save_io::replaceFile(backupTemporary_,backup_))
            return false;
    } else if (primary.status != LoadError::missing) {
        const auto recovery = read(backup_);
        if (recovery.status != LoadError::none || !decodeProfile(recovery.data)) return false;
    } else {
        const auto recovery = read(backup_);
        if (recovery.status != LoadError::missing && (recovery.status != LoadError::none || !decodeProfile(recovery.data)))
            return false;
    }
    return save_io::writeFile(temporary_,bytes) && save_io::replaceFile(temporary_,main_);
}

} // namespace horizon::app
