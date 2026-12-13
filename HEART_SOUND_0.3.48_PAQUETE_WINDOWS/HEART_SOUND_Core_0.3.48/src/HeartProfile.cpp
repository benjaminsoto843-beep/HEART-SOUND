#include "HeartProfile.h"
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string_view>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace heart {
namespace {
constexpr std::array<float, kEqBands> kFrequencies{31.0F, 63.0F, 125.0F, 250.0F, 500.0F,
                                                    1000.0F, 2000.0F, 4000.0F, 8000.0F, 16000.0F};
bool parseFloat(const std::string& value, float& out) {
    try { std::size_t used = 0; const float parsed = std::stof(value, &used);
        if (used != value.size() || !std::isfinite(parsed)) return false;
        out = parsed; return true;
    } catch (...) { return false; }
}
bool parseDouble(const std::string& value, double& out) {
    try { std::size_t used = 0; const double parsed = std::stod(value, &used);
        if (used != value.size() || !std::isfinite(parsed)) return false;
        out = parsed; return true;
    } catch (...) { return false; }
}
bool parseBool(const std::string& value, bool& out) {
    if (value == "1") { out = true; return true; }
    if (value == "0") { out = false; return true; }
    return false;
}
}

AudioProfile::AudioProfile() noexcept {
    settings.directMode = false; // HEART Live starts with DSP active; Original Directo remains selectable.
    for (std::size_t i = 0; i < kEqBands; ++i) bands[i] = {kFrequencies[i], 0.0F, 1.0F, false};
}

bool AudioProfile::valid() const noexcept {
    if (name.empty() || name.size() > 64 || name.find_first_of("\r\n") != std::string::npos) return false;
    const auto& s = settings;
    if (!std::isfinite(s.sampleRate) || s.sampleRate < 8000.0 || s.sampleRate > 384000.0 ||
        !std::isfinite(s.preampDb) || s.preampDb < -24.0F || s.preampDb > 12.0F ||
        !std::isfinite(s.outputCeilingDb) || s.outputCeilingDb < -12.0F || s.outputCeilingDb > 0.0F ||
        !std::isfinite(s.limiterReleaseMs) || s.limiterReleaseMs < 10.0F || s.limiterReleaseMs > 1000.0F ||
        !std::isfinite(s.lookaheadMs) || s.lookaheadMs < 0.0F || s.lookaheadMs > 10.0F) return false;
    for (const auto& b : bands) {
        if (!std::isfinite(b.frequencyHz) || b.frequencyHz < 10.0F || b.frequencyHz > 192000.0F ||
            !std::isfinite(b.gainDb) || b.gainDb < -24.0F || b.gainDb > 12.0F ||
            !std::isfinite(b.q) || b.q < 0.1F || b.q > 10.0F) return false;
    }
    return true;
}

bool AudioProfile::apply(Engine& engine) const noexcept {
    if (!valid() || !engine.configure(settings)) return false;
    for (std::size_t i = 0; i < bands.size(); ++i) if (!engine.setBand(i, bands[i])) return false;
    return true;
}

bool AudioProfile::save(const std::filesystem::path& file, std::string& error) const {
    if (!valid() || file.empty()) { error = "Perfil inválido o ruta vacía."; return false; }
    std::error_code ec;
    const auto parent = file.parent_path();
    if (!parent.empty() && !std::filesystem::exists(parent, ec)) {
        error = "La carpeta de perfiles no existe."; return false;
    }
    auto temp = file; temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) { error = "No se pudo crear el archivo temporal del perfil."; return false; }
        out << "HEART_PROFILE " << kFormatVersion << '\n'
            << "name=" << name << '\n'
            << std::setprecision(std::numeric_limits<double>::max_digits10)
            << "sampleRate=" << settings.sampleRate << '\n'
            << std::setprecision(std::numeric_limits<float>::max_digits10)
            << "preampDb=" << settings.preampDb << '\n'
            << "outputCeilingDb=" << settings.outputCeilingDb << '\n'
            << "limiterReleaseMs=" << settings.limiterReleaseMs << '\n'
            << "lookaheadMs=" << settings.lookaheadMs << '\n'
            << "directMode=" << (settings.directMode ? 1 : 0) << '\n'
            << "limiterEnabled=" << (settings.limiterEnabled ? 1 : 0) << '\n';
        for (std::size_t i = 0; i < bands.size(); ++i)
            out << "band" << i << '=' << bands[i].frequencyHz << ',' << bands[i].gainDb << ','
                << bands[i].q << ',' << (bands[i].enabled ? 1 : 0) << '\n';
        out.flush();
        if (!out) { error = "Error al escribir el perfil."; out.close(); std::filesystem::remove(temp, ec); return false; }
    }
