#include "function_observer_registry.h"
#include "runtime_arm.h"

#include <cstdint>
#include <iostream>
#include <string>

namespace {

int g_a_calls = 0;
int g_b_calls = 0;
uint32_t g_a_pc = 0;
uint32_t g_b_pc = 0;

void observer_a(uint32_t pc) {
    ++g_a_calls;
    g_a_pc = pc;
}

void observer_b(uint32_t pc) {
    ++g_b_calls;
    g_b_pc = pc;
}

int fail(const std::string& message) {
    std::cerr << "FAIL: " << message << '\n';
    return 1;
}

void clear_counts() {
    g_a_calls = 0;
    g_b_calls = 0;
    g_a_pc = 0;
    g_b_pc = 0;
}

}  // namespace

int main() {
    using namespace gbarecomp;

    // The class is independently usable and allocation-free.
    FunctionObserverRegistry local;
    const FunctionObserverToken a = local.add(&observer_a);
    const FunctionObserverToken b = local.add(&observer_b);
    if (!a || !b || local.size() != 2)
        return fail("local registry did not accept two listeners");
    local.notify(0x08001234u);
    if (g_a_calls != 1 || g_b_calls != 1 ||
        g_a_pc != 0x08001234u || g_b_pc != 0x08001234u) {
        return fail("local registry did not fan out the guest PC");
    }
    if (!local.remove(a) || local.remove(a) || local.size() != 1)
        return fail("token removal/stale-token guard failed");
    clear_counts();
    local.notify(0x08005678u);
    if (g_a_calls != 0 || g_b_calls != 1)
        return fail("removed local observer still fired");
    local.clear();
    if (!local.empty()) return fail("local clear retained listeners");

    // Compatibility: adopt a legacy singleton instead of replacing it.
    reset_function_observers();
    clear_counts();
    g_runtime_fn_entry_hook = &observer_a;
    const FunctionObserverToken modern =
        register_function_observer(&observer_b);
    if (!modern || !g_runtime_fn_entry_hook ||
        g_runtime_fn_entry_hook == &observer_a ||
        g_runtime_fn_entry_hook == &observer_b) {
        return fail("legacy singleton was not replaced by the multiplexer");
    }
    g_runtime_fn_entry_hook(0x0800ABCDu);
    if (g_a_calls != 1 || g_b_calls != 1)
        return fail("legacy and modern observers did not coexist");

    if (!unregister_function_observer(modern))
        return fail("global observer token could not be removed");
    clear_counts();
    g_runtime_fn_entry_hook(0x0800DCBAu);
    if (g_a_calls != 1 || g_b_calls != 0)
        return fail("removing modern listener damaged adopted legacy probe");

    reset_function_observers();
    if (g_runtime_fn_entry_hook || !function_observer_registry().empty())
        return fail("session reset left a callback installed");

    // Registering the exact legacy callback adopts it only once.
    clear_counts();
    g_runtime_fn_entry_hook = &observer_a;
    const FunctionObserverToken same =
        register_legacy_function_entry_probe(&observer_a);
    if (!same || function_observer_registry().size() != 1)
        return fail("legacy adapter duplicated an identical callback");
    g_runtime_fn_entry_hook(0x08000000u);
    if (g_a_calls != 1)
        return fail("identical legacy callback fired more than once");

    reset_function_observers();
    std::cout << "Function observer registry: fan-out, tokens, legacy "
                 "multiplexing, and reset passed\n";
    return 0;
}
