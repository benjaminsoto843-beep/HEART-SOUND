#include "HeartLibrary.h"
#include "HeartDecoder.h"
#include <algorithm>
#include <cctype>
#include <system_error>

namespace heart {
namespace {
std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}
}
AudioFormat MusicLibrary::detectFormat(const std::string& ext) noexcept {
    if (ext == ".wav" || ext == ".wave") return AudioFormat::Wav;
    if (ext == ".mp3") return AudioFormat::Mp3;
    if (ext == ".flac") return AudioFormat::Flac;
    if (ext == ".aac") return AudioFormat::Aac;
    if (ext == ".m4a") return AudioFormat::M4a;
    if (ext == ".ogg") return AudioFormat::Ogg;
    if (ext == ".opus") return AudioFormat::Opus;
    return AudioFormat::Unknown;
}
bool MusicLibrary::containsPath(const std::filesystem::path& path) const {
    std::error_code ec;
    const auto candidate = std::filesystem::weakly_canonical(path, ec);
    if (ec) return false;
    for (const auto& track : tracks_) {
        std::error_code compareError;
        const auto existing = std::filesystem::weakly_canonical(track.path, compareError);
        if (!compareError && existing == candidate) return true;
    }
    return false;
}
bool MusicLibrary::addFile(const std::filesystem::path& file, ScanReport* report) {
    ScanReport local;
    ScanReport& result = report ? *report : local;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec) || ec) { ++result.skipped; return false; }
    const auto ext = lower(file.extension().string());
    const auto format = detectFormat(ext);
    if (format == AudioFormat::Unknown) { ++result.skipped; return false; }
    if (containsPath(file)) { ++result.skipped; return false; }
    const auto bytes = std::filesystem::file_size(file, ec);
    if (ec) { ++result.errors; return false; }
    LibraryTrack track;
    track.id = nextId_++;
    if (nextId_ == 0) nextId_ = 1;
    track.path = file;
    track.title = file.stem().string();
    track.extension = ext;
    track.fileSize = bytes;
    track.format = format;
    // Only formats with an implemented decoder are advertised as playable.
    track.decoderAvailable = format == AudioFormat::Wav;
    if (format == AudioFormat::Mp3 || format == AudioFormat::Flac) {
        AudioDecoder probe;
        std::string decodeError;
        track.decoderAvailable = probe.open(track.path.string(), decodeError);
    }
    tracks_.push_back(std::move(track));
    std::sort(tracks_.begin(), tracks_.end(), [](const LibraryTrack& a, const LibraryTrack& b) {
        if (a.title != b.title) return a.title < b.title;
        return a.path.generic_string() < b.path.generic_string();
    });
    ++result.added;
    return true;
}

