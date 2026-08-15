// controller_probe.cpp — read-only SDL2 game-controller diagnostics.
//
// Build this against the same SDL2 used by the game, then run it from a
// console.  It does not create a window or write configuration; it reports the
// raw joystick surface and SDL's standardized GameController mapping.

#define SDL_MAIN_HANDLED
#include <SDL.h>

#include <cstdio>

namespace {

const char* controller_type_name(SDL_GameControllerType type) {
    switch (type) {
        case SDL_CONTROLLER_TYPE_XBOX360: return "xbox360";
        case SDL_CONTROLLER_TYPE_XBOXONE: return "xboxone";
        case SDL_CONTROLLER_TYPE_PS3: return "ps3";
        case SDL_CONTROLLER_TYPE_PS4: return "ps4";
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: return "switch-pro";
#if SDL_VERSION_ATLEAST(2, 0, 14)
        case SDL_CONTROLLER_TYPE_PS5: return "ps5";
        case SDL_CONTROLLER_TYPE_AMAZON_LUNA: return "amazon-luna";
        case SDL_CONTROLLER_TYPE_GOOGLE_STADIA: return "google-stadia";
#endif
#if SDL_VERSION_ATLEAST(2, 0, 16)
        case SDL_CONTROLLER_TYPE_NVIDIA_SHIELD: return "nvidia-shield";
#endif
#if SDL_VERSION_ATLEAST(2, 0, 14)
        case SDL_CONTROLLER_TYPE_VIRTUAL: return "virtual";
#endif
#if SDL_VERSION_ATLEAST(2, 24, 0)
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
            return "switch-joycon-left";
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
            return "switch-joycon-right";
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
            return "switch-joycon-pair";
#endif
        case SDL_CONTROLLER_TYPE_UNKNOWN: return "unknown";
        case SDL_CONTROLLER_TYPE_MAX: return "invalid";
    }
    return "other";
}

void print_guid(SDL_JoystickGUID guid, char (&out)[33]) {
    SDL_JoystickGetGUIDString(guid, out, static_cast<int>(sizeof(out)));
}

void print_joystick_surface(SDL_Joystick* joystick) {
    if (!joystick) return;
    std::printf("  raw axes=%d buttons=%d hats=%d balls=%d\n",
                SDL_JoystickNumAxes(joystick),
                SDL_JoystickNumButtons(joystick),
                SDL_JoystickNumHats(joystick),
                SDL_JoystickNumBalls(joystick));
    for (int axis = 0; axis < SDL_JoystickNumAxes(joystick); ++axis)
        std::printf("    axis[%d]=%d\n", axis,
                    static_cast<int>(SDL_JoystickGetAxis(joystick, axis)));
    for (int hat = 0; hat < SDL_JoystickNumHats(joystick); ++hat)
        std::printf("    hat[%d]=0x%02x\n", hat,
                    static_cast<unsigned>(SDL_JoystickGetHat(joystick, hat)));
}

}  // namespace

int main() {
    SDL_SetMainReady();
    SDL_SetHintWithPriority("SDL_JOYSTICK_HIDAPI_PS5", "1",
                            SDL_HINT_DEFAULT);

    SDL_version compiled{};
    SDL_version linked{};
    SDL_VERSION(&compiled);
    SDL_GetVersion(&linked);
    std::printf("SDL compiled=%u.%u.%u linked=%u.%u.%u\n",
                compiled.major, compiled.minor, compiled.patch,
                linked.major, linked.minor, linked.patch);

    if (SDL_Init(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER |
                 SDL_INIT_SENSOR) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_JoystickUpdate();

    const int count = SDL_NumJoysticks();
    std::printf("SDL_NumJoysticks=%d\n", count);
    for (int index = 0; index < count; ++index) {
        char guid[33] = {};
        print_guid(SDL_JoystickGetDeviceGUID(index), guid);
        const bool mapped = SDL_IsGameController(index) == SDL_TRUE;
        std::printf("device[%d] name=\"%s\" guid=%s instance=%d "
                    "vendor=%04x product=%04x version=%04x "
                    "is_game_controller=%s\n",
                    index,
                    SDL_JoystickNameForIndex(index)
                        ? SDL_JoystickNameForIndex(index) : "unknown",
                    guid,
                    static_cast<int>(SDL_JoystickGetDeviceInstanceID(index)),
                    static_cast<unsigned>(SDL_JoystickGetDeviceVendor(index)),
                    static_cast<unsigned>(SDL_JoystickGetDeviceProduct(index)),
                    static_cast<unsigned>(SDL_JoystickGetDeviceProductVersion(index)),
                    mapped ? "yes" : "no");

        if (mapped) {
            SDL_GameController* controller = SDL_GameControllerOpen(index);
            if (!controller) {
                std::printf("  GameControllerOpen failed: %s\n", SDL_GetError());
                continue;
            }
            std::printf("  controller name=\"%s\" type=%s attached=%s\n",
                        SDL_GameControllerName(controller)
                            ? SDL_GameControllerName(controller) : "unknown",
                        controller_type_name(
                            SDL_GameControllerGetType(controller)),
                        SDL_GameControllerGetAttached(controller)
                            ? "yes" : "no");
            char* mapping = SDL_GameControllerMapping(controller);
            std::printf("  mapping=%s\n", mapping ? mapping : "(none)");
            SDL_free(mapping);
            print_joystick_surface(
                SDL_GameControllerGetJoystick(controller));
            std::printf("  standardized leftx=%d lefty=%d "
                        "a=%u b=%u back=%u start=%u "
                        "dpad=%u%u%u%u shoulders=%u%u\n",
                        static_cast<int>(SDL_GameControllerGetAxis(
                            controller, SDL_CONTROLLER_AXIS_LEFTX)),
                        static_cast<int>(SDL_GameControllerGetAxis(
                            controller, SDL_CONTROLLER_AXIS_LEFTY)),
                        SDL_GameControllerGetButton(
                            controller, SDL_CONTROLLER_BUTTON_A),
                        SDL_GameControllerGetButton(
                            controller, SDL_CONTROLLER_BUTTON_B),
                        SDL_GameControllerGetButton(
                            controller, SDL_CONTROLLER_BUTTON_BACK),
                        SDL_GameControllerGetButton(
                            controller, SDL_CONTROLLER_BUTTON_START),
                        SDL_GameControllerGetButton(
                            controller, SDL_CONTROLLER_BUTTON_DPAD_UP),
                        SDL_GameControllerGetButton(
                            controller, SDL_CONTROLLER_BUTTON_DPAD_DOWN),
                        SDL_GameControllerGetButton(
                            controller, SDL_CONTROLLER_BUTTON_DPAD_LEFT),
                        SDL_GameControllerGetButton(
                            controller, SDL_CONTROLLER_BUTTON_DPAD_RIGHT),
                        SDL_GameControllerGetButton(
                            controller, SDL_CONTROLLER_BUTTON_LEFTSHOULDER),
                        SDL_GameControllerGetButton(
                            controller, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER));
            SDL_GameControllerClose(controller);
        } else {
            SDL_Joystick* joystick = SDL_JoystickOpen(index);
            if (!joystick) {
                std::printf("  JoystickOpen failed: %s\n", SDL_GetError());
                continue;
            }
            print_joystick_surface(joystick);
            SDL_JoystickClose(joystick);
        }
    }

    SDL_Quit();
    return 0;
}
