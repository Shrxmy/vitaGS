#!/usr/bin/env python3
"""
Builds a genuine PlayStation 2 MIPS R5900 ELF32 binary (`ps2_gif_kick.elf`)
whose guest machine code writes a PS2 GIF DMA packet into EE RDRAM and kicks
GIF DMA Channel 2 (`D2_MADR` 0x1000A010, `D2_QWC` 0x1000A020, `D2_CHCR` 0x1000A000).

Used to prove the complete end-to-end pipeline:
  Real PS2 MIPS R5900 ELF -> RecompTrace -> ran-j/PS2Recomp -> VitaGS (sceGxm .vpk)
"""

import struct
from pathlib import Path


def lui(rt: int, imm: int) -> int:
    return (0x0F << 26) | (rt << 16) | (imm & 0xFFFF)


def ori(rt: int, rs: int, imm: int) -> int:
    return (0x0D << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFF)


def addiu(rt: int, rs: int, imm: int) -> int:
    return (0x09 << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFF)


def sw(rt: int, offset: int, base: int) -> int:
    return (0x2B << 26) | (base << 21) | (rt << 16) | (offset & 0xFFFF)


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
    ehdr[4] = 1  # ELFCLASS32
    ehdr[5] = 1  # ELFDATA2LSB
    ehdr[6] = 1  # EV_CURRENT
    struct.pack_into("<HHI", ehdr, 16, 2, 8, 1)  # ET_EXEC, EM_MIPS, EV_CURRENT
    struct.pack_into("<III", ehdr, 24, entry, header_size, 0)  # e_entry, e_phoff, e_shoff
    struct.pack_into("<HHH", ehdr, 40, header_size, phdr_size, 1)  # ehsize, phentsize, phnum

    phdr = struct.pack(
        "<IIIIIIII",
        1,          # PT_LOAD
        code_off,   # p_offset
        base_vaddr, # p_vaddr
        base_vaddr, # p_paddr
        code_len,   # p_filesz
        code_len,   # p_memsz
        5,          # PF_R | PF_X
        4,          # p_align
    )

    body = b"".join(struct.pack("<I", w) for w in words)
    return bytes(ehdr) + phdr + body


def main() -> None:
    # Guest function at 0x00100000:
    #   Takes $a0 (reg 4) = GIF DMA packet address in EE RDRAM (e.g. 0x00110000)
    #   Takes $a1 (reg 5) = quadword count (QWC)
    #   Kicks PS2 GIF DMA Channel 2:
    #     *(0x1000A010) = $a0   (D2_MADR)
    #     *(0x1000A020) = $a1   (D2_QWC)
    #     *(0x1000A000) = 0x101 (D2_CHCR: Normal mode, From RAM, STR=1)
    #   Returns $v0 = $a1 (number of qwords kicked).
    t0 = 8
    t1 = 9
    a0 = 4
    a1 = 5
    v0 = 2

    words = [
        lui(t0, 0x1000),            # $t0 = 0x10000000 (PS2 EE I/O base)
        ori(t0, t0, 0xA000),        # $t0 = 0x1000A000 (GIF DMA Channel 2)
        sw(a0, 0x0010, t0),         # D2_MADR = $a0
        sw(a1, 0x0020, t0),         # D2_QWC  = $a1
        addiu(t1, 0, 0x0101),       # $t1 = 0x101 (DIR=1, STR=1)
        sw(t1, 0x0000, t0),         # D2_CHCR = 0x101 (KICK GIF DMA!)
        addiu(v0, a1, 0),           # $v0 = $a1
        jr_ra(),                    # return
        nop(),                      # branch delay slot
    ]

    out_path = Path(__file__).resolve().parent / "ps2_gif_kick.elf"
    out_path.write_bytes(build_ps2_elf(0x00100000, 0x00100000, words))
    print(f"Wrote {out_path} ({out_path.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
