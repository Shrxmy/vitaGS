#include "ps2_runtime.h"
#include <ps2_recompiled_functions.h>
#include "ps2_stubs.h"
#include <ps2_recompiled_stubs.h>
#include "ps2_syscalls.h"

extern const uint32_t g_ps2RecompiledFunctionTableBase = 0x100000u;
extern const uint32_t g_ps2RecompiledFunctionTableEnd = 0x1000ecu;
extern const uint32_t g_ps2RecompiledFunctionTableSlotCount = 59u;
PS2Runtime::RecompiledFunction g_ps2RecompiledFunctionTable[59u] = {};

namespace {
struct GeneratedFunctionTableInitializer {
    GeneratedFunctionTableInitializer() {
        g_ps2RecompiledFunctionTable[0] = sub_00100000_0x100000; // 0x100000
        g_ps2RecompiledFunctionTable[10] = sub_00100028_0x100028; // 0x100028
        g_ps2RecompiledFunctionTable[48] = entry_0x1000c0; // 0x1000c0
        g_ps2RecompiledFunctionTable[54] = entry_0x1000c0; // 0x1000d8
        g_ps2RecompiledFunctionTable[58] = entry_0x1000c0; // 0x1000e8
    }
};
static const GeneratedFunctionTableInitializer g_generatedFunctionTableInitializer;
}
