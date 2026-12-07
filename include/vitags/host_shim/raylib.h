/*
 * VitaGS — Zero-Bloat `raylib.h` Host Shim for `ran-j/PS2Recomp` on PS Vita
 *
 * `ps2xRuntime/include/ps2_host_backend.h` includes `"raylib.h"` solely for:
 *   1) Window lifecycle + 2D framebuffer presentation (`ps2_runtime.cpp`)
 *   2) Gamepad / keyboard polling (`ps2_pad.cpp`)
 *   3) Optional audio stream hooks (`ps2_audio_stream.cpp` / `ps2_audio.cpp`)
 *
 * Instead of pulling in 28 Vita libraries (raylib + SDL2 + OpenSLES + gl4es4vita
 * + PVR_PSP2 + libGLESv2 + libIMGEGL), this tiny shim routes presentation straight
 * to `vitags::GxmBackend` (`sceGxm` PowerVR SGX) and gamepad polling straight to
 * `sceCtrlPeekBufferPositive`.
 *
 * Credit: Designed for upstream `ran-j/PS2Recomp` (`ps2xRuntime`).
 * License: MIT
 */

#ifndef VITAGS_HOST_SHIM_RAYLIB_H
#define VITAGS_HOST_SHIM_RAYLIB_H

#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "vitags/gxm_backend.hpp"

#if defined(__vita__)
#include <psp2/ctrl.h>
#endif

// ---- Basic raylib value types used by ps2xRuntime ----

typedef struct Color {
    unsigned char r;
    unsigned char g;
    unsigned char b;
    unsigned char a;
} Color;

typedef struct Vector2 {
    float x;
    float y;
} Vector2;

typedef struct Rectangle {
    float x;
    float y;
    float width;
    float height;
} Rectangle;

typedef struct Image {
    void *data;
    int width;
    int height;
    int mipmaps;
    int format;
} Image;

typedef struct Texture2D {
    unsigned int id;
    int width;
    int height;
    int mipmaps;
    int format;
    // VitaGS shim piggybacks a CPU mirror pointer for UpdateTexture -> draw_rgba_quad.
    uint32_t *vitags_pixels;
} Texture2D;

typedef struct AudioStream {
    void *buffer;
    void *processor;
    unsigned int sampleRate;
    unsigned int sampleSize;
    unsigned int channels;
} AudioStream;

typedef struct Wave {
    unsigned int frameCount;
    unsigned int sampleRate;
    unsigned int sampleSize;
    unsigned int channels;
    void *data;
} Wave;

typedef struct Sound {
    AudioStream stream;
    unsigned int frameCount;
} Sound;

typedef void (*AudioCallback)(void *bufferData, unsigned int frames);

#define BLACK   Color{0, 0, 0, 255}
#define WHITE   Color{255, 255, 255, 255}
#define BLANK   Color{0, 0, 0, 0}
#define MAGENTA Color{255, 0, 255, 255}

enum ConfigFlags {
    FLAG_WINDOW_RESIZABLE = 0x00000004,
};

enum GamepadButton {
    GAMEPAD_BUTTON_UNKNOWN = 0,
    GAMEPAD_BUTTON_LEFT_FACE_UP,
    GAMEPAD_BUTTON_LEFT_FACE_RIGHT,
    GAMEPAD_BUTTON_LEFT_FACE_DOWN,
    GAMEPAD_BUTTON_LEFT_FACE_LEFT,
    GAMEPAD_BUTTON_RIGHT_FACE_UP,
    GAMEPAD_BUTTON_RIGHT_FACE_RIGHT,
    GAMEPAD_BUTTON_RIGHT_FACE_DOWN,
    GAMEPAD_BUTTON_RIGHT_FACE_LEFT,
    GAMEPAD_BUTTON_LEFT_TRIGGER_1,
    GAMEPAD_BUTTON_LEFT_TRIGGER_2,
    GAMEPAD_BUTTON_RIGHT_TRIGGER_1,
    GAMEPAD_BUTTON_RIGHT_TRIGGER_2,
    GAMEPAD_BUTTON_MIDDLE_LEFT,
    GAMEPAD_BUTTON_MIDDLE,
    GAMEPAD_BUTTON_MIDDLE_RIGHT,
    GAMEPAD_BUTTON_LEFT_THUMB,
    GAMEPAD_BUTTON_RIGHT_THUMB,
};

