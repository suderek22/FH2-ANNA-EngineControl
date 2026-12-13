#include "starter_profile.hpp"

using namespace engine_control;

int main() {
    const std::vector<StarterProfile> catalog{
        {178, {4, 1275, 1965, false}},
        {72, {4, 1797, 2001, false}},
        {50, {4, 2157, 2009, false}},
        {164, {8, 3999, 2008, false}},
        {143, {8, 7011, 2006, false}},
        {34, {2, 1308, 2011, true}},
    };

    // Model year breaks a tie between cars with otherwise similar profiles.
    const std::vector<StarterProfile> eras{{91, {4, 2000, 1980, false}}, {92, {4, 2000, 2015, false}}};
    const auto* old = match_starter({4, 2000, 1985, false}, eras);
    if (!old || old->stream != 91) return 1;
    const auto* modern = match_starter({4, 2000, 2010, false}, eras);
    if (!modern || modern->stream != 92) return 2;

    const auto* stock = match_starter({4, 1800, 2001, false}, catalog);
    const auto* swapped = match_starter({8, 7000, 2001, false}, catalog);
    if (!stock || stock->stream != 72 || !swapped || swapped->stream != 143) return 3;
    const auto* rotary = match_starter({2, 1308, 2004, true}, catalog);
    if (!rotary || rotary->stream != 34 || match_starter({0, 0, 0, false}, catalog)) return 4;
    return match_starter({2, 1308, 2004, true}, eras) ? 5 : 0;
}
