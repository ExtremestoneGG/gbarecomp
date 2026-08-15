#include <cstdint>

// Isolated registry tests do not link the ARM runtime. Supply only the legacy
// ABI slot that function_observer_registry.cpp multiplexes in production.
extern "C" {
void (*g_runtime_fn_entry_hook)(uint32_t) = nullptr;
}