enum GamepadAxis {
    GAMEPAD_AXIS_LEFT_X = 0,
    GAMEPAD_AXIS_LEFT_Y = 1,
    GAMEPAD_AXIS_RIGHT_X = 2,
    GAMEPAD_AXIS_RIGHT_Y = 3,
    GAMEPAD_AXIS_LEFT_TRIGGER = 4,
    GAMEPAD_AXIS_RIGHT_TRIGGER = 5,
};

enum KeyboardKey {
    KEY_NULL = 0,
    KEY_SPACE = 32,
    KEY_ZERO = 48, KEY_ONE = 49, KEY_TWO = 50, KEY_THREE = 51, KEY_FOUR = 52,
    KEY_A = 65, KEY_B = 66, KEY_C = 67, KEY_D = 68, KEY_E = 69, KEY_F = 70,
    KEY_I = 73, KEY_J = 74, KEY_K = 75, KEY_L = 76, KEY_Q = 81, KEY_R = 82,
    KEY_S = 83, KEY_U = 85, KEY_V = 86, KEY_W = 87, KEY_X = 88, KEY_Z = 90,
    KEY_ESCAPE = 256, KEY_ENTER = 257, KEY_TAB = 258, KEY_BACKSPACE = 259,
    KEY_RIGHT = 262, KEY_LEFT = 263, KEY_DOWN = 264, KEY_UP = 265,
    KEY_KP_0 = 320, KEY_KP_1 = 321,
    KEY_LEFT_SHIFT = 340, KEY_LEFT_CONTROL = 341,
    KEY_RIGHT_SHIFT = 344, KEY_RIGHT_CONTROL = 345,
};

// ---- Singleton VitaGS presentation + input bridge ----

namespace vitags_host_shim {

inline vitags::GxmBackend &gxm() {
    static vitags::GxmBackend backend;
    return backend;
}

inline bool &initialized() {
    static bool flag = false;
    return flag;
}

inline bool &quit_requested() {
    static bool flag = false;
    return flag;
}

using HardwareDrawFn = void (*)(vitags::GxmBackend &, void *);

inline HardwareDrawFn &hw_draw_fn() {
    static HardwareDrawFn fn = nullptr;
    return fn;
}

inline void *&hw_draw_user() {
    static void *user = nullptr;
    return user;
}

inline void set_hardware_draw_callback(HardwareDrawFn fn, void *user) {
    hw_draw_fn() = fn;
    hw_draw_user() = user;
}

#if defined(__vita__)
inline SceCtrlData &cached_pad() {
    static SceCtrlData pad{};
    return pad;
}

inline void refresh_pad() {
    sceCtrlPeekBufferPositive(0, &cached_pad(), 1);
}

inline SceCtrlData poll_pad() {
    return cached_pad();
}
#endif

} // namespace vitags_host_shim

// ---- Window & Presentation (backed directly by vitags::GxmBackend) ----

inline void SetConfigFlags(unsigned int) {}
inline void SetTargetFPS(int) {}

inline void InitWindow(int, int, const char *) {
    if (!vitags_host_shim::initialized()) {
        vitags_host_shim::initialized() = vitags_host_shim::gxm().init(65536u);
#if defined(__vita__)
        sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
#endif
    }
}

inline void CloseWindow() {
    if (vitags_host_shim::initialized()) {
        vitags_host_shim::gxm().shutdown();
        vitags_host_shim::initialized() = false;
    }
}

inline bool IsWindowReady() {
    return vitags_host_shim::initialized();
}

inline bool WindowShouldClose() {
#if defined(__vita__)
    // Hold L + R + START + SELECT to exit cleanly back to LiveArea / Vita3K.
    const SceCtrlData pad = vitags_host_shim::poll_pad();
    constexpr uint32_t kExitChord =
        SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_START | SCE_CTRL_SELECT;
    if ((pad.buttons & kExitChord) == kExitChord) {
        vitags_host_shim::quit_requested() = true;
    }
#endif
    return vitags_host_shim::quit_requested();
}