#ifdef _WIN32
    if (!MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        error = "No se pudo reemplazar el perfil anterior (error de Windows " + std::to_string(GetLastError()) + ").";
        std::filesystem::remove(temp, ec); return false;
    }
#else
    std::filesystem::rename(temp, file, ec);
    if (ec) { error = "No se pudo guardar el perfil: " + ec.message(); std::filesystem::remove(temp, ec); return false; }
#endif
    error.clear(); return true;
}

bool AudioProfile::load(const std::filesystem::path& file, AudioProfile& destination, std::string& error) {
    std::ifstream in(file, std::ios::binary);
    if (!in) { error = "No se pudo abrir el perfil."; return false; }
    AudioProfile candidate;
    std::string line;
    if (!std::getline(in, line) || line != "HEART_PROFILE 1") { error = "Formato o versión de perfil no compatible."; return false; }
    std::array<bool, 8 + kEqBands> seen{};
    bool gotName = false;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        const auto split = line.find('=');
        if (split == std::string::npos) { error = "Línea inválida en el perfil."; return false; }
        const auto key = line.substr(0, split), value = line.substr(split + 1);
        if (key == "name") { candidate.name = value; gotName = true; continue; }
        if (key == "sampleRate") { if (!parseDouble(value, candidate.settings.sampleRate) || seen[0]) goto invalid; seen[0] = true; continue; }
        if (key == "preampDb") { if (!parseFloat(value, candidate.settings.preampDb) || seen[1]) goto invalid; seen[1] = true; continue; }
        if (key == "outputCeilingDb") { if (!parseFloat(value, candidate.settings.outputCeilingDb) || seen[2]) goto invalid; seen[2] = true; continue; }
        if (key == "limiterReleaseMs") { if (!parseFloat(value, candidate.settings.limiterReleaseMs) || seen[3]) goto invalid; seen[3] = true; continue; }
        if (key == "lookaheadMs") { if (!parseFloat(value, candidate.settings.lookaheadMs) || seen[4]) goto invalid; seen[4] = true; continue; }
        if (key == "directMode") { if (!parseBool(value, candidate.settings.directMode) || seen[5]) goto invalid; seen[5] = true; continue; }
        if (key == "limiterEnabled") { if (!parseBool(value, candidate.settings.limiterEnabled) || seen[6]) goto invalid; seen[6] = true; continue; }
        if (key.rfind("band", 0) == 0) {
            std::size_t index = 0;
            try { const auto suffix = key.substr(4); std::size_t used = 0; index = std::stoul(suffix, &used); if (used != suffix.size()) goto invalid; }
            catch (...) { goto invalid; }
            if (index >= kEqBands || seen[8 + index]) goto invalid;
            std::istringstream values(value); std::string f, g, q, enabled, extra;
            if (!std::getline(values, f, ',') || !std::getline(values, g, ',') ||
                !std::getline(values, q, ',') || !std::getline(values, enabled, ',') || std::getline(values, extra, ',') ||
                !parseFloat(f, candidate.bands[index].frequencyHz) || !parseFloat(g, candidate.bands[index].gainDb) ||
                !parseFloat(q, candidate.bands[index].q) || !parseBool(enabled, candidate.bands[index].enabled)) goto invalid;
            seen[8 + index] = true; continue;
        }
        error = "El perfil contiene un campo desconocido."; return false;
    }
    if (!gotName || !seen[0] || !seen[1] || !seen[2] || !seen[3] || !seen[4] || !seen[5] || !seen[6]) goto invalid;
    for (std::size_t i = 0; i < kEqBands; ++i) if (!seen[8 + i]) goto invalid;
    if (!candidate.valid()) goto invalid;
    destination = candidate; error.clear(); return true;
invalid:
    error = "El perfil está incompleto, duplicado o contiene valores fuera de rango."; return false;
}
}
