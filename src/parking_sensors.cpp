#include "parking_sensors.hpp"
#include "adaptive_cruise.hpp"
#include "fh2mod.h"
#include "native_ignition.hpp"
#include "settings.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <mutex>
#include <windows.h>

namespace engine_control::parking_sensors {
namespace {

using Vector = CruiseVector;
using Address = std::uintptr_t;
constexpr Address track_manager = 0x365AD70;
constexpr Address simulation_vtable = 0x2C5FAE0;
constexpr Address destroy_world = 0x12ACF30;
constexpr Address playable_world_vtable = 0x2EB5C00;
constexpr Address world_polygon_provider = 0x20088;
constexpr Address world_polygon_vtable = 0x2EB46C0;
constexpr Address query_world_polygons = 0x12CC610;
constexpr Address studio_update = 0x1A9C7B0;
constexpr Address get_core = 0x1A98080;
constexpr Address create_sound = 0x1997740;
constexpr Address play_sound = 0x199B0F0;
constexpr Address channel_position = 0x19A3F50;
constexpr Address channel_range = 0x19A4BC0;
constexpr Address channel_volume = 0x19A6470;
constexpr Address channel_pause = 0x19A5E50;
constexpr unsigned sample_count = 2880;
constexpr unsigned rate = 24000;
constexpr float max_range = 2.8f;
constexpr float bumper = 2.15f;

const FH2ModApi* platform;
FH2Mod* owner;
Address base;
int (*original_update)(void*);
struct alignas(16) Bounds {
    Vector min;
    float min_padding{};
    Vector max;
    float max_padding{};
};
using PolygonQuery = int (*)(void*, const Bounds*, int, const void**, const void**, std::uint8_t);
void (*original_destroy_world)(void*);
bool terrain_available{};
std::mutex world_mutex;
Address reported_world{};
std::uint64_t last_terrain_log{};
void* core{};
void* sound{};
bool available{};
bool audio_failed{};
std::array<unsigned char, 44 + 2 * sample_count> wav{};
std::mutex queue_mutex;
struct Request {
    Vector pos{};
    std::uint64_t time{};
};
std::array<Request, 2> queue;
std::array<std::uint64_t, 2> due{};
const void* local_car{};
bool parking_armed{};
std::uint64_t last_probe{};

template<typename T>
T fn(Address rva) { return reinterpret_cast<T>(base + rva); }

template<typename T>
T read(Address at, Address offset) { return *reinterpret_cast<const T*>(at + offset); }

void make_beep() {
    const auto put32 = [](std::size_t offset, std::uint32_t value) { std::memcpy(wav.data() + offset, &value, 4); };
    const auto put16 = [](std::size_t offset, std::uint16_t value) { std::memcpy(wav.data() + offset, &value, 2); };
    std::memcpy(wav.data(), "RIFF", 4);
    put32(4, static_cast<unsigned>(wav.size() - 8));
    std::memcpy(wav.data() + 8, "WAVEfmt ", 8);
    put32(16, 16);
    put16(20, 1);
    put16(22, 1);
    put32(24, rate);
    put32(28, 2 * rate);
    put16(32, 2);
    put16(34, 16);
    std::memcpy(wav.data() + 36, "data", 4);
    put32(40, 2 * sample_count);
    for (unsigned i = 0; i < sample_count; ++i) {
        const auto t = static_cast<float>(i) / rate;
        const auto phase = 2.0f * 3.14159265f * 1120.0f * t;
        const auto envelope = std::clamp(std::min(t / 0.007f, (0.12f - t) / 0.018f), 0.0f, 1.0f);
        const auto sample = static_cast<std::int16_t>(11000.0f * envelope *
            (std::sin(phase) + 0.16f * std::sin(phase * 2.0f)));
        put16(44 + 2 * i, static_cast<std::uint16_t>(sample));
    }
}

bool play(void* studio, Vector pos) {
    __try {
        if (!core && fn<int (*)(void*, void**)>(get_core)(studio, &core) != 0) return false;
        if (!sound) {
            alignas(8) unsigned char info[0xD8]{};
            const std::uint32_t fields[]{sizeof info, static_cast<unsigned>(wav.size())};
            std::memcpy(info, fields, sizeof fields);
            constexpr unsigned mode = 0x10 | 0x100 | 0x800 | 0x80000;
            if (fn<int (*)(void*, const void*, unsigned, void*, void**)>(create_sound)(
                    core, wav.data(), mode, info, &sound) != 0) return false;
        }
        void* channel{};
        if (fn<int (*)(void*, void*, void*, bool, void**)>(play_sound)(core, sound, nullptr, true, &channel) || !channel)
            return false;
        fn<int (*)(void*, const Vector*, const Vector*, const Vector*)>(channel_position)(channel, &pos, nullptr, nullptr);
        fn<int (*)(void*, float, float)>(channel_range)(channel, 2.5f, 24.0f);
        fn<int (*)(void*, float)>(channel_volume)(channel, 0.55f);
        return fn<int (*)(void*, bool)>(channel_pause)(channel, false) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int update_audio(void* studio) {
    const auto result = original_update(studio);
    std::array<Request, 2> requests{};
    {
        std::unique_lock lock(queue_mutex, std::try_to_lock);
        if (!lock) return result;
        requests.swap(queue);
    }
    const auto now = GetTickCount64();
    for (const auto& next : requests) {
        if (!next.time || now - next.time > 160) continue;
        if (!play(studio, next.pos) && !audio_failed) {
            audio_failed = true;
            platform->log(owner, "Parking sensor sound could not play through FMOD.");
        }
    }
    return result;
}

bool pose(Address state, Vector& position, Vector& forward) {
    __try {
        const auto dynamics = state - 0x3A0;
        position = read<Vector>(dynamics, 0x10);
        forward = read<Vector>(dynamics, 0x40);
        const auto length = forward.dot(forward);
        return std::isfinite(position.dot(position)) && length > 0.8f && length < 1.2f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct Scan {
    const void* car;
    Vector position;
    Vector forward;
    std::array<float, 2> gap{max_range, max_range};
};

Vector cross(Vector a, Vector b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float obstacle_distance(Vector start, Vector direction, Vector a, Vector b, Vector c) {
    const auto ab = b - a;
    const auto ac = c - a;
    const auto normal = cross(ab, ac);
    // Ignore road and other surfaces inclined less than roughly 45 degrees.
    constexpr float miss = max_range + 0.18f;
    if (normal.y * normal.y >= 0.5f * normal.dot(normal)) return miss;
    const auto p = cross(direction, ac);
    const auto det = ab.dot(p);
    if (std::abs(det) < 0.00001f) return miss;
    const auto offset = start - a;
    const auto u = offset.dot(p) / det;
    const auto q = cross(offset, ab);
    const auto v = direction.dot(q) / det;
    const auto distance = ac.dot(q) / det;
    return u >= 0.0f && v >= 0.0f && u + v <= 1.0f && distance >= 0.0f ? distance : miss;
}

float scan_terrain_end(void* provider, const Scan& scan, float sign) {
    const auto direction = scan.forward * sign;
    auto lateral = cross({0, 1, 0}, direction);
    const auto length = lateral.dot(lateral);
    if (length < 0.1f) return max_range;
    lateral = lateral * (0.72f / std::sqrt(length));
    const auto start = scan.position + direction * (bumper - 0.18f);
    const auto finish = start + direction * (max_range + 0.18f);
    const Bounds bounds{
        {std::min(start.x, finish.x) - std::abs(lateral.x) - 0.02f,
         std::min(start.y, finish.y) + 0.13f,
         std::min(start.z, finish.z) - std::abs(lateral.z) - 0.02f},
        0.0f,
        {std::max(start.x, finish.x) + std::abs(lateral.x) + 0.02f,
         std::max(start.y, finish.y) + 0.60f,
         std::max(start.z, finish.z) + std::abs(lateral.z) + 0.02f}
    };
    constexpr int capacity = 384;
    std::array<const void*, capacity> polygons;
    std::array<const void*, capacity> vertex_tables;
    const auto count = fn<PolygonQuery>(query_world_polygons)(provider, &bounds, capacity,
        polygons.data(), vertex_tables.data(), 0);
    float gap = max_range + 0.18f;
    for (int i = 0; i < std::min(count, capacity); ++i) {
        const auto polygon = reinterpret_cast<Address>(polygons[i]);
        const auto vertices = reinterpret_cast<Address>(vertex_tables[i]);
        if (!polygon || !vertices) continue;
        const auto a = read<Vector>(vertices, 16ull * read<unsigned>(polygon, 4));
        const auto b = read<Vector>(vertices, 16ull * read<unsigned>(polygon, 8));
        const auto c = read<Vector>(vertices, 16ull * read<unsigned>(polygon, 12));
        for (const float height : {0.15f, 0.42f, 0.58f}) {
            for (const float across : {-1.0f, 0.0f, 1.0f}) {
                const auto ray = start + Vector{0.0f, height, 0.0f} + lateral * across;
                const auto distance = obstacle_distance(ray, direction, a, b, c);
                gap = std::min(gap, distance);
            }
        }
    }
    return std::max(0.0f, gap - 0.18f);
}

Address driving_world() {
    __try {
        const auto manager = read<Address>(base, track_manager);
        if (!manager) return 0;
        const auto simulation = read<Address>(manager, 0x18);
        if (!simulation || read<Address>(simulation, 0) != base + simulation_vtable) return 0;
        const auto world = read<Address>(simulation, 0x328);
        return world && read<Address>(world, 0) == base + playable_world_vtable ? world : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void unregister_world(void* world) {
    std::lock_guard lock(world_mutex);
    const auto address = reinterpret_cast<Address>(world);
    if (reported_world == address) reported_world = 0;
    original_destroy_world(world);
}

void scan_terrain(Scan& scan, bool rear, bool front, std::uint64_t now) {
    std::unique_lock lock(world_mutex, std::try_to_lock);
    if (!lock) return;
    const auto world = driving_world();
    if (!world) return;
    const auto provider = world + world_polygon_provider;
    if (read<Address>(provider, 0) != base + world_polygon_vtable) return;

    if (reported_world != world) {
        reported_world = world;
        platform->log(owner, "Parking sensors querying active driving-world collision geometry.");
    }
    const auto rear_gap = rear ? scan_terrain_end(reinterpret_cast<void*>(provider), scan, -1.0f) : max_range;
    const auto front_gap = front ? scan_terrain_end(reinterpret_cast<void*>(provider), scan, 1.0f) : max_range;
    if ((rear_gap < max_range || front_gap < max_range) && now - last_terrain_log >= 5000) {
        last_terrain_log = now;
        platform->log(owner, "Parking sensors detected terrain.");
    }
    scan.gap[0] = std::min(scan.gap[0], rear_gap);
    scan.gap[1] = std::min(scan.gap[1], front_gap);
}

void scan_car(const void* car, int, void* user) {
    auto& scan = *static_cast<Scan*>(user);
    if (car == scan.car) return;
    const auto state = read<Address>(reinterpret_cast<Address>(car), 0x4C08);
    if (!state) return;
    Vector position{}, forward{};
    if (!pose(state, position, forward)) return;
    const auto difference = position - scan.position;
    const auto ahead = difference.dot(scan.forward);
    const auto lateral = difference - scan.forward * ahead;
    if (std::abs(ahead) < 0.2f || lateral.dot(lateral) > 1.55f * 1.55f) return;
    const auto length_in_path = bumper * std::abs(scan.forward.dot(forward)) + 0.9f;
    const auto gap = std::max(0.0f, std::abs(ahead) - bumper - length_in_path);
    auto& closest = scan.gap[ahead < 0.0f ? 0 : 1];
    closest = std::min(gap, closest);
}

} // namespace

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base) {
    platform = api;
    owner = mod;
    base = reinterpret_cast<Address>(game_base);
    make_beep();
    auto* hook = api->hook_function(mod, "Engine Control: parking sensor audio",
        reinterpret_cast<void*>(base + studio_update), reinterpret_cast<void*>(&update_audio),
        reinterpret_cast<void**>(&original_update));
    available = hook && api->enable_hooks(mod, hook);
    if (available) {
        auto* remove = api->hook_function(mod, "Engine Control: release parking collision world",
            reinterpret_cast<void*>(base + destroy_world), reinterpret_cast<void*>(&unregister_world),
            reinterpret_cast<void**>(&original_destroy_world));
        terrain_available = remove && api->enable_hooks(mod, remove);
    }
    return available;
}

namespace {
engine_telemetry::Snapshot parking_reading;
}

void read_telemetry(engine_telemetry::Snapshot& snapshot) {
    snapshot.parkingMode = parking_reading.parkingMode;
    snapshot.parkingFrontActive = parking_reading.parkingFrontActive;
    snapshot.parkingRearActive = parking_reading.parkingRearActive;
    snapshot.parkingFrontGap = parking_reading.parkingFrontGap;
    snapshot.parkingRearGap = parking_reading.parkingRearGap;
}

void observe(const CarSample* sample) {
    if (!available) return;
    const auto now = GetTickCount64();
    const auto car = sample ? sample->car : nullptr;
    if (car != local_car) {
        parking_armed = false;
        parking_reading = {};
        last_probe = 0;
        due.fill(0);
        local_car = car;
    }
    const auto mode = settings::vehicle_option(settings::VehicleOption::parking_sensors);
    parking_reading.parkingMode = mode;
    constexpr float speed_limit = 15.0f / 3.6f;
    if (!mode || !sample || !(std::abs(sample->speed) <= speed_limit) ||
        !native_ignition::in_local_free_roam(*sample)) {
        parking_armed = false;
        parking_reading.parkingFrontActive = false;
        parking_reading.parkingRearActive = false;
        parking_reading.parkingFrontGap = -1;
        parking_reading.parkingRearGap = -1;
        return;
    }
    const auto state = reinterpret_cast<Address>(sample->state);
    const auto gear = read<std::uint8_t>(state - 0x3A0, 0xE40);
    const bool rear = gear == 0;
    if (rear) parking_armed = true;
    const bool front = mode == 2 && parking_armed && (rear || gear == 1);
    if (!parking_reading.parkingRearActive || !rear) parking_reading.parkingRearGap = -1;
    if (!parking_reading.parkingFrontActive || !front) parking_reading.parkingFrontGap = -1;
    parking_reading.parkingRearActive = rear;
    parking_reading.parkingFrontActive = front;
    if ((!rear && !front) || now - last_probe < 65) return;
    last_probe = now;

    Scan scan{sample->car};
    if (!pose(state, scan.position, scan.forward)) return;
    visit_player_car_roster(reinterpret_cast<void*>(base), scan_car, &scan);
    if (terrain_available) scan_terrain(scan, rear, front, now);
    parking_reading.parkingRearGap = rear && scan.gap[0] < max_range ? scan.gap[0] : -1;
    parking_reading.parkingFrontGap = front && scan.gap[1] < max_range ? scan.gap[1] : -1;
    std::lock_guard lock(queue_mutex);
    for (unsigned end = 0; end < 2; ++end) {
        if (!(end == 0 ? rear : front) || now < due[end] || scan.gap[end] >= max_range) continue;
        const auto offset = end == 0 ? -bumper : bumper;
        queue[end] = {scan.position + scan.forward * offset, now};
        const auto gap = scan.gap[end];
        due[end] = now + static_cast<std::uint64_t>(gap < 0.32f ? 120.0f : 170.0f + 240.0f * gap);
    }
}

} // namespace engine_control::parking_sensors