inline int GetScreenWidth() { return static_cast<int>(vitags::kVitaDisplayWidth); }
inline int GetScreenHeight() { return static_cast<int>(vitags::kVitaDisplayHeight); }

inline void BeginDrawing() {
#if defined(__vita__)
    vitags_host_shim::refresh_pad();
#endif
    if (vitags_host_shim::initialized()) {
        vitags_host_shim::gxm().begin_scene();
    }
}

inline void ClearBackground(Color c) {
    if (vitags_host_shim::initialized()) {
        const uint32_t abgr = (static_cast<uint32_t>(c.a) << 24) |
                              (static_cast<uint32_t>(c.b) << 16) |
                              (static_cast<uint32_t>(c.g) << 8) |
                              static_cast<uint32_t>(c.r);
        vitags_host_shim::gxm().clear_screen(abgr);
    }
}

inline void EndDrawing() {
    if (vitags_host_shim::initialized()) {
        vitags_host_shim::gxm().end_scene_and_present();
    }
}

// ---- Framebuffer Texture2D -> sceGxm hardware quad ----

inline Image GenImageColor(int width, int height, Color color) {
    Image img{};
    img.width = width;
    img.height = height;
    img.mipmaps = 1;
    if (width > 0 && height > 0) {
        const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
        auto *px = static_cast<uint32_t *>(std::malloc(count * sizeof(uint32_t)));
        if (px) {
            const uint32_t abgr = (static_cast<uint32_t>(color.a) << 24) |
                                  (static_cast<uint32_t>(color.b) << 16) |
                                  (static_cast<uint32_t>(color.g) << 8) |
                                  static_cast<uint32_t>(color.r);
            for (size_t i = 0; i < count; ++i) {
                px[i] = abgr;
            }
            img.data = px;
        }
    }
    return img;
}

inline void UnloadImage(Image img) {
    if (img.data) {
        std::free(img.data);
    }
}

inline Texture2D LoadTextureFromImage(Image img) {
    Texture2D tex{};
    tex.id = 1u;
    tex.width = img.width;
    tex.height = img.height;
    tex.mipmaps = 1;
    if (img.width > 0 && img.height > 0) {
        const size_t bytes = static_cast<size_t>(img.width) * static_cast<size_t>(img.height) * 4u;
        tex.vitags_pixels = static_cast<uint32_t *>(std::malloc(bytes));
        if (tex.vitags_pixels && img.data) {
            std::memcpy(tex.vitags_pixels, img.data, bytes);
        }
    }
    return tex;
}

inline void UpdateTexture(Texture2D texture, const void *pixels) {
    if (!texture.vitags_pixels || !pixels || texture.width <= 0 || texture.height <= 0) {
        return;
    }
    const size_t bytes = static_cast<size_t>(texture.width) * static_cast<size_t>(texture.height) * 4u;
    std::memcpy(texture.vitags_pixels, pixels, bytes);
}

inline void DrawTexturePro(Texture2D texture,
                           Rectangle source,
                           Rectangle dest,
                           Vector2 /*origin*/,
                           float /*rotation*/,
                           Color /*tint*/) {
    if (!vitags_host_shim::initialized()) {
        return;
    }
    if (vitags_host_shim::hw_draw_fn()) {
        vitags_host_shim::hw_draw_fn()(vitags_host_shim::gxm(), vitags_host_shim::hw_draw_user());
        return;
    }
    if (!texture.vitags_pixels) {
        return;
    }
    vitags_host_shim::gxm().draw_rgba_quad(
        texture.vitags_pixels,
        static_cast<uint32_t>(texture.width),
        static_cast<uint32_t>(texture.height),
        source.width,
        source.height,
        dest.x,
        dest.y,
        dest.width,
        dest.height);
}

inline void UnloadTexture(Texture2D texture) {
    if (texture.vitags_pixels) {
        std::free(texture.vitags_pixels);
    }
}

// ---- Native PS Vita sceCtrl Gamepad Input ----

inline bool IsGamepadAvailable(int gamepad) {
#if defined(__vita__)
    return gamepad == 0;
#else
    (void)gamepad;
    return false;
#endif
}

