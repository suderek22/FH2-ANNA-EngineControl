#include "startup_audio.hpp"
#include "starter_profile.hpp"
#include "settings.hpp"
#include "fh2mod.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cwchar>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
#include <windows.h>
#include <mmsystem.h>

namespace engine_control::startup_audio {
namespace {

using Address = std::uintptr_t;
constexpr Address car_table = 0x2C5CB80;
constexpr Address car_id = 0x118;
constexpr Address engine_part = 0x128;
constexpr Address displacement_part = 0x160;
constexpr Address car_setup_copy = 0xF75B85;

constexpr std::uint64_t refresh_gap_ms = 750;
constexpr std::uint64_t retry_ms = 1000;

const FH2ModApi* platform;
FH2Mod* owner;
Address base;
std::filesystem::path audio_dir;
HMODULE starter_module;
bool use_embedded_library;
// WinMM borrows the memory for asynchronous playback.
std::vector<char> playing_wave;
std::vector<StarterProfile> catalog;
std::atomic<bool> ready{};

struct InstalledParts {
    int car;
    int engine;
    int displacement;
};

struct Selection {
    const void* car{};
    const void* state{};
    InstalledParts parts{};
    std::uint64_t last_seen{};
    std::uint64_t last_query{};
    const StarterProfile* cue{};
} selection;

struct SqliteDb;
struct SqliteStatement;
struct DatabaseReader {
    HMODULE library{};
    SqliteDb* database{};
    int (*open)(const char*, SqliteDb**, int, const char*){};
    int (*close)(SqliteDb*){};
    int (*prepare)(SqliteDb*, const char*, int, SqliteStatement**, const char**){};
    int (*step)(SqliteStatement*){};
    int (*column_int)(SqliteStatement*, int){};
    int (*finalize)(SqliteStatement*){};

