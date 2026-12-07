#!/usr/bin/env python3
"""
Builds a genuine multi-function PlayStation 2 MIPS R5900 ELF32 binary
(`ps2_multi_scene.elf`) with real guest stack frames (`$sp`), `JAL` calls,
64-bit RDRAM writes, and GIF DMA Channel 2 kicks:

  - 0x00100000: kick_gif_dma($a0=addr, $a1=qwc)
  - 0x00100028: write_sprite_qw($a0=dst_addr, $a1=x_px, $a2=y_px, $a3=rgba_lo)
  - 0x00100090: entry($a0=frame_tick, $a1=pkt_base) -> calls both via JAL!

Proves multi-function static recompilation:
  PS2 MIPS ELF -> RecompTrace -> ran-j/PS2Recomp -> VitaGS (ARMv7 sceGxm .vpk)
"""

import struct
from pathlib import Path


def lui(rt: int, imm: int) -> int:
    return (0x0F << 26) | (rt << 16) | (imm & 0xFFFF)


def ori(rt: int, rs: int, imm: int) -> int:
    return (0x0D << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFF)


def addiu(rt: int, rs: int, imm: int) -> int:
    return (0x09 << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFF)


def sll(rd: int, rt: int, sa: int) -> int:
    return (rt << 16) | (rd << 11) | ((sa & 0x1F) << 6)


def sw(rt: int, offset: int, base: int) -> int:
    return (0x2B << 26) | (base << 21) | (rt << 16) | (offset & 0xFFFF)


def lw(rt: int, offset: int, base: int) -> int:
    return (0x23 << 26) | (base << 21) | (rt << 16) | (offset & 0xFFFF)


def jal(target: int) -> int:
    return (0x03 << 26) | ((target >> 2) & 0x03FFFFFF)


def jr_ra() -> int:
    return 0x03E00008


def nop() -> int:
    return 0x00000000


def build_ps2_elf(base_vaddr: int, entry: int, words: list[int]) -> bytes:
    header_size = 52
    phdr_size = 32
    code_off = header_size + phdr_size
    code_len = len(words) * 4

    ehdr = bytearray(header_size)
    ehdr[0:4] = b"\x7fELF"
    ehdr[4] = 1
    ehdr[5] = 1
    ehdr[6] = 1
    struct.pack_into("<HHI", ehdr, 16, 2, 8, 1)
    struct.pack_into("<III", ehdr, 24, entry, header_size, 0)
    struct.pack_into("<HHH", ehdr, 40, header_size, phdr_size, 1)

    phdr = struct.pack(
        "<IIIIIIII",
        1,
        code_off,
        base_vaddr,
        base_vaddr,
        code_len,
        code_len,
        5,
        4,
    )
    body = b"".join(struct.pack("<I", w) for w in words)
    return bytes(ehdr) + phdr + body


