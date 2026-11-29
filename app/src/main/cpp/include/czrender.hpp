#pragma once
#include <cstdint>
#include "imgui.h"

namespace cz {

struct framebuffer {
    int w = 0, h = 0;
    uint8_t* px = nullptr;
};

struct fontatlas {
    int w = 0, h = 0;
    const uint8_t* px = nullptr;
};

struct texentry {
    ImTextureID id;
    int w, h;
    const uint8_t* px;
};

struct background {
    int w = 0, h = 0;
    uint8_t* ang = nullptr;
    uint8_t* rad = nullptr;
    uint8_t* vig = nullptr;
    uint32_t lut[256] = {};
};

void rasterizedrawdata(ImDrawData* dd, framebuffer& fb, const fontatlas& atlas,
                       const texentry* extra = nullptr, int nextra = 0,
                       bool clear = true);

void blitscaled(framebuffer& fb, int dx, int dy, int dw, int dh,
                const uint8_t* src, int sw, int sh);

void backgroundbuild(background& bg, int w, int h);
void backgroundlut(background& bg, ImU32 dark, ImU32 bright, float linewidth);
void backgroundfill(framebuffer& fb, const background& bg,
                    float rotation, float coils);

void paintintrobg(framebuffer& fb, float alpha, float t);

void paintliquidglass(framebuffer& fb, float t);

}
