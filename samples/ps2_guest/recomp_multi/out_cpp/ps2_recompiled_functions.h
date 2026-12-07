#ifndef PS2_RECOMPILED_FUNCTIONS_H
#define PS2_RECOMPILED_FUNCTIONS_H

#include <cstdint>

struct R5900Context;
class PS2Runtime;

void sub_00100000_0x100000(uint8_t* rdram, R5900Context* ctx, PS2Runtime *runtime);
void sub_00100028_0x100028(uint8_t* rdram, R5900Context* ctx, PS2Runtime *runtime);
void entry_0x1000c0(uint8_t* rdram, R5900Context* ctx, PS2Runtime *runtime);

#endif // PS2_RECOMPILED_FUNCTIONS_H
