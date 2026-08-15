#include "function_observer_registry.h"
#include "native_mod_hooks.h"
#include "runtime_arm.h"

#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

namespace {

using gbarecomp::NativeModGuestCall;
using gbarecomp::NativeModGuestCallResult;
using gbarecomp::native_mod_call_trusted_thumb;

int g_debug_entries = 0;
int g_mod_entries = 0;
int g_frames_a = 0;
int g_frames_b = 0;
uint64_t g_last_frame = 0;
int g_resets = 0;
int g_state_loads = 0;
NativeModGuestCallResult g_guest_call_result =
    NativeModGuestCallResult::NotFrameCallback;
std::array<std::uint32_t, 4> g_guest_call_registers{};

extern "C" void native_mod_guest_call_test_reset(void);
extern "C" std::uint32_t native_mod_guest_call_test_stack_word(
    std::uint32_t index);

void debug_entry(uint32_t) { ++g_debug_entries; }
void mod_entry(uint32_t) { ++g_mod_entries; }
void frame_a(uint64_t frame) {
    ++g_frames_a;
    g_last_frame = frame;
}
void frame_b(uint64_t frame) {
    ++g_frames_b;
    g_last_frame = frame;
}
void reset_callback() { ++g_resets; }
void state_loaded_callback() { ++g_state_loads; }
void guest_call_callback(uint64_t) {
    const std::array<std::uint32_t, 2> stack = {11u, 13u};
    NativeModGuestCall call{};
    call.thumb_entry = 0x08001001u;
    call.registers = {5u, 7u, 0u, 0u};
    call.stack_arguments = stack.data();
    call.stack_argument_count = static_cast<std::uint32_t>(stack.size());
    g_guest_call_result = native_mod_call_trusted_thumb(
        call, &g_guest_call_registers);
}

int fail(const std::string& message) {
    std::cerr << "FAIL: " << message << '\n';
    return 1;
}

}  // namespace

int main() {
    using namespace gbarecomp;

    reset_function_observers();
    reset_native_mod_hooks();
    native_mod_guest_call_test_reset();

    NativeModGuestCall outside_call{};
    outside_call.thumb_entry = 0x08001001u;
    if (native_mod_call_trusted_thumb(outside_call) !=
        NativeModGuestCallResult::NotFrameCallback) {
        return fail("guest call was allowed outside the frame callback");
    }

    // An independent debug observer models ws_sidecar/ws_provenance. Native
    // plan resets must leave it alive.
    const FunctionObserverToken debug =
        register_function_observer(&debug_entry);
    const NativeModHookToken entry =
        register_native_mod_function_observer(&mod_entry);
    const NativeModHookToken fa =
        register_native_mod_frame_callback(&frame_a);
    const NativeModHookToken fb =
        register_native_mod_frame_callback(&frame_b);
    const NativeModHookToken reset =
        register_native_mod_reset_callback(&reset_callback);
    const NativeModHookToken loaded =
        register_native_mod_state_loaded_callback(&state_loaded_callback);
    const NativeModHookToken guest =
        register_native_mod_frame_callback(&guest_call_callback);
    if (!debug || !entry || !fa || !fb || !reset || !loaded || !guest)
        return fail("one or more native hooks failed to register");

    g_runtime_fn_entry_hook(0x08001234u);
    if (g_debug_entries != 1 || g_mod_entries != 1)
        return fail("native function observer did not multiplex with debug");

    if (!native_mod_has_frame_callbacks())
        return fail("frame fast-path flag stayed false");
    const ArmCpuState cpu_before_guest_call = g_cpu;
    native_mod_dispatch_frame(77);
    if (g_frames_a != 1 || g_frames_b != 1 || g_last_frame != 77)
        return fail("frame callbacks did not receive the VBlank index");
    if (g_guest_call_result != NativeModGuestCallResult::Ok ||
        g_guest_call_registers !=
            std::array<std::uint32_t, 4>{36u, 0xCAFEBABEu,
                                         0xA55AA55Au, 0x13579BDFu}) {
        return fail("trusted guest call did not receive or return ABI values");
    }
    if (native_mod_guest_call_test_stack_word(0u) != 0x11223344u ||
        native_mod_guest_call_test_stack_word(1u) != 0x55667788u) {
        return fail("trusted guest call did not restore guest stack words");
    }
    if (std::memcmp(&g_cpu, &cpu_before_guest_call, sizeof(g_cpu)) != 0)
        return fail("trusted guest call did not restore CPU state");
    if (g_runtime_resume_pc != 0x08002000u)
        return fail("trusted guest call did not restore resume state");
    native_mod_notify_reset();
    native_mod_notify_state_loaded();
    if (g_resets != 1 || g_state_loads != 1)
        return fail("lifecycle callbacks crossed event kinds");

    if (!unregister_native_mod_hook(fa))
        return fail("frame callback token could not be removed");
    native_mod_dispatch_frame(78);
    if (g_frames_a != 1 || g_frames_b != 2 || g_last_frame != 78)
        return fail("removed frame callback still fired");

    reset_native_mod_hooks();
    if (native_mod_has_frame_callbacks())
        return fail("native reset retained frame callbacks");
    g_runtime_fn_entry_hook(0x08005678u);
    if (g_debug_entries != 2 || g_mod_entries != 1)
        return fail("native reset removed debug observer or retained mod observer");
    native_mod_notify_reset();
    native_mod_notify_state_loaded();
    if (g_resets != 1 || g_state_loads != 1)
        return fail("native reset retained lifecycle callbacks");

    if (!unregister_function_observer(debug) || g_runtime_fn_entry_hook)
        return fail("last independent observer did not release dispatcher");

    std::cout << "Native mod hooks: observer, safe-frame, lifecycle, selective "
                 "reset, and unregister passed\n";
    return 0;
}
