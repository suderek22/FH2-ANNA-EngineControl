#include "ignition_timing.hpp"

using namespace engine_control;

int main() {
    constexpr IgnitionTiming off{IgnitionPhase::off, 1000};
    static_assert(!off.can_start(2499) && off.can_start(2500));
    static_assert(!off.can_start(999) && off.elapsed(999) == 0);
    static_assert(!off.crank_complete(5000));

    constexpr IgnitionTiming crank{IgnitionPhase::cranking, 2500};
    static_assert(!crank.can_start(5000) && !crank.crank_complete(3149) && crank.crank_complete(3150));
    static_assert(!crank.should_prime_idle(5000, 0));
    static_assert(!off.should_prime_idle(5000, 1000));
    static_assert(!crank.should_prime_idle(2629, 437) && crank.should_prime_idle(2630, 437));
    static_assert(!crank.should_prime_idle(2749, 1000) && crank.should_prime_idle(2750, 1000));
    static_assert(crank.should_prime_idle(2750, 1000) && !crank.crank_complete(2750));
    static_assert(!crank.should_prime_idle(2709, 790) && crank.should_prime_idle(2710, 790));
    constexpr auto encoded = IgnitionTiming::unpack(crank.pack());
    static_assert(encoded.phase == crank.phase && encoded.since == crank.since);

    constexpr IgnitionTiming catching{IgnitionPhase::catching, 3150};
    if (crank.animation(2499, crank_ms) != 0 || crank.animation(2825, crank_ms) != 0.5f ||
        crank.animation(3150, crank_ms) != 1 || crank.animation(3200, crank_ms) != 1) return 1;
    if (catching.animation(3150, catch_ms) != 0 || catching.animation(3500, catch_ms) != 1) return 2;
    return off.animation(1300, shutdown_gauge_ms) == 0.5f ? 0 : 3;
}
