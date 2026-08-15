#include "native_mod_hooks.h"

#include "runtime_arm.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace gbarecomp {
namespace {

constexpr std::size_t kHookCapacity = 32;
constexpr std::size_t kNativeGuestCallMaxStackArguments = 2;
constexpr std::size_t kNativeGuestCallMaxReturnStack = 1024;
// Generated return idioms compare the target against the host call-return
// stack before attempting dispatch. This address is therefore never executed;
// it merely tells the generated helper to return to this host call boundary.
constexpr std::uint32_t kNativeGuestCallReturnSentinel = 0x0FFF0001u;

thread_local bool g_native_mod_frame_callback_active = false;
thread_local bool g_native_mod_guest_call_in_progress = false;

class NativeModFrameCallbackScope final {
public:
    NativeModFrameCallbackScope() noexcept
        : previous_(g_native_mod_frame_callback_active) {
        g_native_mod_frame_callback_active = true;
    }

    ~NativeModFrameCallbackScope() {
        g_native_mod_frame_callback_active = previous_;
    }

private:
    bool previous_ = false;
};

class NativeModGuestCallScope final {
public:
    NativeModGuestCallScope() noexcept {
        g_native_mod_guest_call_in_progress = true;
    }

    ~NativeModGuestCallScope() {
        g_native_mod_guest_call_in_progress = false;
    }
};

bool guest_ram_range(std::uint32_t address, std::size_t size) noexcept {
    const std::uint64_t begin = address;
    const std::uint64_t end = begin + size;
    return (begin >= 0x02000000u && end <= 0x02040000u) ||
           (begin >= 0x03000000u && end <= 0x03008000u);
}

uint16_t next_generation(uint16_t& value) noexcept {
    uint16_t result = value++;
    if (result == 0) result = value++;
    if (value == 0) value = 1;
    return result;
}

template <typename Callback>
class CallbackList {
public:
    NativeModHookToken add(NativeModHookKind kind, Callback callback) noexcept {
        if (!callback || size_ == entries_.size()) return {};
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            Entry& entry = entries_[i];
            if (entry.callback) continue;
            entry.callback = callback;
            entry.generation = next_generation(next_generation_);
            ++size_;
            return {kind, static_cast<uint16_t>(i), entry.generation};
        }
        return {};
    }

    bool remove(NativeModHookToken token) noexcept {
        if (!token || token.slot >= entries_.size()) return false;
        Entry& entry = entries_[token.slot];
        if (!entry.callback || entry.generation != token.generation)
            return false;
        entry = {};
        --size_;
        return true;
    }

    void clear() noexcept {
        for (Entry& entry : entries_) entry = {};
        size_ = 0;
    }

    bool empty() const noexcept { return size_ == 0; }

    template <typename Invoke>
    void dispatch(Invoke&& invoke) const noexcept {
        // Snapshot the callbacks so a listener may safely unregister itself or
        // activate another hook without perturbing this dispatch pass.
        std::array<Callback, kHookCapacity> snapshot{};
        std::size_t count = 0;
        for (const Entry& entry : entries_) {
            if (entry.callback) snapshot[count++] = entry.callback;
        }
        for (std::size_t i = 0; i < count; ++i) invoke(snapshot[i]);
    }

private:
    struct Entry {
        Callback callback = nullptr;
        uint16_t generation = 0;
    };

    std::array<Entry, kHookCapacity> entries_{};
    std::size_t size_ = 0;
    uint16_t next_generation_ = 1;
};

struct NativeFunctionEntry {
    FunctionObserverToken observer;
    uint16_t generation = 0;
};

std::array<NativeFunctionEntry, kHookCapacity>& function_entries() noexcept {
    static std::array<NativeFunctionEntry, kHookCapacity> entries{};
    return entries;
}

std::size_t& function_entry_count() noexcept {
    static std::size_t count = 0;
    return count;
}

uint16_t& function_entry_generation() noexcept {
    static uint16_t generation = 1;
    return generation;
}

CallbackList<NativeModFrameCallback>& frame_callbacks() noexcept {
    static CallbackList<NativeModFrameCallback> callbacks;
    return callbacks;
}

CallbackList<NativeModLifecycleCallback>& reset_callbacks() noexcept {
    static CallbackList<NativeModLifecycleCallback> callbacks;
    return callbacks;
}

CallbackList<NativeModLifecycleCallback>& state_loaded_callbacks() noexcept {
    static CallbackList<NativeModLifecycleCallback> callbacks;
    return callbacks;
}

}  // namespace

