#include "runtime_arm.h"

#include <array>
#include <cstddef>
#include <cstdint>

extern "C" {
ArmCpuState g_cpu = {};
std::uint32_t g_runtime_resume_pc = 0u;
}

namespace {

constexpr std::uint32_t kStackBase = 0x03007FF0u;
constexpr std::uint32_t kStaticHelper = 0x08001000u;
constexpr std::uint32_t kStaticContinuation = 0x08001020u;
std::array<std::uint32_t, 2> g_stack_words = {0x11223344u, 0x55667788u};
std::array<std::uint32_t, 16> g_return_stack{};
std::uint32_t g_return_depth = 0;
std::uint32_t g_return_floor = 0;

bool stack_word_address(std::uint32_t address, std::size_t* out_index) {
    if (address < kStackBase || address >= kStackBase + 8u ||
        (address & 3u) != 0u) {
        return false;
    }
    *out_index = (address - kStackBase) / 4u;
    return true;
}

}  // namespace

extern "C" void native_mod_guest_call_test_reset(void) {
    g_cpu = {};
    g_cpu.R[13] = kStackBase;
    g_cpu.cpsr = 0x1Fu | CPSR_T_BIT;
    g_runtime_resume_pc = 0x08002000u;
    g_stack_words = {0x11223344u, 0x55667788u};
    g_return_stack = {};
    g_return_depth = 0;
    g_return_floor = 0;
}

extern "C" std::uint32_t native_mod_guest_call_test_stack_word(
    std::uint32_t index) {
    return index < g_stack_words.size() ? g_stack_words[index] : 0u;
}

extern "C" std::uint32_t bus_read_u32(std::uint32_t address) {
    std::size_t index = 0;
    return stack_word_address(address, &index) ? g_stack_words[index] : 0u;
}

extern "C" void bus_write_u32(std::uint32_t address, std::uint32_t value) {
    std::size_t index = 0;
    if (stack_word_address(address, &index)) g_stack_words[index] = value;
}

extern "C" int runtime_has_static_entry(std::uint32_t pc, int thumb) {
    return (pc == kStaticHelper || pc == kStaticContinuation) && thumb == 1;
}

extern "C" void runtime_call_push_return(std::uint32_t return_pc) {
    if (g_return_depth < g_return_stack.size())
        g_return_stack[g_return_depth++] = return_pc & ~1u;
}

extern "C" int runtime_call_should_return(std::uint32_t target_pc) {
    const std::uint32_t target = target_pc & ~1u;
    for (std::uint32_t i = g_return_depth; i != g_return_floor; --i) {
        const std::uint32_t slot = i - 1u;
        if (g_return_stack[slot] == target) {
            g_return_depth = slot;
            return 1;
        }
    }
    return 0;
}

extern "C" void runtime_call_cancel_return(std::uint32_t return_pc) {
    if (g_return_depth > g_return_floor &&
        g_return_stack[g_return_depth - 1u] == (return_pc & ~1u)) {
        --g_return_depth;
    }
}

extern "C" std::uint32_t runtime_call_stack_capacity(void) { return 16u; }
extern "C" std::uint32_t runtime_call_stack_depth(void) {
    return g_return_depth;
}
extern "C" const std::uint32_t* runtime_call_stack_data(void) {
    return g_return_stack.data();
}
extern "C" void runtime_call_stack_restore(const std::uint32_t* entries,
                                             std::uint32_t depth) {
    g_return_depth = depth > g_return_stack.size()
        ? static_cast<std::uint32_t>(g_return_stack.size()) : depth;
    for (std::uint32_t i = 0; i < g_return_depth; ++i)
        g_return_stack[i] = entries[i];
    if (g_return_floor > g_return_depth) g_return_floor = g_return_depth;
}
extern "C" std::uint32_t runtime_call_stack_floor(void) {
    return g_return_floor;
}
extern "C" void runtime_call_stack_set_floor(std::uint32_t floor) {
    g_return_floor = floor > g_return_depth ? g_return_depth : floor;
}

extern "C" void runtime_dispatch(std::uint32_t target_pc) {
    const std::uint32_t pc = target_pc & ~1u;
    if (pc == kStaticHelper) {
        // Model a helper that reaches a BIOS SWI. Generated code unwinds at
        // the after-SWI continuation without consuming the synthetic return.
        g_cpu.R[0] = g_cpu.R[0] + g_cpu.R[1] + bus_read_u32(g_cpu.R[13]) +
                     bus_read_u32(g_cpu.R[13] + 4u);
        g_cpu.R[1] = 0xCAFEBABEu;
        g_cpu.R[2] = 0xA55AA55Au;
        g_cpu.R[3] = 0x13579BDFu;
        g_cpu.R[15] = kStaticContinuation;
        return;
    }
    if (pc == kStaticContinuation) {
        g_cpu.R[15] = g_cpu.R[14] & ~1u;
        (void)runtime_call_should_return(g_cpu.R[15]);
    }
}