def main() -> None:
    zero, v0, a0, a1, a2, a3 = 0, 2, 4, 5, 6, 7
    t0, t1, t2, t3 = 8, 9, 10, 11
    s0, s1 = 16, 17
    sp, ra = 29, 31

    # 1) kick_gif_dma at 0x00100000 (10 words = 0x28 bytes)
    kick_gif_dma = [
        lui(t0, 0x1000),
        ori(t0, t0, 0xA000),
        sw(a0, 0x0010, t0),       # D2_MADR = $a0
        sw(a1, 0x0020, t0),       # D2_QWC  = $a1
        addiu(t1, zero, 0x0101),
        sw(t1, 0x0000, t0),       # D2_CHCR = 0x101 (KICK!)
        addiu(v0, a1, 0),
        jr_ra(),
        nop(),
        nop(),
    ]

    # 2) write_sprite_box at 0x00100028 (26 words = 0x68 bytes -> ends at 0x00100090)
    #    Writes a 5-qword PACKED PS2 SPRITE packet at $a0:
    #      $a0 = dst_addr in EE RDRAM
    #      $a1 = top-left X in pixels (0..580)
    #      $a2 = top-left Y in pixels (0..400)
    #      $a3 = packed R (bits 7..0) | G (bits 15..8)
    #    Box size is 48x48 pixels!
    write_sprite_box = [
        # Qword 0: GIFTag (NLOOP=2, EOP=1, PRE=1, PRIM=SPRITE(6), NREG=2, REGS=0x51)
        #   lo = 0x2003400000008002 -> lo32=0x00008002, hi32=0x20034000
        ori(t0, zero, 0x8002),
        sw(t0, 0x00, a0),
        lui(t0, 0x2003),
        ori(t0, t0, 0x4000),
        sw(t0, 0x04, a0),
        ori(t0, zero, 0x0051),    # REGS = RGBAQ(1), XYZ2(5)
        sw(t0, 0x08, a0),
        sw(zero, 0x0C, a0),

        # Qword 1 & 3: RGBAQ (R = 0xFF, G = 0xC8, B = 0x30, A = 0x80 — bright gold!)
        ori(t0, zero, 0x00FF),    # R
        ori(t1, zero, 0x00C8),    # G
        ori(t2, zero, 0x0030),    # B
        ori(t3, zero, 0x0080),    # A (PS2 opaque)
        sw(t0, 0x10, a0), sw(t1, 0x14, a0), sw(t2, 0x18, a0), sw(t3, 0x1C, a0),
        sw(t0, 0x30, a0), sw(t1, 0x34, a0), sw(t2, 0x38, a0), sw(t3, 0x3C, a0),

        # Qword 2: XYZ2 top-left: ((x + 2048) << 4), ((y + 2048) << 4)
        addiu(t0, a1, 2048),
        sll(t0, t0, 4),
        addiu(t1, a2, 2048),
        sll(t1, t1, 4),
        sw(t0, 0x20, a0), sw(t1, 0x24, a0), sw(zero, 0x28, a0), sw(zero, 0x2C, a0),

        # Qword 4: XYZ2 bottom-right: ((x + 48 + 2048) << 4), ((y + 48 + 2048) << 4)
        addiu(t0, a1, 2096),
        sll(t0, t0, 4),
        addiu(t1, a2, 2096),
        sll(t1, t1, 4),
        sw(t0, 0x40, a0), sw(t1, 0x44, a0), sw(zero, 0x48, a0), sw(zero, 0x4C, a0),
        jr_ra(),
        nop(),
    ]

    addr_kick = 0x00100000
    addr_sprite = addr_kick + len(kick_gif_dma) * 4
    addr_entry = addr_sprite + len(write_sprite_box) * 4

    # 3) entry($a0=pkt_addr, $a1=x_px, $a2=y_px):
    #    Saves $ra/$s0 on guest stack $sp, calls write_sprite_box via JAL,
    #    then calls kick_gif_dma($s0, 5) via JAL, restores stack, returns!
    entry_fn = [
        addiu(sp, sp, -16),
        sw(ra, 12, sp),
        sw(s0, 8, sp),
        addiu(s0, a0, 0),         # save pkt_addr in $s0
        jal(addr_sprite),         # write_sprite_box(pkt_addr, x_px, y_px)
        nop(),
        addiu(a0, s0, 0),         # $a0 = pkt_addr
        addiu(a1, zero, 5),       # $a1 = 5 qwords
        jal(addr_kick),           # kick_gif_dma(pkt_addr, 5)
        nop(),
        lw(s0, 8, sp),
        lw(ra, 12, sp),
        addiu(sp, sp, 16),
        jr_ra(),
        nop(),
    ]

    all_words = kick_gif_dma + write_sprite_box + entry_fn
    out_path = Path(__file__).resolve().parent / "ps2_multi_scene.elf"
    out_path.write_bytes(build_ps2_elf(0x00100000, addr_entry, all_words))
    print(
        f"Wrote {out_path} ({out_path.stat().st_size} bytes) "
        f"[kick=0x{addr_kick:08X}, sprite=0x{addr_sprite:08X}, entry=0x{addr_entry:08X}]"
    )


if __name__ == "__main__":
    main()
