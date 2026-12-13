#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <string>
#include <filesystem>
#include <algorithm>
#include <cwchar>
#include <system_error>
#include <vector>
#include <memory>
#include <string>
#include "HeartPlaylistPlaybackController.h"
#include "HeartLibrary.h"
#include "HeartPlaybackSession.h"
#include "HeartDsp.h"
#include "HeartProfile.h"

namespace {
constexpr int ID_OPEN = 1001;
constexpr int ID_PLAY = 1002;
constexpr int ID_PAUSE = 1003;
constexpr int ID_STOP = 1004;
constexpr int ID_TRACK = 1005;
constexpr int ID_STATUS = 1006;
constexpr int ID_FOOTER = 1007;
constexpr int ID_PLAYLIST = 1008;
constexpr int ID_REMOVE = 1009;
constexpr int ID_CLEAR = 1010;
constexpr int ID_MOVE_UP = 1011;
constexpr int ID_MOVE_DOWN = 1012;
constexpr int ID_PREVIOUS = 1013;
constexpr int ID_NEXT = 1014;
constexpr int ID_SHUFFLE = 1015;
constexpr int ID_REPEAT = 1016;
constexpr int ID_PROGRESS = 1017;
constexpr int ID_TIME = 1018;
constexpr int ID_PROFILE_SAVE = 1019;
constexpr int ID_PROFILE_LOAD = 1020;
bool g_shuffleEnabled = false;
heart::RepeatMode g_repeatMode = heart::RepeatMode::Off;
HWND g_track = nullptr;
HWND g_status = nullptr;
HWND g_footer = nullptr;
HWND g_details = nullptr;
HWND g_path = nullptr;
HWND g_playlist = nullptr;
HWND g_progress = nullptr;
HWND g_timeLabel = nullptr;
bool g_seekingWithMouse = false;
std::vector<std::filesystem::path> g_tracks;
std::vector<std::uint32_t> g_trackIds;
heart::MusicLibrary g_library;
heart::LibraryPlaylist g_playlistModel;
heart::PlaybackSession g_session;
heart::AudioProfile g_audioProfile;
std::unique_ptr<heart::PlaylistPlaybackController> g_controller;
constexpr UINT_PTR HEART_TIMER_ID = 1;
constexpr UINT HEART_TIMER_MS = 250;

std::string path_to_utf8(const std::filesystem::path& path) {
    const auto value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}
void set_button_enabled(HWND hwnd, int id, bool enabled) {
    const HWND button = GetDlgItem(hwnd, id);
    if (button) EnableWindow(button, enabled ? TRUE : FALSE);
}
void update_playback_controls(HWND hwnd) {
    const bool hasTracks = !g_tracks.empty();
    const auto status = g_controller ? g_controller->status() : heart::PlaybackStatus{};
    set_button_enabled(hwnd, ID_PLAY, hasTracks && status.state != heart::PlaybackState::Playing);
    set_button_enabled(hwnd, ID_PAUSE, status.state == heart::PlaybackState::Playing || status.state == heart::PlaybackState::Paused);
    set_button_enabled(hwnd, ID_STOP, status.state != heart::PlaybackState::Stopped);
    set_button_enabled(hwnd, ID_PREVIOUS, hasTracks && status.outputRunning);
    set_button_enabled(hwnd, ID_NEXT, hasTracks && status.outputRunning);
    if (const HWND pauseButton = GetDlgItem(hwnd, ID_PAUSE))
        SetWindowTextW(pauseButton, status.state == heart::PlaybackState::Paused ? L"Reanudar" : L"Pausar");
    if (g_progress) {
        const bool canSeek = status.state == heart::PlaybackState::Paused && status.durationSeconds > 0.0;
        EnableWindow(g_progress, canSeek ? TRUE : FALSE);
        if (!g_seekingWithMouse) {
            const auto position = status.durationSeconds > 0.0
                ? static_cast<int>(std::clamp(status.progressRatio, 0.0, 1.0) * 1000.0) : 0;
            SendMessageW(g_progress, TBM_SETPOS, TRUE, static_cast<LPARAM>(position));
        }
    }
    if (g_timeLabel) {
        const auto toTime = [](double seconds) {
            const auto total = static_cast<unsigned long long>(std::max(0.0, seconds));
            const auto minutes = total / 60ULL;
            const auto secs = total % 60ULL;
            wchar_t value[32]{};
            std::swprintf(value, 32, L"%llu:%02llu", minutes, secs);
            return std::wstring(value);
        };
        const std::wstring timeText = toTime(status.positionSeconds) + L" / " + toTime(status.durationSeconds);
        SetWindowTextW(g_timeLabel, timeText.c_str());
    }
    if (status.state == heart::PlaybackState::Playing) SetWindowTextW(g_status, L"Reproduciendo · salida de audio Windows activa");
    else if (status.state == heart::PlaybackState::Paused) SetWindowTextW(g_status, L"En pausa");
    else if (status.state == heart::PlaybackState::Error) {
        const auto message = status.errorMessage.empty() ? std::string("Error de reproducción") : status.errorMessage;
        const int needed = MultiByteToWideChar(CP_UTF8, 0, message.c_str(), -1, nullptr, 0);
        std::wstring wide(needed > 0 ? static_cast<std::size_t>(needed) : 1U, L'\0');
        if (needed > 0) MultiByteToWideChar(CP_UTF8, 0, message.c_str(), -1, wide.data(), needed);
        SetWindowTextW(g_status, wide.c_str());
    }
}
HFONT g_font = nullptr;

HWND make_control(HWND parent, const wchar_t* klass, const wchar_t* text,
                  DWORD style, int id, int x, int y, int w, int h) {
    return CreateWindowExW(0, klass, text, WS_CHILD | WS_VISIBLE | style,
                           x, y, w, h, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                           GetModuleHandleW(nullptr), nullptr);
}
void set_font(HWND control) { if (control && g_font) SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE); }
bool is_supported_audio(const std::filesystem::path& file) {
    auto ext = file.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return ext == L".mp3" || ext == L".flac" || ext == L".wav" || ext == L".ogg" ||
           ext == L".opus" || ext == L".aac" || ext == L".m4a";
}
void refresh_track_list(int selectedIndex = 0) {
    if (!g_playlist) return;
    SendMessageW(g_playlist, LB_RESETCONTENT, 0, 0);
    for (const auto& item : g_tracks) {
        const auto name = item.filename().wstring();
        SendMessageW(g_playlist, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
    }
    if (!g_tracks.empty()) {
        const int safeIndex = selectedIndex >= 0 && static_cast<std::size_t>(selectedIndex) < g_tracks.size() ? selectedIndex : 0;
        SendMessageW(g_playlist, LB_SETCURSEL, static_cast<WPARAM>(safeIndex), 0);
    }
    const auto count = std::to_wstring(g_tracks.size());
    const std::wstring status = L"Lista HEART SOUND · " + count + L" canción(es)";
    SetWindowTextW(g_status, status.c_str());
}
void show_track_details(std::size_t index);
void add_track_path(const std::wstring& selectedPath) {
    const std::filesystem::path file(selectedPath);
    if (!is_supported_audio(file)) return;
    std::error_code ec;
    const auto candidate = std::filesystem::weakly_canonical(file, ec);
    for (const auto& existing : g_tracks) {
        std::error_code compareError;
        const auto current = std::filesystem::weakly_canonical(existing, compareError);
        if (!ec && !compareError && candidate == current) return;
        if (existing == file) return;
    }
    const auto report = g_library.scanDirectory(file.parent_path(), false);
    (void)report;
    ec.clear();
    const auto wanted = std::filesystem::weakly_canonical(file, ec);
    const heart::LibraryTrack* libraryTrack = nullptr;
    for (const auto& candidateTrack : g_library.tracks()) {
        std::error_code candidateError;
        const auto candidatePath = std::filesystem::weakly_canonical(candidateTrack.path, candidateError);
        if (!ec && !candidateError && candidatePath == wanted) { libraryTrack = &candidateTrack; break; }
    }
    if (!libraryTrack || !g_playlistModel.appendTrack(g_library, libraryTrack->id)) return;
    g_tracks.push_back(file);
    g_trackIds.push_back(libraryTrack->id);
    refresh_track_list(static_cast<int>(g_tracks.size() - 1));
    show_track_details(g_tracks.size() - 1);
}
void show_track_details(std::size_t index) {
    if (index >= g_tracks.size()) return;
    const auto& file = g_tracks[index];
    const auto filename = file.filename().wstring();
    SetWindowTextW(g_track, filename.c_str());
    const auto extension = file.extension().wstring();
    const std::wstring format = extension.empty() ? L"Formato no identificado" : L"Formato " + extension;
    SetWindowTextW(g_details, format.c_str());
    const auto path = file.wstring();
    SetWindowTextW(g_path, path.c_str());
    const std::wstring status = L"Seleccionada · " + std::to_wstring(index + 1) + L" de " + std::to_wstring(g_tracks.size()) + L" · lista para reproducir";
    SetWindowTextW(g_status, status.c_str());
}
void move_selected_track(int direction) {
    if (g_tracks.size() < 2) return;
    const LRESULT selected = SendMessageW(g_playlist, LB_GETCURSEL, 0, 0);
    if (selected == LB_ERR) return;
    const auto index = static_cast<std::size_t>(selected);
    if ((direction < 0 && index == 0) ||
        (direction > 0 && index + 1 >= g_tracks.size())) return;
    const auto destination = direction < 0 ? index - 1 : index + 1;
    if (g_controller) g_controller->stop();
    std::swap(g_tracks[index], g_tracks[destination]);
    std::swap(g_trackIds[index], g_trackIds[destination]);
    g_playlistModel = heart::LibraryPlaylist{};
    for (const auto id : g_trackIds) g_playlistModel.appendTrack(g_library, id);
    g_playlistModel.setRepeat(g_repeatMode);
    g_playlistModel.setShuffle(g_shuffleEnabled);
    refresh_track_list(static_cast<int>(destination));
    show_track_details(destination);
}

void navigate_track(HWND hwnd, bool forward) {
    if (!g_controller || g_tracks.empty()) return;
    std::string error;
    const bool ok = forward ? g_controller->next(g_audioProfile.settings, 48000U, error)
                            : g_controller->previous(g_audioProfile.settings, 48000U, error);
    if (!ok && !error.empty()) {
        const int n = MultiByteToWideChar(CP_UTF8, 0, error.c_str(), -1, nullptr, 0);
        std::wstring wide(n > 0 ? static_cast<std::size_t>(n) : 1U, L'\0');
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, error.c_str(), -1, wide.data(), n);
        SetWindowTextW(g_status, wide.c_str());
        update_playback_controls(hwnd);
        return;
    }
    const auto status = g_controller->status();
    if (!status.trackPath.empty()) {
        std::error_code ec;
        const auto current = std::filesystem::weakly_canonical(std::filesystem::path(status.trackPath), ec);
        for (std::size_t i = 0; i < g_tracks.size(); ++i) {
            std::error_code itemError;
            const auto candidate = std::filesystem::weakly_canonical(g_tracks[i], itemError);
            if ((!ec && !itemError && candidate == current) || g_tracks[i].wstring() == std::filesystem::path(status.trackPath).wstring()) {
                SendMessageW(g_playlist, LB_SETCURSEL, static_cast<WPARAM>(i), 0);
                show_track_details(i);
                break;
            }
        }
    }
    update_playback_controls(hwnd);
}