NativeModHookToken register_native_mod_function_observer(
    FunctionEntryObserver callback) noexcept {
    if (!callback || function_entry_count() == kHookCapacity) return {};
    FunctionObserverToken observer = register_function_observer(callback);
    if (!observer) return {};

    auto& entries = function_entries();
    for (std::size_t i = 0; i < entries.size(); ++i) {
        NativeFunctionEntry& entry = entries[i];
        if (entry.observer) continue;
        entry.observer = observer;
        entry.generation = next_generation(function_entry_generation());
        ++function_entry_count();
        return {NativeModHookKind::FunctionEntry,
                static_cast<uint16_t>(i), entry.generation};
    }

    (void)unregister_function_observer(observer);
    return {};
}

NativeModHookToken register_native_mod_frame_callback(
    NativeModFrameCallback callback) noexcept {
    return frame_callbacks().add(NativeModHookKind::Frame, callback);
}

NativeModHookToken register_native_mod_reset_callback(
    NativeModLifecycleCallback callback) noexcept {
    return reset_callbacks().add(NativeModHookKind::Reset, callback);
}

NativeModHookToken register_native_mod_state_loaded_callback(
    NativeModLifecycleCallback callback) noexcept {
    return state_loaded_callbacks().add(
        NativeModHookKind::StateLoaded, callback);
}

bool unregister_native_mod_hook(NativeModHookToken token) noexcept {
    if (!token) return false;
    switch (token.kind) {
        case NativeModHookKind::FunctionEntry: {
            auto& entries = function_entries();
            if (token.slot >= entries.size()) return false;
            NativeFunctionEntry& entry = entries[token.slot];
            if (!entry.observer || entry.generation != token.generation)
                return false;
            const bool removed = unregister_function_observer(entry.observer);
            entry = {};
            --function_entry_count();
            return removed;
        }
        case NativeModHookKind::Frame:
            return frame_callbacks().remove(token);
        case NativeModHookKind::Reset:
            return reset_callbacks().remove(token);
        case NativeModHookKind::StateLoaded:
            return state_loaded_callbacks().remove(token);
        case NativeModHookKind::Invalid:
            return false;
    }
    return false;
}

bool native_mod_has_frame_callbacks() noexcept {
    return !frame_callbacks().empty();
}

void native_mod_dispatch_frame(uint64_t vblank_index) noexcept {
    frame_callbacks().dispatch(
        [vblank_index](NativeModFrameCallback callback) {
            NativeModFrameCallbackScope scope;
            callback(vblank_index);
        });
}

void native_mod_notify_reset() noexcept {
    reset_callbacks().dispatch(
        [](NativeModLifecycleCallback callback) { callback(); });
}

void native_mod_notify_state_loaded() noexcept {
    state_loaded_callbacks().dispatch(
        [](NativeModLifecycleCallback callback) { callback(); });
}

bool native_mod_guest_call_active() noexcept {
    return g_native_mod_guest_call_in_progress;
}

