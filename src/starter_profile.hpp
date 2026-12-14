#pragma once

#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <limits>
#include <vector>

namespace engine_control {

struct EngineTraits {
    int cylinders;
    int displacement_cc;
    int year;
    bool rotary;
};

struct StarterProfile {
    int stream;
    EngineTraits engine;
    std::uint64_t audible_end_ms = 1000;
};

inline bool valid_traits(const EngineTraits& traits) {
    return traits.cylinders >= 1 && traits.cylinders <= 19 &&
           traits.displacement_cc >= 100 && traits.displacement_cc < 25000 &&
           traits.year >= 1885 && traits.year <= 2099;
}

inline const StarterProfile* match_starter(const EngineTraits& engine,
                                           const std::vector<StarterProfile>& profiles) {
    if (!valid_traits(engine)) return nullptr;
    const StarterProfile* best = nullptr;
    int best_score = std::numeric_limits<int>::max();
    for (const auto& profile : profiles) {
        const auto& cue = profile.engine;
        if (!valid_traits(cue) || engine.rotary != cue.rotary) continue;
        const int cylinder_penalty = 10000 * std::abs(engine.cylinders - cue.cylinders);
        const int displacement_penalty = 1000 * std::abs(engine.displacement_cc - cue.displacement_cc)
                                         / std::max(engine.displacement_cc, cue.displacement_cc);
        const int era_penalty = 8 * std::abs(engine.year - cue.year);
        const int score = cylinder_penalty + displacement_penalty + era_penalty;
        if (score < best_score || (score == best_score && best && profile.stream < best->stream)) {
            best = &profile;
            best_score = score;
        }
    }
    return best;
}

} // namespace engine_control
