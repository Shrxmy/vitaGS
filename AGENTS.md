---
description: Project rules for VitaGS (PS2-on-Vita direct sceGxm + NEON runtime)
---

# VitaGS Project Rules

- **Zero Bloat:** No `raylib`, no `SDL2`, no `gl4es`, no `PVR_PSP2`. Direct PS2 GIF/GS → native PS Vita `sceGxm` + ARMv7 NEON (`<arm_neon.h>`).
- **Code Elegance First:** Clean C++17, zero warnings (`/W4 /WX` on MSVC, `-Wall -Wextra -Werror` on `arm-vita-eabi-g++`), fast and light for the Vita's 444 MHz Cortex-A9 & 512 MB RAM.
- **Human Comments:** Conversational, clear, explaining the *why* behind weird PS2 GS / PowerVR SGX hardware quirks.
- **Research Before Guessing:** Verify PS2 EE/GS/GIF register bitfields and VitaSDK `sceGxm` APIs against primary docs.
- **Credit Upstream:** Always credit `ran-j/PS2Recomp`, PCSX2 Team, VitaSDK, and `RecompTrace`.
- **Track Progress:** Keep the gitignored `PROGRESS.md` updated at every milestone.