void load_track_path(const std::wstring& selectedPath) {
    const std::filesystem::path file(selectedPath);
    if (!is_supported_audio(file)) {
        SetWindowTextW(g_status, L"Formato no compatible · selecciona MP3, FLAC, WAV, OGG, OPUS, AAC o M4A");
        return;
    }
    add_track_path(selectedPath);
}

void open_track(HWND owner) {
    std::vector<wchar_t> buffer(65536, L'\0');
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn); ofn.hwndOwner = owner; ofn.lpstrFile = buffer.data();
    ofn.nMaxFile = static_cast<DWORD>(buffer.size());
    ofn.lpstrFilter = L"Archivos de audio\0*.mp3;*.flac;*.wav;*.ogg;*.opus;*.aac;*.m4a\0Todos los archivos\0*.*\0";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_ALLOWMULTISELECT;
    ofn.lpstrTitle = L"Añadir canciones a HEART SOUND";
    if (!GetOpenFileNameW(&ofn)) return;
    const std::wstring first(buffer.data());
    const wchar_t* cursor = buffer.data() + first.size() + 1;
    if (*cursor == L'\0') {
        load_track_path(first);
        return;
    }
    const std::filesystem::path directory(first);
    while (*cursor != L'\0') {
        const std::filesystem::path file = directory / cursor;
        add_track_path(file.wstring());
        cursor += std::wcslen(cursor) + 1;
    }
}

