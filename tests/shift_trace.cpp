#include "shift_trace.hpp"

using namespace engine_control;

int main() {
    ShiftTrace trace;
    ShiftFrame before{};
    if (trace.observe({100, 5500, 25, 1, 3}, before)) return 1;
    if (trace.observe({116, 5600, 26, 1, 3}, before)) return 2;
    if (!trace.observe({132, 4400, 26, 1, 4}, before) ||
        before.rpm != 5600 || before.gear != 3 || before.time != 116) return 3;
    if (trace.observe({500, 3000, 24, 0, 3}, before)) return 4;
    if (!trace.observe({516, 3800, 23, 0, 2}, before) || before.gear != 3) return 5;
    trace.reset();
    if (trace.observe({532, 2800, 12, 0, 1}, before)) return 6;
    if (trace.observe({548, 1000, 0, 0, 0}, before)) return 7;
    return trace.observe({564, 1800, 1, 1, 1}, before) ? 8 : 0;
}
