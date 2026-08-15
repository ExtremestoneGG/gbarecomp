#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace gbarecomp {

// A function observer runs immediately before the first guest instruction of
// a recompiled function. Callbacks execute on the game thread and must be
// short, non-throwing, and must not mutate the registry while it is dispatching.
using FunctionEntryObserver = void (*)(uint32_t entry_pc);

struct FunctionObserverToken {
    static constexpr uint16_t kInvalidSlot = 0xFFFFu;

    uint16_t slot = kInvalidSlot;
    uint16_t generation = 0;

    explicit operator bool() const noexcept {
        return slot != kInvalidSlot && generation != 0;
    }
};

// Fixed-capacity, allocation-free fan-out for recompiled function entries.
// The runtime is single-threaded; registration/removal belongs at safe host
// boundaries (plugin activation, reset, or post-dispatch lifecycle callbacks).
class FunctionObserverRegistry final {
public:
    static constexpr std::size_t kCapacity = 64;

    FunctionObserverToken add(FunctionEntryObserver observer) noexcept;
    bool remove(FunctionObserverToken token) noexcept;
    void clear() noexcept;
    void notify(uint32_t entry_pc) const noexcept;

    bool empty() const noexcept { return size_ == 0; }
    std::size_t size() const noexcept { return size_; }

private:
    struct Entry {
        FunctionEntryObserver observer = nullptr;
        uint16_t generation = 0;
    };

    std::array<Entry, kCapacity> entries_{};
    std::size_t size_ = 0;
    uint16_t next_generation_ = 1;
};

// Process-global registry used by generated code. The wrapper functions also
// maintain the legacy g_runtime_fn_entry_hook ABI: an already-installed
// singleton probe is adopted as the first listener, then a tiny dispatcher is
// installed in its place. Old probes therefore keep working while new native
// mods and the widescreen sidecar can observe the same entry concurrently.
FunctionObserverRegistry& function_observer_registry() noexcept;
FunctionObserverToken register_function_observer(
    FunctionEntryObserver observer) noexcept;
bool unregister_function_observer(FunctionObserverToken token) noexcept;

// Compatibility spelling for old singleton-style debug probes. New code may
// use register_function_observer directly; both paths are multiplexed.
FunctionObserverToken register_legacy_function_entry_probe(
    FunctionEntryObserver observer) noexcept;

// Runtime-session boundary. Removes every registered listener and clears the
// legacy singleton hook so callbacks cannot leak into a later game run.
void reset_function_observers() noexcept;

}  // namespace gbarecomp