NativeModGuestCallResult native_mod_call_trusted_thumb(
    const NativeModGuestCall& call,
    std::array<std::uint32_t, 4>* result_registers) noexcept {
    if (!g_native_mod_frame_callback_active)
        return NativeModGuestCallResult::NotFrameCallback;
    if (g_native_mod_guest_call_in_progress)
        return NativeModGuestCallResult::GuestCallAlreadyActive;
    if ((call.thumb_entry & 1u) == 0u ||
        (call.thumb_entry & ~1u) < 0x08000000u ||
        (call.thumb_entry & ~1u) >= 0x0A000000u) {
        return NativeModGuestCallResult::InvalidThumbEntry;
    }
    if (call.stack_argument_count > kNativeGuestCallMaxStackArguments ||
        (call.stack_argument_count != 0u && !call.stack_arguments)) {
        return NativeModGuestCallResult::InvalidStackArguments;
    }
    if (!runtime_has_static_entry(call.thumb_entry & ~1u, 1))
        return NativeModGuestCallResult::MissingStaticEntry;

    // The post-dispatch callback contract excludes IRQ/SVC execution. Preserve
    // this check locally as a fail-closed invariant for future callers.
    const std::uint32_t mode = g_cpu.cpsr & 0x1Fu;
    if (mode != 0x10u && mode != 0x1Fu)
        return NativeModGuestCallResult::UnsafeCpuMode;

    const std::uint32_t saved_depth = runtime_call_stack_depth();
    const std::uint32_t capacity = runtime_call_stack_capacity();
    const std::uint32_t saved_floor = runtime_call_stack_floor();
    const std::uint32_t* live_stack = runtime_call_stack_data();
    if (capacity == 0u || capacity > kNativeGuestCallMaxReturnStack ||
        saved_depth >= capacity || saved_floor > saved_depth ||
        (saved_depth != 0u && !live_stack)) {
        return NativeModGuestCallResult::RuntimeStateUnavailable;
    }

    const std::uint32_t stack_pointer = g_cpu.R[13];
    const std::size_t stack_bytes =
        static_cast<std::size_t>(call.stack_argument_count) * sizeof(uint32_t);
    if ((stack_pointer & 3u) != 0u ||
        !guest_ram_range(stack_pointer, stack_bytes)) {
        return NativeModGuestCallResult::InvalidGuestStack;
    }

    std::array<std::uint32_t, kNativeGuestCallMaxReturnStack> saved_stack{};
    if (saved_depth != 0u)
        std::copy_n(live_stack, saved_depth, saved_stack.begin());
    std::array<std::uint32_t, kNativeGuestCallMaxStackArguments> saved_words{};
    for (std::uint32_t i = 0; i < call.stack_argument_count; ++i)
        saved_words[i] = bus_read_u32(stack_pointer + i * sizeof(uint32_t));

    const ArmCpuState saved_cpu = g_cpu;
    const std::uint32_t saved_resume_pc = g_runtime_resume_pc;
    for (std::uint32_t i = 0; i < call.stack_argument_count; ++i)
        bus_write_u32(stack_pointer + i * sizeof(uint32_t),
                      call.stack_arguments[i]);

    runtime_call_stack_set_floor(saved_depth);
    runtime_call_push_return(kNativeGuestCallReturnSentinel);
    g_cpu.R[0] = call.registers[0];
    g_cpu.R[1] = call.registers[1];
    g_cpu.R[2] = call.registers[2];
    g_cpu.R[3] = call.registers[3];
    g_cpu.R[14] = kNativeGuestCallReturnSentinel;
    g_cpu.R[15] = call.thumb_entry & ~1u;
    g_cpu.cpsr |= CPSR_T_BIT;

    {
        NativeModGuestCallScope call_scope;
        runtime_dispatch(call.thumb_entry);

        // A BIOS SWI deliberately unwinds the generated C call tree to its
        // after-SWI continuation. The ordinary game runner re-dispatches that
        // PC on its next iteration; a synchronous native call must do the same
        // here until its private return frame is consumed. Palette loaders are
        // a common example because they reach CpuSet.
        constexpr std::uint32_t kMaxContinuationDispatches = 256u;
        for (std::uint32_t continuation = 0;
             (g_cpu.R[15] & ~1u) !=
                     (kNativeGuestCallReturnSentinel & ~1u) &&
             runtime_call_stack_depth() > saved_depth &&
             continuation < kMaxContinuationDispatches;
             ++continuation) {
            const bool thumb = (g_cpu.cpsr & CPSR_T_BIT) != 0u;
            if (!runtime_has_static_entry(g_cpu.R[15] & ~1u,
                                          thumb ? 1 : 0)) {
                break;
            }
            runtime_dispatch(g_cpu.R[15]);
        }
    }

    const bool returned = (g_cpu.R[15] & ~1u) ==
                          (kNativeGuestCallReturnSentinel & ~1u);
    const std::array<std::uint32_t, 4> returned_registers = {
        g_cpu.R[0], g_cpu.R[1], g_cpu.R[2], g_cpu.R[3]};

    for (std::uint32_t i = 0; i < call.stack_argument_count; ++i)
        bus_write_u32(stack_pointer + i * sizeof(uint32_t), saved_words[i]);
    runtime_call_stack_restore(saved_stack.data(), saved_depth);
    runtime_call_stack_set_floor(saved_floor);
    g_cpu = saved_cpu;
    g_runtime_resume_pc = saved_resume_pc;

    if (!returned) return NativeModGuestCallResult::DidNotReturn;
    if (result_registers) *result_registers = returned_registers;
    return NativeModGuestCallResult::Ok;
}

void reset_native_mod_hooks() noexcept {
    for (NativeFunctionEntry& entry : function_entries()) {
        if (entry.observer) (void)unregister_function_observer(entry.observer);
        entry = {};
    }
    function_entry_count() = 0;
    frame_callbacks().clear();
    reset_callbacks().clear();
    state_loaded_callbacks().clear();
}

}  // namespace gbarecomp
