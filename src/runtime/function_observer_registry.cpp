#include "function_observer_registry.h"

#include "../armv4t/runtime_arm.h"

namespace gbarecomp {
namespace {

extern "C" void function_observer_dispatch(uint32_t entry_pc) {
    function_observer_registry().notify(entry_pc);
}

uint16_t next_generation(uint16_t& value) noexcept {
    uint16_t result = value++;
    if (result == 0) result = value++;
    if (value == 0) value = 1;
    return result;
}

void adopt_legacy_singleton(FunctionObserverRegistry& registry) noexcept {
    if (g_runtime_fn_entry_hook &&
        g_runtime_fn_entry_hook != &function_observer_dispatch) {
        (void)registry.add(g_runtime_fn_entry_hook);
    }
}

void refresh_dispatch_binding(FunctionObserverRegistry& registry) noexcept {
    if (!registry.empty()) {
        g_runtime_fn_entry_hook = &function_observer_dispatch;
    } else if (g_runtime_fn_entry_hook == &function_observer_dispatch) {
        g_runtime_fn_entry_hook = nullptr;
    }
}

}  // namespace

FunctionObserverToken FunctionObserverRegistry::add(
    FunctionEntryObserver observer) noexcept {
    if (!observer || size_ == entries_.size()) return {};

    for (std::size_t i = 0; i < entries_.size(); ++i) {
        Entry& entry = entries_[i];
        if (entry.observer) continue;
        entry.observer = observer;
        entry.generation = next_generation(next_generation_);
        ++size_;
        return {static_cast<uint16_t>(i), entry.generation};
    }
    return {};
}

bool FunctionObserverRegistry::remove(FunctionObserverToken token) noexcept {
    if (!token || token.slot >= entries_.size()) return false;
    Entry& entry = entries_[token.slot];
    if (!entry.observer || entry.generation != token.generation) return false;
    entry.observer = nullptr;
    entry.generation = 0;
    --size_;
    return true;
}

void FunctionObserverRegistry::clear() noexcept {
    for (Entry& entry : entries_) entry = {};
    size_ = 0;
}

void FunctionObserverRegistry::notify(uint32_t entry_pc) const noexcept {
    for (const Entry& entry : entries_) {
        if (entry.observer) entry.observer(entry_pc);
    }
}

FunctionObserverRegistry& function_observer_registry() noexcept {
    static FunctionObserverRegistry registry;
    return registry;
}

FunctionObserverToken register_function_observer(
    FunctionEntryObserver observer) noexcept {
    if (!observer) return {};
    FunctionObserverRegistry& registry = function_observer_registry();

    // Capture a pre-registry singleton probe before replacing the ABI slot with
    // our dispatcher. If it is the same callback being registered, one owned
    // listener is sufficient and avoids a duplicate notification.
    const FunctionEntryObserver legacy = g_runtime_fn_entry_hook;
    FunctionObserverToken token;
    if (legacy && legacy != &function_observer_dispatch && legacy == observer) {
        token = registry.add(observer);
    } else {
        adopt_legacy_singleton(registry);
        token = registry.add(observer);
    }
    refresh_dispatch_binding(registry);
    return token;
}

bool unregister_function_observer(FunctionObserverToken token) noexcept {
    FunctionObserverRegistry& registry = function_observer_registry();
    const bool removed = registry.remove(token);
    refresh_dispatch_binding(registry);
    return removed;
}

FunctionObserverToken register_legacy_function_entry_probe(
    FunctionEntryObserver observer) noexcept {
    return register_function_observer(observer);
}

void reset_function_observers() noexcept {
    function_observer_registry().clear();
    // This is deliberately unconditional: run_game historically cleared the
    // singleton at this same session boundary, and stale external probes must
    // not survive into a different title launched in-process.
    g_runtime_fn_entry_hook = nullptr;
}

}  // namespace gbarecomp
