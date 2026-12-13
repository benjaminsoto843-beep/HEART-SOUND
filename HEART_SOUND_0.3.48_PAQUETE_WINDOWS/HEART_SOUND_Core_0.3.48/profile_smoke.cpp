#include "HeartProfile.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>

int main() {
    const auto root = std::filesystem::temp_directory_path() / "heart_sound_profile_smoke";
    std::error_code ec; std::filesystem::create_directories(root, ec);
    if (ec) return 1;
    const auto file = root / "heart-live.hsp";
    heart::AudioProfile source;
    source.name = "HEART Live";
    source.settings.preampDb = -2.5F;
    source.settings.outputCeilingDb = -1.5F;
    source.settings.limiterEnabled = true;
    source.bands[2] = {125.0F, 2.0F, 0.9F, true};
    std::string error;
    if (!source.save(file, error)) { std::cerr << error << '\n'; return 2; }
    heart::AudioProfile loaded;
    if (!heart::AudioProfile::load(file, loaded, error)) { std::cerr << error << '\n'; return 3; }
    if (loaded.name != source.name || loaded.settings.directMode ||
        std::abs(loaded.settings.preampDb - source.settings.preampDb) > 0.0001F ||
        !loaded.bands[2].enabled || std::abs(loaded.bands[2].gainDb - 2.0F) > 0.0001F) return 4;
    heart::Engine engine;
    if (!loaded.apply(engine)) return 5;
    // A malformed file must fail without partially overwriting the caller's profile.
    { std::ofstream bad(file, std::ios::trunc); bad << "HEART_PROFILE 99\n"; }
    const auto before = loaded.name;
    if (heart::AudioProfile::load(file, loaded, error) || loaded.name != before) return 6;
    std::filesystem::remove_all(root, ec);
    std::cout << "HEART profile save/load/apply and invalid-file protection passed\n";
    return 0;
}