std::wstring utf8_to_wide(const std::string& value) {
    if (value.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, nullptr, 0);
    std::wstring result(n > 0 ? static_cast<std::size_t>(n) : 1U, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, result.data(), n);
    return result;
}
// HEART SOUND keeps a private default profile in the user's roaming AppData.
// The manual Save/Load buttons remain available for named profile files.
std::filesystem::path default_profile_path() {
    std::vector<wchar_t> appData(32768, L'\0');
    const DWORD length = GetEnvironmentVariableW(L"APPDATA", appData.data(), static_cast<DWORD>(appData.size()));
    if (length == 0 || length >= appData.size()) return {};
    return std::filesystem::path(appData.data()) / L"HEART SOUND" / L"default.hsp";
}
void load_default_profile() {
    const auto path = default_profile_path();
    if (path.empty()) return;
    heart::AudioProfile candidate;
    std::string error;
    if (heart::AudioProfile::load(path, candidate, error)) g_audioProfile = candidate;
}
void save_default_profile() noexcept {
    try {
        const auto path = default_profile_path();
        if (path.empty()) return;
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) return;
        std::string error;
        (void)g_audioProfile.save(path, error);
    } catch (...) {
        // A settings-save failure must never prevent a clean application exit.
    }
}
void save_audio_profile(HWND owner) {
    std::vector<wchar_t> path(32768, L'\0');
    OPENFILENAMEW ofn{}; ofn.lStructSize = sizeof(ofn); ofn.hwndOwner = owner;
    ofn.lpstrFile = path.data(); ofn.nMaxFile = static_cast<DWORD>(path.size());
    ofn.lpstrFilter = L"Perfil HEART SOUND (*.hsp)\0*.hsp\0Todos los archivos\0*.*\0";
    ofn.lpstrDefExt = L"hsp"; ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = L"Guardar perfil de audio";
    if (!GetSaveFileNameW(&ofn)) return;
    std::string error;
    if (g_audioProfile.save(std::filesystem::path(path.data()), error))
        SetWindowTextW(g_status, L"Perfil guardado · HEART SOUND");
    else { const auto message = utf8_to_wide(error); SetWindowTextW(g_status, message.c_str()); }
}
void load_audio_profile(HWND owner) {
    std::vector<wchar_t> path(32768, L'\0');
    OPENFILENAMEW ofn{}; ofn.lStructSize = sizeof(ofn); ofn.hwndOwner = owner;
    ofn.lpstrFile = path.data(); ofn.nMaxFile = static_cast<DWORD>(path.size());
    ofn.lpstrFilter = L"Perfil HEART SOUND (*.hsp)\0*.hsp\0Todos los archivos\0*.*\0";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST; ofn.lpstrTitle = L"Cargar perfil de audio";
    if (!GetOpenFileNameW(&ofn)) return;
    heart::AudioProfile candidate; std::string error;
    if (!heart::AudioProfile::load(std::filesystem::path(path.data()), candidate, error)) {
        const auto message = utf8_to_wide(error); SetWindowTextW(g_status, message.c_str()); return;
    }
    g_audioProfile = candidate;
    SetWindowTextW(g_status, g_audioProfile.settings.directMode ? L"Perfil cargado · Original Directo" : L"Perfil cargado · HEART Live");
}

LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        DragAcceptFiles(hwnd, TRUE);
        g_font = CreateFontW(-18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        auto title = make_control(hwnd, L"STATIC", L"HEART SOUND", SS_LEFT, 0, 28, 22, 500, 42);
        set_font(title);
        auto subtitle = make_control(hwnd, L"STATIC", L"Reproductor de audio · interfaz inicial", SS_LEFT, 0, 30, 67, 520, 28); set_font(subtitle);
        auto section = make_control(hwnd, L"STATIC", L"CANCIÓN", SS_LEFT, 0, 30, 125, 150, 24); set_font(section);
        g_track = make_control(hwnd, L"STATIC", L"Ninguna canción seleccionada", SS_LEFT, ID_TRACK, 30, 158, 650, 34); set_font(g_track);
        auto detailsLabel = make_control(hwnd, L"STATIC", L"FORMATO", SS_LEFT, 0, 30, 190, 120, 22); set_font(detailsLabel);
        g_details = make_control(hwnd, L"STATIC", L"Formato no identificado", SS_LEFT, 0, 30, 214, 300, 24); set_font(g_details);
        auto pathLabel = make_control(hwnd, L"STATIC", L"UBICACIÓN DEL ARCHIVO", SS_LEFT, 0, 30, 252, 260, 22); set_font(pathLabel);
        g_path = make_control(hwnd, L"STATIC", L"Aún no se ha seleccionado un archivo", SS_LEFT, 0, 30, 276, 700, 24); set_font(g_path);
        auto progressLabel = make_control(hwnd, L"STATIC", L"PROGRESO · disponible al pausar", SS_LEFT, 0, 30, 315, 360, 22); set_font(progressLabel);
        g_timeLabel = make_control(hwnd, L"STATIC", L"0:00 / 0:00", SS_RIGHT, ID_TIME, 610, 312, 110, 24); set_font(g_timeLabel);
        g_progress = make_control(hwnd, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, ID_PROGRESS, 30, 338, 690, 30); set_font(g_progress);
        SendMessageW(g_progress, TBM_SETRANGE, TRUE, MAKELPARAM(0, 1000));
        SendMessageW(g_progress, TBM_SETPOS, TRUE, 0);
        auto listLabel = make_control(hwnd, L"STATIC", L"LISTA DE REPRODUCCIÓN", SS_LEFT, 0, 30, 380, 300, 22); set_font(listLabel);
        g_playlist = make_control(hwnd, L"LISTBOX", L"", LBS_NOTIFY | WS_VSCROLL | WS_BORDER, ID_PLAYLIST, 30, 405, 690, 100); set_font(g_playlist);
        auto open = make_control(hwnd, L"BUTTON", L"Añadir canciones", BS_PUSHBUTTON, ID_OPEN, 30, 520, 160, 42); set_font(open);
        auto play = make_control(hwnd, L"BUTTON", L"Reproducir", BS_PUSHBUTTON | WS_DISABLED, ID_PLAY, 210, 520, 120, 42); set_font(play);
        auto pause = make_control(hwnd, L"BUTTON", L"Pausar", BS_PUSHBUTTON | WS_DISABLED, ID_PAUSE, 345, 520, 100, 42); set_font(pause);
        auto stop = make_control(hwnd, L"BUTTON", L"Detener", BS_PUSHBUTTON | WS_DISABLED, ID_STOP, 460, 520, 100, 42); set_font(stop);
        auto remove = make_control(hwnd, L"BUTTON", L"Quitar", BS_PUSHBUTTON, ID_REMOVE, 575, 520, 80, 42); set_font(remove);
        auto clear = make_control(hwnd, L"BUTTON", L"Vaciar lista", BS_PUSHBUTTON, ID_CLEAR, 660, 520, 100, 42); set_font(clear);
        auto moveUp = make_control(hwnd, L"BUTTON", L"Subir pista", BS_PUSHBUTTON, ID_MOVE_UP, 30, 575, 125, 38); set_font(moveUp);
        auto moveDown = make_control(hwnd, L"BUTTON", L"Bajar pista", BS_PUSHBUTTON, ID_MOVE_DOWN, 165, 575, 125, 38); set_font(moveDown);
        auto previous = make_control(hwnd, L"BUTTON", L"Anterior", BS_PUSHBUTTON | WS_DISABLED, ID_PREVIOUS, 315, 575, 105, 38); set_font(previous);
        auto next = make_control(hwnd, L"BUTTON", L"Siguiente", BS_PUSHBUTTON | WS_DISABLED, ID_NEXT, 430, 575, 105, 38); set_font(next);
        auto shuffle = make_control(hwnd, L"BUTTON", L"Aleatorio: no", BS_PUSHBUTTON, ID_SHUFFLE, 545, 575, 105, 38); set_font(shuffle);
        auto repeat = make_control(hwnd, L"BUTTON", L"Repetir: no", BS_PUSHBUTTON, ID_REPEAT, 660, 575, 100, 38); set_font(repeat);
        auto saveProfile = make_control(hwnd, L"BUTTON", L"Guardar perfil", BS_PUSHBUTTON, ID_PROFILE_SAVE, 30, 620, 150, 36); set_font(saveProfile);
        auto loadProfile = make_control(hwnd, L"BUTTON", L"Cargar perfil", BS_PUSHBUTTON, ID_PROFILE_LOAD, 190, 620, 150, 36); set_font(loadProfile);
        g_status = make_control(hwnd, L"STATIC", L"Estado: listo", SS_LEFT, ID_STATUS, 30, 665, 690, 30); set_font(g_status);
        g_footer = make_control(hwnd, L"STATIC", L"HEART SIGNATURE · fidelidad · naturalidad · potencia · emoción", SS_LEFT, ID_FOOTER, 30, 700, 690, 26); set_font(g_footer);
        load_default_profile();
        g_controller = std::make_unique<heart::PlaylistPlaybackController>(g_library, g_playlistModel, g_session);
        SetTimer(hwnd, HEART_TIMER_ID, HEART_TIMER_MS, nullptr);
        update_playback_controls(hwnd);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == ID_OPEN) { open_track(hwnd); update_playback_controls(hwnd); return 0; }
        if (LOWORD(wp) == ID_PROFILE_SAVE) { save_audio_profile(hwnd); return 0; }
        if (LOWORD(wp) == ID_PROFILE_LOAD) { load_audio_profile(hwnd); return 0; }
        if (LOWORD(wp) == ID_PLAY) {
            const LRESULT selected = SendMessageW(g_playlist, LB_GETCURSEL, 0, 0);
            if (selected != LB_ERR && static_cast<std::size_t>(selected) < g_trackIds.size()) {
                std::string error;
                const auto state = g_controller->status().state;
                bool ok = false;
                if (state == heart::PlaybackState::Paused) ok = g_controller->resume();
                else if (state == heart::PlaybackState::Playing) ok = true;
                else {
                    g_playlistModel.select(g_library, static_cast<std::size_t>(selected));
                    ok = g_controller->start(g_audioProfile.settings, 48000U, error);
                }
                if (!ok && !error.empty()) {
                    const int n = MultiByteToWideChar(CP_UTF8, 0, error.c_str(), -1, nullptr, 0);
                    std::wstring w(n > 0 ? static_cast<std::size_t>(n) : 1U, L'\0');
                    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, error.c_str(), -1, w.data(), n);
                    SetWindowTextW(g_status, w.c_str());
                }
            }
            update_playback_controls(hwnd); return 0;
        }
        if (LOWORD(wp) == ID_PAUSE) {
            const auto state = g_controller->status().state;
            if (state == heart::PlaybackState::Playing) g_controller->pause();
            else if (state == heart::PlaybackState::Paused) g_controller->resume();
            update_playback_controls(hwnd); return 0;
        }
        if (LOWORD(wp) == ID_STOP) { g_controller->stop(); update_playback_controls(hwnd); return 0; }
        if (LOWORD(wp) == ID_PLAYLIST && HIWORD(wp) == LBN_SELCHANGE) {
            const LRESULT selected = SendMessageW(g_playlist, LB_GETCURSEL, 0, 0);
            if (selected != LB_ERR) show_track_details(static_cast<std::size_t>(selected));
            return 0;
        }
        if (LOWORD(wp) == ID_PREVIOUS) { navigate_track(hwnd, false); return 0; }
        if (LOWORD(wp) == ID_NEXT) { navigate_track(hwnd, true); return 0; }
        if (LOWORD(wp) == ID_SHUFFLE) {
            g_shuffleEnabled = !g_shuffleEnabled;
            if (!g_playlistModel.setShuffle(g_shuffleEnabled)) g_shuffleEnabled = !g_shuffleEnabled;
            SetWindowTextW(GetDlgItem(hwnd, ID_SHUFFLE), g_shuffleEnabled ? L"Aleatorio: sí" : L"Aleatorio: no");
            SetWindowTextW(g_status, g_shuffleEnabled ? L"Orden aleatorio activado · se conserva la canción actual" : L"Orden original restaurado");
            return 0;
        }
        if (LOWORD(wp) == ID_REPEAT) {
            if (g_repeatMode == heart::RepeatMode::Off) g_repeatMode = heart::RepeatMode::All;
            else if (g_repeatMode == heart::RepeatMode::All) g_repeatMode = heart::RepeatMode::One;
            else g_repeatMode = heart::RepeatMode::Off;
            g_playlistModel.setRepeat(g_repeatMode);
            const wchar_t* label = g_repeatMode == heart::RepeatMode::All ? L"Repetir: lista" :
                                   g_repeatMode == heart::RepeatMode::One ? L"Repetir: canción" : L"Repetir: no";
            SetWindowTextW(GetDlgItem(hwnd, ID_REPEAT), label);
            SetWindowTextW(g_status, g_repeatMode == heart::RepeatMode::All ? L"Repetición de lista activada" :
                                  g_repeatMode == heart::RepeatMode::One ? L"Repetición de canción activada" : L"Repetición desactivada");
            return 0;
        }
        if (LOWORD(wp) == ID_REMOVE) {
            const LRESULT selected = SendMessageW(g_playlist, LB_GETCURSEL, 0, 0);
            if (selected != LB_ERR && static_cast<std::size_t>(selected) < g_tracks.size()) {
                if (g_controller) g_controller->stop();
                g_tracks.erase(g_tracks.begin() + selected);
                g_trackIds.erase(g_trackIds.begin() + selected);
                // Rebuild the transport queue from the remaining visible rows.
                g_playlistModel = heart::LibraryPlaylist{};
                for (const auto id : g_trackIds) g_playlistModel.appendTrack(g_library, id);
                g_playlistModel.setRepeat(g_repeatMode);
                g_playlistModel.setShuffle(g_shuffleEnabled);
                refresh_track_list();
                if (!g_tracks.empty()) {
                    const auto next = static_cast<std::size_t>(selected) < g_tracks.size() ? static_cast<std::size_t>(selected) : g_tracks.size() - 1;
                    SendMessageW(g_playlist, LB_SETCURSEL, static_cast<WPARAM>(next), 0);
                    show_track_details(next);
                } else {
                    SetWindowTextW(g_track, L"Ninguna canción seleccionada");
                    SetWindowTextW(g_details, L"Formato no identificado");
                    SetWindowTextW(g_path, L"Aún no se ha seleccionado un archivo");
                }
            }
            return 0;
        }
        if (LOWORD(wp) == ID_MOVE_UP) { move_selected_track(-1); return 0; }
        if (LOWORD(wp) == ID_MOVE_DOWN) { move_selected_track(1); return 0; }
        if (LOWORD(wp) == ID_CLEAR) {
            if (g_controller) g_controller->stop();
            g_tracks.clear();
            g_trackIds.clear();
            g_playlistModel = heart::LibraryPlaylist{};
            g_shuffleEnabled = false;
            g_repeatMode = heart::RepeatMode::Off;
            SetWindowTextW(GetDlgItem(hwnd, ID_SHUFFLE), L"Aleatorio: no");
            SetWindowTextW(GetDlgItem(hwnd, ID_REPEAT), L"Repetir: no");
            refresh_track_list();
            SetWindowTextW(g_track, L"Ninguna canción seleccionada");
            SetWindowTextW(g_details, L"Formato no identificado");
            SetWindowTextW(g_path, L"Aún no se ha seleccionado un archivo");
            return 0;
        }
        return 0;
    case WM_TIMER:
        if (wp == HEART_TIMER_ID && g_controller) {
            std::string error;
            const auto before = g_controller->status();
            g_controller->update(g_audioProfile.settings, 48000U, error);
            const auto after = g_controller->status();
            if (after.trackPath != before.trackPath && !after.trackPath.empty()) {
                std::error_code ec;
                const auto current = std::filesystem::weakly_canonical(std::filesystem::path(after.trackPath), ec);
                for (std::size_t i = 0; i < g_tracks.size(); ++i) {
                    std::error_code itemError;
                    const auto candidate = std::filesystem::weakly_canonical(g_tracks[i], itemError);
                    if ((!ec && !itemError && candidate == current) || g_tracks[i].wstring() == std::filesystem::path(after.trackPath).wstring()) {
                        SendMessageW(g_playlist, LB_SETCURSEL, static_cast<WPARAM>(i), 0);
                        show_track_details(i);
                        break;
                    }
                }
            }
            if (!error.empty()) {
                const int n = MultiByteToWideChar(CP_UTF8, 0, error.c_str(), -1, nullptr, 0);
                std::wstring w(n > 0 ? static_cast<std::size_t>(n) : 1U, L'\0');
                if (n > 0) MultiByteToWideChar(CP_UTF8, 0, error.c_str(), -1, w.data(), n);
                SetWindowTextW(g_status, w.c_str());
            }
            update_playback_controls(hwnd);
        }
        return 0;
    case WM_HSCROLL: {
        if (reinterpret_cast<HWND>(lp) == g_progress && g_controller) {
            const int code = LOWORD(wp);
            if (code == TB_THUMBTRACK || code == TB_THUMBPOSITION) g_seekingWithMouse = true;
            if (code == TB_ENDTRACK) {
                g_seekingWithMouse = false;
                const auto status = g_controller->status();
                if (status.state == heart::PlaybackState::Paused && status.durationSeconds > 0.0) {
                    const auto slider = static_cast<int>(SendMessageW(g_progress, TBM_GETPOS, 0, 0));
                    const double seconds = status.durationSeconds * static_cast<double>(slider) / 1000.0;
                    std::string error;
                    if (!g_controller->seekToSeconds(seconds, error) && !error.empty()) {
                        const int n = MultiByteToWideChar(CP_UTF8, 0, error.c_str(), -1, nullptr, 0);
                        std::wstring wide(n > 0 ? static_cast<std::size_t>(n) : 1U, L'\0');
                        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, error.c_str(), -1, wide.data(), n);
                        SetWindowTextW(g_status, wide.c_str());
                    }
                }
                update_playback_controls(hwnd);
            }
            return 0;
        }
        break;
    }
    case WM_DROPFILES: {
        HDROP drop = reinterpret_cast<HDROP>(wp);
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
            const UINT length = DragQueryFileW(drop, i, nullptr, 0);
            std::vector<wchar_t> path(static_cast<std::size_t>(length) + 1, L'\0');
            if (DragQueryFileW(drop, i, path.data(), length + 1) > 0)
                add_track_path(path.data());
        }
        DragFinish(drop);
        update_playback_controls(hwnd);
        return 0;
    }
    case WM_DESTROY:
        save_default_profile();
        KillTimer(hwnd, HEART_TIMER_ID);
        if (g_controller) { g_controller->stop(); g_controller.reset(); }
        if (g_font) { DeleteObject(g_font); g_font = nullptr; }
        PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    INITCOMMONCONTROLSEX controls{};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_BAR_CLASSES;
    if (!InitCommonControlsEx(&controls)) return 1;
    const wchar_t klass[] = L"HeartSoundMainWindow";
    WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc); wc.lpfnWndProc = window_proc;
    wc.hInstance = instance; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1); wc.lpszClassName = klass;
    if (!RegisterClassExW(&wc)) return 1;
    HWND hwnd = CreateWindowExW(0, klass, L"HEART SOUND 0.3.48", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 800, 820, nullptr, nullptr, instance, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, show); UpdateWindow(hwnd);
    MSG msg{}; while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return static_cast<int>(msg.wParam);
}
#endif
