/*
 * VitaGS — PS Vita Newlib Heap & Stack Configuration for `ps2xRuntime`
 *
 * PS2 RDRAM (32 MiB) + GS VRAM (4 MiB) + framebuffer/scratch + EE thread stacks
 * need more than VitaSDK's default heap. Request 160 MiB of user LPDDR2 RAM and
 * a 2 MiB main thread stack so real PS2 ELFs have plenty of breathing room.
 */

#if defined(__vita__)
extern "C" {
unsigned int _newlib_heap_size_user   = 160u * 1024u * 1024u;
unsigned int sceUserMainThreadStackSize = 2u * 1024u * 1024u;
}
#endif
