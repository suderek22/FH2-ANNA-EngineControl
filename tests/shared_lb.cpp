#include "shared_lb.hpp"

using namespace engine_control;

int main() {
    SharedLb lb;
    if (lb.update(true, 100).nitro || lb.update(false, 150).cruise != CruisePress::none ||
        lb.update(false, 449).cruise != CruisePress::none ||
        lb.update(false, 450).cruise != CruisePress::single) return 1;
    if (lb.update(true, 1000).nitro || lb.update(false, 1050).cruise != CruisePress::none ||
        lb.update(true, 1200).cruise != CruisePress::none ||
        lb.update(false, 1250).cruise != CruisePress::double_press) return 2;
    if (lb.update(true, 2000).nitro || lb.update(true, 2499).nitro ||
        !lb.update(true, 2500).nitro || lb.update(false, 2600).cruise != CruisePress::none) return 3;
    if (lb.update(true, 3000).nitro || lb.update(false, 3400).cruise != CruisePress::single) return 4;
    if (lb.update(true, 4000).nitro || lb.update(false, 4050).cruise != CruisePress::none ||
        lb.update(true, 4200).nitro || lb.update(true, 4700).cruise != CruisePress::single ||
        lb.update(false, 4800).cruise != CruisePress::none) return 5;
    if (lb.update(true, 5000).nitro || lb.update(false, 5050).cruise != CruisePress::none ||
        lb.update(true, 5400).cruise != CruisePress::single ||
        lb.update(false, 5450).cruise != CruisePress::none ||
        lb.update(false, 5750).cruise != CruisePress::single) return 6;
    lb.update(true, 6000);
    lb.reset();
    if (lb.update(false, 6600).cruise != CruisePress::none) return 7;
    return 0;
}