ScanReport MusicLibrary::scanDirectory(const std::filesystem::path& root, bool recursive) {
    ScanReport report;
    std::error_code ec;
    if (!std::filesystem::exists(root, ec) || ec || !std::filesystem::is_directory(root, ec) || ec) {
        report.errors = 1;
        return report;
    }
    auto addEntry = [&](const std::filesystem::directory_entry& entry) {
        std::error_code itemError;
        if (entry.is_symlink(itemError) && !itemError) { ++report.skipped; return; }
        addFile(entry.path(), &report);
    };
    if (recursive) {
        std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec), end;
        if (ec) { ++report.errors; ec.clear(); }
        while (it != end) {
            addEntry(*it);
            it.increment(ec);
            if (ec) { ++report.errors; ec.clear(); }
        }
    } else {
        std::filesystem::directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec), end;
        if (ec) { ++report.errors; return report; }
        while (it != end) {
            addEntry(*it);
            it.increment(ec);
            if (ec) { ++report.errors; ec.clear(); }
        }
    }
    return report;
}
void MusicLibrary::clear() noexcept { tracks_.clear(); nextId_ = 1; }
const LibraryTrack* MusicLibrary::at(std::size_t index) const noexcept {
    return index < tracks_.size() ? &tracks_[index] : nullptr;
}
const LibraryTrack* MusicLibrary::find(std::uint32_t id) const noexcept {
    const auto it = std::find_if(tracks_.begin(), tracks_.end(), [id](const LibraryTrack& t) { return t.id == id; });
    return it == tracks_.end() ? nullptr : &*it;
}
std::vector<const LibraryTrack*> MusicLibrary::search(std::string_view query) const {
    std::vector<const LibraryTrack*> matches;
    std::string needle = lower(std::string(query));
    if (needle.empty()) {
        matches.reserve(tracks_.size());
        for (const auto& track : tracks_) matches.push_back(&track);
        return matches;
    }
    for (const auto& track : tracks_) {
        const std::string title = lower(track.title);
        const std::string path = lower(track.path.string());
        const std::string extension = lower(track.extension);
        if (title.find(needle) != std::string::npos ||
            path.find(needle) != std::string::npos ||
            extension.find(needle) != std::string::npos) {
            matches.push_back(&track);
        }
    }
    return matches;
}
std::size_t MusicLibrary::removeMissingFiles() {
    const auto oldSize = tracks_.size();
    tracks_.erase(std::remove_if(tracks_.begin(), tracks_.end(), [](const LibraryTrack& track) {
        std::error_code ec;
        const bool exists = std::filesystem::exists(track.path, ec);
        if (ec || !exists) return true;
        const bool regular = std::filesystem::is_regular_file(track.path, ec);
        return ec || !regular;
    }), tracks_.end());
    return oldSize - tracks_.size();
}

bool LibraryPlaylist::loadAll(const MusicLibrary& library) {
    if (library.size() > PlayerQueue::kCapacity) return false;
    std::vector<std::uint32_t> ids;
    ids.reserve(library.size());
    for (const auto& track : library.tracks()) ids.push_back(track.id);
    return queue_.load(ids.data(), ids.size());
}

bool LibraryPlaylist::loadSearch(const MusicLibrary& library, std::string_view query) {
    const auto matches = library.search(query);
    if (matches.size() > PlayerQueue::kCapacity) return false;
    std::vector<std::uint32_t> ids;
    ids.reserve(matches.size());
    for (const auto* track : matches) if (track) ids.push_back(track->id);
    return queue_.load(ids.data(), ids.size());
}

bool LibraryPlaylist::select(const MusicLibrary& library, std::size_t index) noexcept {
    if (index >= queue_.size() || !queue_.select(index)) return false;
    return currentTrack(library) != nullptr;
}

bool LibraryPlaylist::selectTrack(const MusicLibrary& library, std::uint32_t trackId) noexcept {
    if (!library.find(trackId)) return false;
    for (std::size_t i = 0; i < queue_.size(); ++i) {
        if (queue_.idAt(i) == trackId) return queue_.select(i);
    }
    return false;
}

bool LibraryPlaylist::appendTrack(const MusicLibrary& library, std::uint32_t trackId) noexcept {
    return library.find(trackId) != nullptr && queue_.append(trackId);
}

bool LibraryPlaylist::removeAt(std::size_t index) noexcept {
    return queue_.remove(index);
}

const LibraryTrack* LibraryPlaylist::currentTrack(const MusicLibrary& library) const noexcept {
    std::uint32_t id{};
    return queue_.current(id) ? library.find(id) : nullptr;
}

const LibraryTrack* LibraryPlaylist::resolve(const MusicLibrary& library, bool forward) noexcept {
    std::uint32_t id{};
    const bool moved = forward ? queue_.next(id) : queue_.previous(id);
    return moved ? library.find(id) : nullptr;
}

const LibraryTrack* LibraryPlaylist::nextTrack(const MusicLibrary& library) noexcept {
    return resolve(library, true);
}
const LibraryTrack* LibraryPlaylist::previousTrack(const MusicLibrary& library) noexcept {
    return resolve(library, false);
}

}
