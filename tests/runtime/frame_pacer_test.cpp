#include "host_platform.h"

#include <cstdio>
#include <cstdlib>

namespace {

void check(bool condition, const char* message) {
    if (condition) return;
    std::fprintf(stderr, "frame_pacer_tests: %s\n", message);
    std::exit(1);
}

}  // namespace

int main() {
    gbarecomp::FramePacer pacer;
    check(pacer.speed_multiplier() == 1 && !pacer.uncapped(),
          "pacer did not start at native speed");

    pacer.set_speed_multiplier(4);
    check(pacer.speed_multiplier() == 4 && !pacer.uncapped(),
          "paced fast-forward multiplier was not retained");

    pacer.set_speed_multiplier(999);
    check(pacer.speed_multiplier() ==
              gbarecomp::FramePacer::kMaxSpeedMultiplier,
          "unsafe multiplier was not clamped");

    pacer.set_speed_multiplier(0);
    check(pacer.speed_multiplier() == 0 && pacer.uncapped(),
          "explicit Unlimited did not uncap the pacer");

    // This is the exact release path used by a held keyboard key or trigger.
    pacer.set_speed_multiplier(1);
    check(pacer.speed_multiplier() == 1 && !pacer.uncapped(),
          "releasing fast-forward did not restore native speed");

    pacer.set_speed_multiplier(-1);
    check(pacer.speed_multiplier() == 1,
          "negative config did not fail safe to native speed");

    pacer.set_uncapped(true);
    check(pacer.uncapped(), "legacy uncapped adapter did not select Unlimited");
    pacer.set_uncapped(false);
    check(pacer.speed_multiplier() == 1,
          "legacy uncapped adapter did not restore native speed");

    std::puts("frame_pacer_tests: all cases passed");
    return 0;
}
