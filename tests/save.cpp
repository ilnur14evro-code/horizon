#include "save.hpp"

#include <chrono>
#include <cstdlib>
#include <fstream>

namespace {

void require(bool ok) {
    if (!ok) std::abort();
}

} // namespace

int main() {
    using namespace horizon::app;
    Profile sample{Inventory::sample(),Settings{125,150,true}};
    auto binary = encodeProfile(sample);
    const auto decoded = decodeProfile(binary);
    require(decoded && decoded->settings == sample.settings);
    require(decoded->inventory.items().size() == sample.inventory.items().size());
    require(decoded->inventory.get(4)->position == sample.inventory.get(4)->position);
    binary.back() ^= 1;
    require(!decodeProfile(binary));
    require(!decodeProfile(std::span<const std::uint8_t>(binary).first(16)));

    auto path = std::filesystem::temp_directory_path();
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    path /= "horizon-save-test-" + std::to_string(nonce);
    require(std::filesystem::create_directory(path));
    const auto file = path / "profile.hzn";
    const SaveStore store(file);
    require(store.load().status == LoadError::missing);
    require(store.write(sample));
    require(store.load().status == LoadError::none);
    const auto old = sample.settings;
    sample.settings = Settings{200,100,false};
    require(store.write(sample));
    require(store.load().profile->settings == sample.settings);
    {
        std::ofstream corrupt(file,std::ios::binary|std::ios::trunc);
        corrupt << "broken";
    }
    const auto recovered = store.load();
    require(recovered.status == LoadError::recovered && recovered.profile && recovered.profile->settings == old);
    require(store.write(*recovered.profile));
    require(store.load().status == LoadError::none);
    require(std::filesystem::remove(file));
    require(std::filesystem::remove(path / "profile.hzn.bak"));
    require(std::filesystem::remove(path));
}