    ~DatabaseReader() {
        if (database) close(database);
        if (library) FreeLibrary(library);
    }
} sql_reader;

template<class T>
T read(Address object, Address offset) {
    return *reinterpret_cast<const T*>(object + offset);
}

template<class T>
void bind(T& method, const char* name) {
    method = reinterpret_cast<T>(GetProcAddress(sql_reader.library, name));
}

bool file_exists(const std::filesystem::path& path) {
    const auto attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

std::string_view resource_bytes(const wchar_t* name) {
    if (!starter_module) return {};
    const auto resource = FindResourceW(starter_module, name, MAKEINTRESOURCEW(10));
    if (!resource) return {};
    const auto loaded = LoadResource(starter_module, resource);
    const auto* data = loaded ? static_cast<const char*>(LockResource(loaded)) : nullptr;
    return data ? std::string_view(data, SizeofResource(starter_module, resource)) : std::string_view{};
}

std::string_view embedded_wave(int stream) {
    wchar_t name[32];
    std::swprintf(name, ARRAYSIZE(name), L"STARTER_WAVE_%d", stream);
    return resource_bytes(name);
}

std::vector<char> read_wave(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (size < 12 || size > 4 * 1024 * 1024) return {};
    std::vector<char> wave(static_cast<std::size_t>(size));
    file.seekg(0);
    if (!file.read(wave.data(), static_cast<std::streamsize>(wave.size()))) return {};
    return wave;
}

std::vector<char> scaled_starter(std::vector<char> wave, float volume) {
    if (wave.size() < 12 || std::memcmp(wave.data(), "RIFF", 4) ||
        std::memcmp(wave.data() + 8, "WAVE", 4)) return {};

    bool pcm16 = false;
    for (std::size_t offset = 12; wave.size() - offset >= 8;) {
        const auto* chunk = wave.data() + offset;
        std::uint32_t length;
        std::memcpy(&length, chunk + 4, sizeof length);
        const auto start = offset + 8;
        if (length > wave.size() - start) return {};
        if (std::memcmp(chunk, "fmt ", 4) == 0 && length >= 16) {
            std::uint16_t format;
            std::uint16_t bits;
            std::memcpy(&format, wave.data() + start, sizeof format);
            std::memcpy(&bits, wave.data() + start + 14, sizeof bits);
            pcm16 = format == 1 && bits == 16;
        }
        if (std::memcmp(chunk, "data", 4) == 0) {
            if (!pcm16 || length % sizeof(std::int16_t)) return {};
            for (auto position = start; position < start + length; position += sizeof(std::int16_t)) {
                std::int16_t sample;
                std::memcpy(&sample, wave.data() + position, sizeof sample);
                sample = static_cast<std::int16_t>(std::lround(sample * volume));
                std::memcpy(wave.data() + position, &sample, sizeof sample);
            }
            return wave;
        }
        offset = start + length;
        if (length % 2 && offset < wave.size()) ++offset;
    }
    return {};
}

bool bind_sqlite() {
    sql_reader.library = LoadLibraryExW(L"winsqlite3.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!sql_reader.library) return false;
    bind(sql_reader.open, "sqlite3_open_v2");
    bind(sql_reader.close, "sqlite3_close");
    bind(sql_reader.prepare, "sqlite3_prepare_v2");
    bind(sql_reader.step, "sqlite3_step");
    bind(sql_reader.column_int, "sqlite3_column_int");
    bind(sql_reader.finalize, "sqlite3_finalize");
    return sql_reader.open && sql_reader.close && sql_reader.prepare && sql_reader.step &&
           sql_reader.column_int && sql_reader.finalize;
}

bool open_database() {
    if (sql_reader.database) return true;
    const auto azimuth = std::filesystem::path(platform->azimuth_dir);
    const auto layer = azimuth / L"data/titles/1A96545B/tmp/fh2-platform";
    const auto mount = std::filesystem::path(platform->game_dir ? platform->game_dir : L"");
    const auto dbfile = std::filesystem::path(L"Stripped/gamedbRC.slt");
    const auto first_layer = file_exists(azimuth / L"winmm.dll") ? L"eo-media" : L"media";
    const std::filesystem::path candidates[]{
        layer / first_layer / dbfile,
        mount / L"mediaoverride" / dbfile,
        mount / L"mediapc" / dbfile,
        mount / L"media" / dbfile,
    };

    for (const auto& candidate : candidates) {
        if (!candidate.is_absolute() || !file_exists(candidate)) continue;
        SqliteDb* db = nullptr;
        constexpr int read_only = 1;
        if (sql_reader.open(candidate.u8string().c_str(), &db, read_only, nullptr) == 0) {
            sql_reader.database = db;
            const auto path = candidate.u8string();
            platform->log(owner, ("Starter metadata database: " + path).c_str());
            return true;
        }
        if (db) sql_reader.close(db);
    }
    return false;
}

bool supported() {
    constexpr std::uint8_t setup[]{0x48, 0x8D, 0x8E, 0x20, 1, 0, 0, 0x49, 0x8B, 0xC5};
    __try {
        return std::memcmp(reinterpret_cast<void*>(base + car_setup_copy), setup, sizeof setup) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

InstalledParts active_parts(const CarSample& sample) {
    __try {
        const auto car = reinterpret_cast<Address>(sample.car);
        if (!car || read<Address>(car, 0) != base + car_table) return {};
        return {read<int>(car, car_id), read<int>(car, engine_part), read<int>(car, displacement_part)};
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return {};
    }
}

int read_scalar(const char* query) {
    if (!open_database()) return 0;
    SqliteStatement* statement = nullptr;
    if (sql_reader.prepare(sql_reader.database, query, -1, &statement, nullptr) != 0) return 0;
    constexpr int row = 100;
    const int value = sql_reader.step(statement) == row ? sql_reader.column_int(statement, 0) : 0;
    sql_reader.finalize(statement);
    return value;
}

EngineTraits engine_traits(InstalledParts parts) {
    // Pack the attributes into one positive integer for FH2's scalar getter.
    // The part IDs come from the installed setup, including garage upgrades.
    char sql[1600];
    const int size = std::snprintf(sql, sizeof sql,
        "WITH traits AS ("
        " SELECT c.Year yr, n.Number cylinders, (COALESCE(e.Rotary,0)<>0 OR COALESCE(n.Rotors,0)<>0) rotary,"
        " COALESCE(NULLIF(d.Disp,0),"
        " (SELECT NULLIF(s.Disp,0) FROM List_UpgradeEngineDisplacement s WHERE s.EngineID=e.EngineID"
        " AND s.IsStock=1 ORDER BY s.Id LIMIT 1),CASE WHEN u.Ordinal=c.Id AND u.IsStock=1 THEN c.Displacement END) cc"
        " FROM Data_Car c"
        " JOIN List_UpgradeEngine u ON u.Id=CASE WHEN %d>0 THEN %d ELSE ("
        " SELECT s.Id FROM List_UpgradeEngine s WHERE s.Ordinal=c.Id AND s.IsStock=1 ORDER BY s.Id LIMIT 1) END"
        " JOIN Data_Engine e ON e.EngineID=u.EngineID"
        " JOIN List_Cylinders n ON n.CylinderID=e.CylinderID"
        " LEFT JOIN List_UpgradeEngineDisplacement d ON d.Id=%d AND d.EngineID=e.EngineID"
        " WHERE c.Id=%d)"
        " SELECT CAST(yr*1000000+rotary*500000+cylinders*25000+cc AS INTEGER) FROM traits"
        " WHERE yr BETWEEN 1885 AND 2099 AND cylinders BETWEEN 1 AND 19 AND cc BETWEEN 100 AND 24999",
        parts.engine, parts.engine, parts.displacement, parts.car);
    if (size <= 15 || size >= static_cast<int>(sizeof sql)) return {};

    const int result = read_scalar(sql);
    if (result <= 0) return {};
    const int remainder = result % 1000000;
    return {(remainder % 500000) / 25000, remainder % 25000, result / 1000000, remainder >= 500000};
}

std::filesystem::path cue_file(int stream) {
    wchar_t file[32];
    std::swprintf(file, sizeof file / sizeof *file, L"startup-%03d.wav", stream);
    return audio_dir / file;
}

void refresh(const CarSample& sample, bool force) {
    if (!ready.load() || platform->playing_online()) return;
    const auto parts = active_parts(sample);
    const auto now = GetTickCount64();
    const bool changed = selection.car != sample.car || selection.state != sample.state ||
                         selection.parts.car != parts.car || selection.parts.engine != parts.engine ||
                         selection.parts.displacement != parts.displacement ||
                         now - selection.last_seen > refresh_gap_ms;
    selection.last_seen = now;
    if (!changed && (selection.cue || (!force && now - selection.last_query < retry_ms))) return;

    selection = {sample.car, sample.state, parts, now, now, nullptr};
    if (parts.car <= 0) return;
    const auto traits = engine_traits(parts);
    selection.cue = match_starter(traits, catalog);
    if (selection.cue) {
        char line[196];
        std::snprintf(line, sizeof line, "Starter selected: car %d, engine part %d, displacement part %d, "
                      "%d %s, %d cc, model year %d -> cue %03d.",
                      parts.car, parts.engine, parts.displacement, traits.cylinders,
                      traits.rotary ? "rotors" : "cylinders", traits.displacement_cc,
                      traits.year, selection.cue->stream);
        platform->log(owner, line);
    } else if (changed) {
        char line[180];
        std::snprintf(line, sizeof line, "Starter unavailable: car %d, engine part %d, displacement part %d; using FH2 audio.",
                      parts.car, parts.engine, parts.displacement);
        platform->log(owner, line);
    }
}

void load_profiles(std::istream& manifest, bool embedded) {
    std::string line;
    while (std::getline(manifest, line)) {
        StarterProfile profile{};
        int rotary;
        if (std::sscanf(line.c_str(), "%d,%d,%d,%d,%d,", &profile.stream, &profile.engine.cylinders,
                        &profile.engine.displacement_cc, &profile.engine.year, &rotary) != 5 ||
            profile.stream < 1 || profile.stream > 999 || (rotary != 0 && rotary != 1)) continue;
        profile.engine.rotary = rotary != 0;
        const auto duration_separator = line.rfind(',');
        unsigned audible_end;
        if (duration_separator != std::string::npos &&
            std::sscanf(line.c_str() + duration_separator + 1, "%u", &audible_end) == 1 &&
            audible_end >= 100 && audible_end <= 6000) profile.audible_end_ms = audible_end;
        const bool available = embedded ? !embedded_wave(profile.stream).empty() :
                                          file_exists(cue_file(profile.stream));
        if (valid_traits(profile.engine) && available) catalog.push_back(profile);
    }
}

} // namespace

void install(const FH2ModApi* api, FH2Mod* mod, void* game_base, const wchar_t* directory) {
    if (!game_base) return;
    platform = api;
    owner = mod;
    base = reinterpret_cast<Address>(game_base);
    if (!supported() || !bind_sqlite()) {
        platform->log(owner, "Engine sound metadata unavailable on this FH2 build.");
        return;
    }

    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&starter_module), &starter_module);
    const auto manifest_bytes = resource_bytes(L"STARTER_PROFILES");
    if (!manifest_bytes.empty()) {
        std::istringstream manifest{std::string(manifest_bytes)};
        load_profiles(manifest, true);
        use_embedded_library = !catalog.empty();
    }
    if (!use_embedded_library && directory && *directory) {
        audio_dir = directory;
        std::ifstream manifest(audio_dir / L"profiles.csv");
        load_profiles(manifest, false);
    }
    char status[96];
    std::snprintf(status, sizeof status, "%s starter library: %zu playable profiles.",
                  use_embedded_library ? "Embedded" : "Local", catalog.size());
    platform->log(owner, status);
    ready.store(!catalog.empty());
}

bool needs_hud_sample() { return ready.load(); }

int model_year(const CarSample& sample) {
    const auto parts = active_parts(sample);
    if (parts.car <= 0) return 0;
    char query[96];
    std::snprintf(query, sizeof query, "SELECT Year FROM Data_Car WHERE Id=%d", parts.car);
    return read_scalar(query);
}

void observe(const CarSample* sample) {
    if (sample) refresh(*sample, false);
}

std::uint64_t play(const CarSample& car) {
    refresh(car, true);
    const auto volume = settings::starter_volume();
    if (!platform || !selection.cue || volume == 0.0f) return 0;
    const auto stream = selection.cue->stream;
    const auto resource = use_embedded_library ? embedded_wave(stream) : std::string_view{};
    auto wave = scaled_starter(use_embedded_library ? std::vector<char>(resource.begin(), resource.end()) :
                                                     read_wave(cue_file(stream)), volume);
    if (wave.empty() || !PlaySoundW(reinterpret_cast<LPCWSTR>(wave.data()), nullptr,
                                    SND_MEMORY | SND_ASYNC | SND_NODEFAULT)) {
        platform->log(owner, "Selected starter WAV could not be played.");
        return 0;
    }
    playing_wave.swap(wave);
    char line[96];
    std::snprintf(line, sizeof line, "Playing starter cue %03d at volume %.2f.",
                  selection.cue->stream, volume);
    platform->log(owner, line);
    return selection.cue->audible_end_ms;
}

} // namespace engine_control::startup_audio
