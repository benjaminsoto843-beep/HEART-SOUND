#include "HeartPlaylistFile.h"
#include "HeartLibrary.h"
#include <fstream>
#include <system_error>
#include <vector>

namespace heart {
namespace {
std::string pathUtf8(const std::filesystem::path& path) {
    const auto value = path.generic_u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}
std::filesystem::path pathFromUtf8(const std::string& value) {
    std::u8string encoded;
    encoded.reserve(value.size());
    for (const unsigned char ch : value) encoded.push_back(static_cast<char8_t>(ch));
    return std::filesystem::path(encoded);
}
std::string trim(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}
}

bool PlaylistFile::saveM3U8(const std::filesystem::path& destination,
                            const MusicLibrary& library,
                            const LibraryPlaylist& playlist,
                            std::string& error) {
    if (destination.empty()) { error = "La ruta de destino está vacía."; return false; }
    std::error_code ec;
    const auto parent = destination.has_parent_path() ? destination.parent_path() : std::filesystem::current_path(ec);
    if (ec || !std::filesystem::exists(parent, ec) || ec || !std::filesystem::is_directory(parent, ec) || ec) {
        error = "La carpeta de destino no existe o no está disponible."; return false;
    }
    std::ofstream out(destination, std::ios::binary | std::ios::trunc);
    if (!out) { error = "No se pudo crear el archivo de lista."; return false; }
    out << "#EXTM3U\r\n";
    const auto base = std::filesystem::absolute(destination, ec).parent_path();
    if (ec) { error = "No se pudo resolver la carpeta de destino."; return false; }
    for (std::size_t i = 0; i < playlist.size(); ++i) {
        const auto* track = library.find(playlist.queue().idAt(i));
        if (!track) continue;
        const auto relative = std::filesystem::relative(track->path, base, ec);
        const auto& path = ec ? track->path : relative;
        ec.clear();
        out << "#EXTINF:-1," << track->title << "\r\n";
        out << pathUtf8(path) << "\r\n";
        if (!out) { error = "Error al escribir la lista de reproducción."; return false; }
    }
    out.flush();
    if (!out) { error = "No se pudo completar el guardado de la lista."; return false; }
    error.clear(); return true;
}

bool PlaylistFile::loadM3U8(const std::filesystem::path& source,
                            MusicLibrary& library,
                            LibraryPlaylist& playlist,
                            PlaylistFileReport& report,
                            std::string& error) {
    report = {};
    std::ifstream in(source, std::ios::binary);
    if (!in) { error = "No se pudo abrir la lista de reproducción."; return false; }
    std::vector<std::uint32_t> ids;
    std::string line;
    std::error_code absoluteError;
    const auto absoluteSource = std::filesystem::absolute(source, absoluteError);
    if (absoluteError) { error = "No se pudo resolver la ubicación de la lista."; return false; }
    const auto base = absoluteSource.parent_path();
    while (std::getline(in, line)) {
        line = trim(std::move(line));
        if (line.empty()) continue;
        if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
            line.erase(0, 3);
            line = trim(std::move(line));
            if (line.empty()) continue;
        }
        if (line.front() == '#') continue;
        std::filesystem::path item = pathFromUtf8(line);
        if (item.is_relative()) item = base / item;
        std::error_code ec;
        item = std::filesystem::weakly_canonical(item, ec);
        if (ec || !std::filesystem::exists(item, ec) || ec || !std::filesystem::is_regular_file(item, ec) || ec) {
            ++report.missing; continue;
        }
        library.addFile(item);
        const auto* found = [&]() -> const LibraryTrack* {
            for (const auto& track : library.tracks()) {
                std::error_code compareError;
                if (std::filesystem::equivalent(track.path, item, compareError) && !compareError) return &track;
            }
            return nullptr;
        }();
        if (!found) { ++report.skipped; continue; }
        if (ids.size() >= PlayerQueue::kCapacity) { ++report.skipped; continue; }
        ids.push_back(found->id);
        ++report.loaded;
    }
    if (in.bad()) { error = "Error de lectura en la lista de reproducción."; return false; }
    if (!playlist.loadTrackIds(ids.data(), ids.size())) { error = "No se pudo cargar la lista (capacidad excedida)."; return false; }
    error.clear(); return true;
}
}