inline bool IsGamepadButtonDown(int gamepad, int button) {
#if defined(__vita__)
    if (gamepad != 0) {
        return false;
    }
    const SceCtrlData pad = vitags_host_shim::poll_pad();
    switch (button) {
        case GAMEPAD_BUTTON_LEFT_FACE_UP:     return (pad.buttons & SCE_CTRL_UP) != 0u;
        case GAMEPAD_BUTTON_LEFT_FACE_DOWN:   return (pad.buttons & SCE_CTRL_DOWN) != 0u;
        case GAMEPAD_BUTTON_LEFT_FACE_LEFT:   return (pad.buttons & SCE_CTRL_LEFT) != 0u;
        case GAMEPAD_BUTTON_LEFT_FACE_RIGHT:  return (pad.buttons & SCE_CTRL_RIGHT) != 0u;
        case GAMEPAD_BUTTON_RIGHT_FACE_UP:    return (pad.buttons & SCE_CTRL_TRIANGLE) != 0u;
        case GAMEPAD_BUTTON_RIGHT_FACE_RIGHT: return (pad.buttons & SCE_CTRL_CIRCLE) != 0u;
        case GAMEPAD_BUTTON_RIGHT_FACE_DOWN:  return (pad.buttons & SCE_CTRL_CROSS) != 0u;
        case GAMEPAD_BUTTON_RIGHT_FACE_LEFT:  return (pad.buttons & SCE_CTRL_SQUARE) != 0u;
        case GAMEPAD_BUTTON_LEFT_TRIGGER_1:   return (pad.buttons & SCE_CTRL_LTRIGGER) != 0u;
        case GAMEPAD_BUTTON_RIGHT_TRIGGER_1:  return (pad.buttons & SCE_CTRL_RTRIGGER) != 0u;
        case GAMEPAD_BUTTON_MIDDLE_RIGHT:     return (pad.buttons & SCE_CTRL_START) != 0u;
        case GAMEPAD_BUTTON_MIDDLE_LEFT:      return (pad.buttons & SCE_CTRL_SELECT) != 0u;
        default: return false;
    }
#else
    (void)gamepad;
    (void)button;
    return false;
#endif
}

inline float GetGamepadAxisMovement(int gamepad, int axis) {
#if defined(__vita__)
    if (gamepad != 0) {
        return 0.0f;
    }
    const SceCtrlData pad = vitags_host_shim::poll_pad();
    auto norm = [](unsigned char v) -> float {
        return (static_cast<float>(v) - 127.5f) / 127.5f;
    };
    switch (axis) {
        case GAMEPAD_AXIS_LEFT_X:  return norm(pad.lx);
        case GAMEPAD_AXIS_LEFT_Y:  return norm(pad.ly);
        case GAMEPAD_AXIS_RIGHT_X: return norm(pad.rx);
        case GAMEPAD_AXIS_RIGHT_Y: return norm(pad.ry);
        default: return 0.0f;
    }
#else
    (void)gamepad;
    (void)axis;
    return 0.0f;
#endif
}

inline bool IsKeyDown(int) { return false; }

// ---- Audio No-Op Stubs (matches upstream raylib-vita) ----

inline void InitAudioDevice() {}
inline void CloseAudioDevice() {}
inline AudioStream LoadAudioStream(unsigned int, unsigned int, unsigned int) { return AudioStream{}; }
inline bool IsAudioStreamValid(AudioStream) { return false; }
inline void SetAudioStreamCallback(AudioStream, AudioCallback) {}
inline void PlayAudioStream(AudioStream) {}
inline void StopAudioStream(AudioStream) {}
inline void UnloadAudioStream(AudioStream) {}
inline Wave LoadWaveFromMemory(const char *, const unsigned char *, int) { return Wave{}; }
inline void UnloadWave(Wave) {}
inline Sound LoadSoundFromWave(Wave) { return Sound{}; }
inline void UnloadSound(Sound) {}
inline void PlaySound(Sound) {}
inline void StopSound(Sound) {}
inline bool IsSoundPlaying(Sound) { return false; }
inline void SetSoundPitch(Sound, float) {}
inline void SetSoundVolume(Sound, float) {}

#endif // VITAGS_HOST_SHIM_RAYLIB_H
