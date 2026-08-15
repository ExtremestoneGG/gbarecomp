#pragma once

#include "function_observer_registry.h"

#include <array>
#include <cstdint>

namespace gbarecomp {

// Native mods are statically linked trusted C++ plugins. These hooks never
// load code or interpret scripts. All callbacks run on the game thread and
// must not throw across the runtime boundary.
using NativeModFrameCallback = void (*)(uint64_t vblank_index);
using NativeModLifecycleCallback = void (*)();

enum class NativeModHookKind : uint8_t {
    Invalid = 0,
    FunctionEntry,
    Frame,
    Reset,
    StateLoaded,
};

struct NativeModHookToken {
    static constexpr uint16_t kInvalidSlot = 0xFFFFu;

    NativeModHookKind kind = NativeModHookKind::Invalid;
    uint16_t slot = kInvalidSlot;
    uint16_t generation = 0;

    explicit operator bool() const noexcept {
        return kind != NativeModHookKind::Invalid &&
               slot != kInvalidSlot && generation != 0;
    }
};

// Narrow gateway for a trusted, statically-recompiled Thumb helper. It is
// intentionally not an arbitrary guest-code executor: it may only be used
// synchronously by a native frame callback, only accepts the four AAPCS core
// registers plus two stack words, and restores the interrupted CPU/return
// state before returning. Guest-memory side effects are deliberately kept.
//
// `thumb_entry` is the normal odd GBA function pointer. The target and all of
// its required code must be present in the static dispatch table. There is no
// timeout or sandbox for a helper that loops forever or reaches missing code;
// native plugins must restrict use to audited, short routines.
struct NativeModGuestCall {
    std::uint32_t thumb_entry = 0;
    std::array<std::uint32_t, 4> registers{};
    const std::uint32_t* stack_arguments = nullptr;
    std::uint32_t stack_argument_count = 0;
};

enum class NativeModGuestCallResult : std::uint8_t {
    Ok = 0,
    NotFrameCallback,
    GuestCallAlreadyActive,
    InvalidThumbEntry,
    InvalidStackArguments,
    MissingStaticEntry,
    InvalidGuestStack,
    UnsafeCpuMode,
    RuntimeStateUnavailable,
    DidNotReturn,
};

// Registration is intended for a trusted plugin's activation callback.
// Function observers run in guest function prologues. Frame callbacks are
// different: the runtime forces a VBlank unwind and invokes them only after
// runtime_dispatch has returned, so no generated C frames are live. Reset and
// state-loaded callbacks likewise run at safe host lifecycle boundaries.
NativeModHookToken register_native_mod_function_observer(
    FunctionEntryObserver callback) noexcept;
NativeModHookToken register_native_mod_frame_callback(
    NativeModFrameCallback callback) noexcept;
NativeModHookToken register_native_mod_reset_callback(
    NativeModLifecycleCallback callback) noexcept;
NativeModHookToken register_native_mod_state_loaded_callback(
    NativeModLifecycleCallback callback) noexcept;
bool unregister_native_mod_hook(NativeModHookToken token) noexcept;

// Engine-facing dispatch/lifecycle surface. Mods should not call these.
bool native_mod_has_frame_callbacks() noexcept;
void native_mod_dispatch_frame(uint64_t vblank_index) noexcept;
void native_mod_notify_reset() noexcept;
void native_mod_notify_state_loaded() noexcept;

// Executes one audited Thumb helper. `result_registers`, when non-null,
// receives R0-R3 exactly as the helper returned before the caller's CPU state
// is restored. It is valid only inside NativeModFrameCallback.
NativeModGuestCallResult native_mod_call_trusted_thumb(
    const NativeModGuestCall& call,
    std::array<std::uint32_t, 4>* result_registers = nullptr) noexcept;

// Engine-facing guard used by runtime_should_yield: a synchronous injected
// helper must not be interrupted by a second VBlank unwind.
bool native_mod_guest_call_active() noexcept;

// Clears only native-mod-owned registrations. Independent debug observers
// (including ws_provenance/ws_sidecar) remain registered.
void reset_native_mod_hooks() noexcept;

}  // namespace gbarecomp
