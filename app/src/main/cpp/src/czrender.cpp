#include "czrender.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace cz {

static inline int clampi(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline void blendpixel(uint8_t* dst,
                              uint8_t sr, uint8_t sg, uint8_t sb, uint8_t sa) {
    if (sa == 0) return;
    if (sa == 255) {
        dst[0] = sr; dst[1] = sg; dst[2] = sb; dst[3] = 255;
        return;
    }
    uint32_t ia = 255u - sa;
    dst[0] = (uint8_t)((sr * sa + dst[0] * ia + 127) / 255);
    dst[1] = (uint8_t)((sg * sa + dst[1] * ia + 127) / 255);
    dst[2] = (uint8_t)((sb * sa + dst[2] * ia + 127) / 255);
    uint32_t na = sa + (dst[3] * ia + 127) / 255;
    dst[3] = (uint8_t)(na > 255 ? 255 : na);
}

[[gnu::hot]]
static void rastertriangle(framebuffer& fb, const fontatlas& atlas,
                           const ImDrawVert& v0,
                           const ImDrawVert& v1,
                           const ImDrawVert& v2,
                           int clipx0, int clipy0, int clipx1, int clipy1,
                           float scalex, float scaley,
                           float originx, float originy) {
    float x0 = (v0.pos.x - originx) * scalex;
    float y0 = (v0.pos.y - originy) * scaley;
    float x1 = (v1.pos.x - originx) * scalex;
    float y1 = (v1.pos.y - originy) * scaley;
    float x2 = (v2.pos.x - originx) * scalex;
    float y2 = (v2.pos.y - originy) * scaley;

    float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    if (std::fabs(area) < 1e-6f) return;
    float sign = area < 0.0f ? -1.0f : 1.0f;
    float invarea = sign / area;

    int minx = (int)std::floor(std::fmin(x0, std::fmin(x1, x2)));
    int miny = (int)std::floor(std::fmin(y0, std::fmin(y1, y2)));
    int maxx = (int)std::ceil (std::fmax(x0, std::fmax(x1, x2)));
    int maxy = (int)std::ceil (std::fmax(y0, std::fmax(y1, y2)));

    if (minx < clipx0) minx = clipx0;
    if (miny < clipy0) miny = clipy0;
    if (maxx > clipx1 - 1) maxx = clipx1 - 1;
    if (maxy > clipy1 - 1) maxy = clipy1 - 1;
    if (maxx < minx || maxy < miny) return;

    float dw0dx = (y1 - y2) * invarea;
    float dw0dy = (x2 - x1) * invarea;
    float dw1dx = (y2 - y0) * invarea;
    float dw1dy = (x0 - x2) * invarea;
    float dw2dx = (y0 - y1) * invarea;
    float dw2dy = (x1 - x0) * invarea;

    float sx = (float)minx + 0.5f;
    float sy = (float)miny + 0.5f;
    float w0_row = ((x2 - x1) * (sy - y1) - (y2 - y1) * (sx - x1)) * invarea;
    float w1_row = ((x0 - x2) * (sy - y2) - (y0 - y2) * (sx - x2)) * invarea;
    float w2_row = ((x1 - x0) * (sy - y0) - (y1 - y0) * (sx - x0)) * invarea;

    int aw = atlas.w, ah = atlas.h;
    const uint8_t* apx = atlas.px;
    if (aw <= 0 || ah <= 0 || !apx) return;
    int aw_m1 = aw - 1;
    int ah_m1 = ah - 1;

    const float inv255 = 1.0f / 255.0f;

    bool const_uv  = (v0.uv.x == v1.uv.x) && (v1.uv.x == v2.uv.x)
                  && (v0.uv.y == v1.uv.y) && (v1.uv.y == v2.uv.y);
    bool const_col = (v0.col == v1.col) && (v1.col == v2.col);

    if (const_uv && const_col) {
        int sxi = (int)(v0.uv.x * (float)aw);
        int syi = (int)(v0.uv.y * (float)ah);
        if (sxi < 0) sxi = 0; else if (sxi > aw_m1) sxi = aw_m1;
        if (syi < 0) syi = 0; else if (syi > ah_m1) syi = ah_m1;
        const uint8_t* p = apx + ((size_t)syi * aw + sxi) * 4;
        uint32_t ar = p[0], ag = p[1], ab = p[2], aa = p[3];

        uint32_t vr = (v0.col >>  0) & 0xFF;
        uint32_t vg = (v0.col >>  8) & 0xFF;
        uint32_t vb = (v0.col >> 16) & 0xFF;
        uint32_t va = (v0.col >> 24) & 0xFF;

        uint32_t fr = (vr * ar + 127) / 255;
        uint32_t fg = (vg * ag + 127) / 255;
        uint32_t fb2= (vb * ab + 127) / 255;
        uint32_t fa = (va * aa + 127) / 255;
        if (fa == 0) return;

        uint8_t cr = (uint8_t)fr;
        uint8_t cg = (uint8_t)fg;
        uint8_t cb = (uint8_t)fb2;
        uint8_t ca = (uint8_t)fa;

        float sw0 = w0_row * sign;
        float sw1 = w1_row * sign;
        float sw2 = w2_row * sign;
        float sdw0x = dw0dx * sign;
        float sdw1x = dw1dx * sign;
        float sdw2x = dw2dx * sign;
        float sdw0y = dw0dy * sign;
        float sdw1y = dw1dy * sign;
        float sdw2y = dw2dy * sign;

        for (int py = miny; py <= maxy; ++py) {
            float w0 = sw0;
            float w1 = sw1;
            float w2 = sw2;
            uint8_t* dstrow = fb.px + (size_t)(fb.h - 1 - py) * fb.w * 4;

            for (int px = minx; px <= maxx; ++px) {
                if (w0 >= 0.0f && w1 >= 0.0f && w2 >= 0.0f) {
                    blendpixel(dstrow + px * 4, cr, cg, cb, ca);
                }
                w0 += sdw0x; w1 += sdw1x; w2 += sdw2x;
            }
            sw0 += sdw0y; sw1 += sdw1y; sw2 += sdw2y;
        }
        return;
    }

    float r0 = (float)((v0.col >>  0) & 0xFF);
    float g0 = (float)((v0.col >>  8) & 0xFF);
    float b0 = (float)((v0.col >> 16) & 0xFF);
    float a0 = (float)((v0.col >> 24) & 0xFF);
    float r1c= (float)((v1.col >>  0) & 0xFF);
    float g1c= (float)((v1.col >>  8) & 0xFF);
    float b1c= (float)((v1.col >> 16) & 0xFF);
    float a1c= (float)((v1.col >> 24) & 0xFF);
    float r2c= (float)((v2.col >>  0) & 0xFF);
    float g2c= (float)((v2.col >>  8) & 0xFF);
    float b2c= (float)((v2.col >> 16) & 0xFF);
    float a2c= (float)((v2.col >> 24) & 0xFF);

    float dudx = dw0dx*v0.uv.x + dw1dx*v1.uv.x + dw2dx*v2.uv.x;
    float dvdx = dw0dx*v0.uv.y + dw1dx*v1.uv.y + dw2dx*v2.uv.y;
    float dudy = dw0dy*v0.uv.x + dw1dy*v1.uv.x + dw2dy*v2.uv.x;
    float dvdy = dw0dy*v0.uv.y + dw1dy*v1.uv.y + dw2dy*v2.uv.y;

    float drdx = dw0dx*r0 + dw1dx*r1c + dw2dx*r2c;
    float dgdx = dw0dx*g0 + dw1dx*g1c + dw2dx*g2c;
    float dbdx = dw0dx*b0 + dw1dx*b1c + dw2dx*b2c;
    float dadx = dw0dx*a0 + dw1dx*a1c + dw2dx*a2c;
    float drdy = dw0dy*r0 + dw1dy*r1c + dw2dy*r2c;
    float dgdy = dw0dy*g0 + dw1dy*g1c + dw2dy*g2c;
    float dbdy = dw0dy*b0 + dw1dy*b1c + dw2dy*b2c;
    float dady = dw0dy*a0 + dw1dy*a1c + dw2dy*a2c;

    float u_row = w0_row*v0.uv.x + w1_row*v1.uv.x + w2_row*v2.uv.x;
    float v_row = w0_row*v0.uv.y + w1_row*v1.uv.y + w2_row*v2.uv.y;
    float r_row = w0_row*r0 + w1_row*r1c + w2_row*r2c;
    float g_row = w0_row*g0 + w1_row*g1c + w2_row*g2c;
    float b_row = w0_row*b0 + w1_row*b1c + w2_row*b2c;
    float a_row = w0_row*a0 + w1_row*a1c + w2_row*a2c;

    w0_row *= sign; w1_row *= sign; w2_row *= sign;
    float dw0 = dw0dx * sign;
    float dw1 = dw1dx * sign;
    float dw2 = dw2dx * sign;
    float dw0y_s = dw0dy * sign;
    float dw1y_s = dw1dy * sign;
    float dw2y_s = dw2dy * sign;

    for (int py = miny; py <= maxy; ++py) {
        float w0 = w0_row;
        float w1 = w1_row;
        float w2 = w2_row;
        float u  = u_row;
        float v  = v_row;
        float r  = r_row;
        float g  = g_row;
        float b  = b_row;
        float a  = a_row;

        uint8_t* dstrow = fb.px + (size_t)(fb.h - 1 - py) * fb.w * 4;

        for (int px = minx; px <= maxx; ++px) {
            if (w0 >= 0.0f && w1 >= 0.0f && w2 >= 0.0f) {
                int sxi = (int)(u * (float)aw);
                int syi = (int)(v * (float)ah);
                if (sxi < 0) sxi = 0; else if (sxi > aw_m1) sxi = aw_m1;
                if (syi < 0) syi = 0; else if (syi > ah_m1) syi = ah_m1;
                const uint8_t* p = apx + ((size_t)syi * aw + sxi) * 4;
                uint32_t ar = p[0], ag = p[1], ab = p[2], aa = p[3];

                uint32_t fr = (uint32_t)((r * ar) * inv255 + 0.5f);
                uint32_t fg = (uint32_t)((g * ag) * inv255 + 0.5f);
                uint32_t fb2= (uint32_t)((b * ab) * inv255 + 0.5f);
                uint32_t fa = (uint32_t)((a * aa) * inv255 + 0.5f);
                if (fr > 255) fr = 255;
                if (fg > 255) fg = 255;
                if (fb2> 255) fb2= 255;
                if (fa > 255) fa = 255;
                if (fa != 0)
                    blendpixel(dstrow + px * 4, (uint8_t)fr, (uint8_t)fg, (uint8_t)fb2, (uint8_t)fa);
            }
            w0 += dw0; w1 += dw1; w2 += dw2;
            u  += dudx;  v  += dvdx;
            r  += drdx;  g  += dgdx;  b  += dbdx;  a  += dadx;
        }
        w0_row += dw0y_s; w1_row += dw1y_s; w2_row += dw2y_s;
        u_row  += dudy;  v_row  += dvdy;
        r_row  += drdy;  g_row  += dgdy;  b_row  += dbdy;  a_row  += dady;
    }
}

void blitscaled(framebuffer& fb, int dx, int dy, int dw, int dh,
                const uint8_t* src, int sw, int sh) {
    if (!fb.px || !src || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;
    int x0 = std::max(0, dx);
    int y0 = std::max(0, dy);
    int x1 = std::min(fb.w, dx + dw);
    int y1 = std::min(fb.h, dy + dh);
    if (x0 >= x1 || y0 >= y1) return;
    int swm1 = sw - 1;
    int shm1 = sh - 1;
    for (int py = y0; py < y1; ++py) {
        int syi = ((py - dy) * sh) / dh;
        if (syi < 0) syi = 0; else if (syi > shm1) syi = shm1;
        uint8_t* dstrow = fb.px + (size_t)(fb.h - 1 - py) * fb.w * 4;
        const uint8_t* srcrow = src + (size_t)syi * sw * 4;
        for (int px = x0; px < x1; ++px) {
            int sxi = ((px - dx) * sw) / dw;
            if (sxi < 0) sxi = 0; else if (sxi > swm1) sxi = swm1;
            const uint8_t* p = srcrow + (size_t)sxi * 4;
            blendpixel(dstrow + px * 4, p[0], p[1], p[2], p[3]);
        }
    }
}

void rasterizedrawdata(ImDrawData* dd, framebuffer& fb, const fontatlas& atlas,
                       const texentry* extra, int nextra, bool clear) {
    if (!fb.px || fb.w <= 0 || fb.h <= 0) return;
    if (clear) std::memset(fb.px, 0, (size_t)fb.w * fb.h * 4);
    if (!dd || dd->CmdListsCount == 0) return;

    float dispw = dd->DisplaySize.x;
    float disph = dd->DisplaySize.y;
    if (dispw <= 0 || disph <= 0) return;

    float scalex = (float)fb.w / dispw;
    float scaley = (float)fb.h / disph;
    float originx = dd->DisplayPos.x;
    float originy = dd->DisplayPos.y;

    for (int n = 0; n < dd->CmdListsCount; n++) {
        const ImDrawList* cmdlist = dd->CmdLists[n];
        const ImDrawVert* vtx = cmdlist->VtxBuffer.Data;
        const ImDrawIdx* idx = cmdlist->IdxBuffer.Data;

        for (int ci = 0; ci < cmdlist->CmdBuffer.Size; ci++) {
            const ImDrawCmd* pcmd = &cmdlist->CmdBuffer[ci];
            if (pcmd->UserCallback) continue;

            fontatlas curtex = atlas;
            if (extra && nextra > 0) {
                for (int ti = 0; ti < nextra; ++ti) {
                    if (extra[ti].id == pcmd->TextureId) {
                        curtex.w  = extra[ti].w;
                        curtex.h  = extra[ti].h;
                        curtex.px = extra[ti].px;
                        break;
                    }
                }
            }

            ImVec4 clip = pcmd->ClipRect;
            int cx0 = (int)std::floor((clip.x - originx) * scalex);
            int cy0 = (int)std::floor((clip.y - originy) * scaley);
            int cx1 = (int)std::ceil ((clip.z - originx) * scalex);
            int cy1 = (int)std::ceil ((clip.w - originy) * scaley);
            cx0 = clampi(cx0, 0, fb.w);
            cy0 = clampi(cy0, 0, fb.h);
            cx1 = clampi(cx1, 0, fb.w);
            cy1 = clampi(cy1, 0, fb.h);
            if (cx1 <= cx0 || cy1 <= cy0) continue;

            for (unsigned int i = 0; i < pcmd->ElemCount; i += 3) {
                ImDrawIdx i0 = idx[pcmd->IdxOffset + i + 0];
                ImDrawIdx i1 = idx[pcmd->IdxOffset + i + 1];
                ImDrawIdx i2 = idx[pcmd->IdxOffset + i + 2];
                const ImDrawVert& a = vtx[pcmd->VtxOffset + i0];
                const ImDrawVert& b = vtx[pcmd->VtxOffset + i1];
                const ImDrawVert& c = vtx[pcmd->VtxOffset + i2];

                rastertriangle(fb, curtex, a, b, c,
                               cx0, cy0, cx1, cy1,
                               scalex, scaley, originx, originy);
            }
        }
    }
}

void backgroundbuild(background& bg, int w, int h) {
    if (w <= 0 || h <= 0) return;
    bg.w = w;
    bg.h = h;
    bg.ang = (uint8_t*)std::malloc((size_t)w * h);
    bg.rad = (uint8_t*)std::malloc((size_t)w * h);
    bg.vig = (uint8_t*)std::malloc((size_t)w * h);
    if (!bg.ang || !bg.rad || !bg.vig) return;

    const float pi  = 3.14159265358979323846f;
    const float two = pi * 2.0f;
    float cx = w * 0.5f;
    float cy = h * 0.5f;
    float maxr = std::sqrt(cx * cx + cy * cy);
    float r0   = 2.0f;
    float lr0  = std::log(r0);
    float lrng = std::log(maxr) - lr0;
    if (lrng < 0.001f) lrng = 0.001f;

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float dx = (float)x - cx;
            float dy = (float)y - cy;
            float r  = std::sqrt(dx * dx + dy * dy);
            float a  = std::atan2(dy, dx);
            float an = a / two + 0.5f;

            float rr = r < r0 ? r0 : r;
            float rn = (std::log(rr) - lr0) / lrng;

            float wob = std::sin(a * 3.0f + 0.9f) * 0.012f
                      + std::sin(a * 7.0f - 2.1f) * 0.006f
                      + std::sin(a * 5.0f + 1.7f) * 0.008f;
            rn += wob;

            uint32_t hsh = (uint32_t)(x * 73856093) ^ (uint32_t)(y * 19349663);
            rn += (((hsh >> 8) & 0xFF) * (1.0f / 255.0f) - 0.5f) * 0.006f;

            if (rn < 0.0f) rn = 0.0f;
            if (rn > 1.0f) rn = 1.0f;

            int idx = y * w + x;
            bg.ang[idx] = (uint8_t)(an * 255.0f);
            bg.rad[idx] = (uint8_t)(rn * 255.0f);

            float edge = r / maxr;
            if (edge > 1.0f) edge = 1.0f;
            float v = 1.0f - edge * 0.55f;
            if (v < 0.0f) v = 0.0f;
            bg.vig[idx] = (uint8_t)(v * 255.0f);
        }
    }
}

void backgroundlut(background& bg, ImU32 dark, ImU32 bright, float linewidth) {
    float dr = (float)((dark   >>  0) & 0xFF);
    float dg = (float)((dark   >>  8) & 0xFF);
    float db = (float)((dark   >> 16) & 0xFF);
    float da = (float)((dark   >> 24) & 0xFF);
    float br = (float)((bright >>  0) & 0xFF);
    float bgc= (float)((bright >>  8) & 0xFF);
    float bb = (float)((bright >> 16) & 0xFF);
    float ba = (float)((bright >> 24) & 0xFF);
    if (linewidth < 0.01f) linewidth = 0.01f;

    for (int i = 0; i < 256; ++i) {
        float t = (float)i / 255.0f;
        float d = t < 0.5f ? t : 1.0f - t;
        float line = d < linewidth ? 1.0f - d / linewidth : 0.0f;
        line = line * line * (3.0f - 2.0f * line);
        float r = dr + (br  - dr ) * line;
        float g = dg + (bgc - dg ) * line;
        float b = db + (bb  - db ) * line;
        float a = da + (ba  - da ) * line;
        bg.lut[i] = ((uint32_t)(a + 0.5f) << 24)
                  | ((uint32_t)(b + 0.5f) << 16)
                  | ((uint32_t)(g + 0.5f) <<  8)
                  |  (uint32_t)(r + 0.5f);
    }
}

[[gnu::hot]]
void backgroundfill(framebuffer& fb, const background& bg,
                    float rotation, float coils) {
    if (!fb.px || !bg.ang || !bg.rad || !bg.vig) return;
    if (fb.w != bg.w || fb.h != bg.h) return;
    int n = fb.w * fb.h;
    const float inv255 = 1.0f / 255.0f;

    uint8_t* px = fb.px;
    for (int i = 0; i < n; ++i) {
        float a  = bg.ang[i] * inv255;
        float rr = bg.rad[i] * inv255;
        float pf = a + rr * coils + rotation;
        pf -= (float)(int)pf;
        int li = (int)(pf * 256.0f);
        li &= 0xFF;

        uint32_t c = bg.lut[li];
        uint32_t vg = bg.vig[i];
        px[0] = (uint8_t)(((c & 0xFF) * vg) >> 8);
        px[1] = (uint8_t)((((c >> 8) & 0xFF) * vg) >> 8);
        px[2] = (uint8_t)((((c >> 16) & 0xFF) * vg) >> 8);
        px[3] = (uint8_t)((((c >> 24) & 0xFF) * vg) >> 8);
        px += 4;
    }
}

void paintintrobg(framebuffer& fb, float alpha, float t) {
    (void)t;
    if (!fb.px || fb.w <= 0 || fb.h <= 0) return;

    uint8_t  bga  = (uint8_t)(alpha * 255.0f);
    uint32_t dark = (uint32_t)bga << 24;
    uint32_t* d32 = (uint32_t*)fb.px;
    size_t    npx = (size_t)fb.w * fb.h;
    for (size_t i = 0; i < npx; ++i) d32[i] = dark;
}

static const float kLqFieldMax  = 1.75f;
static const int   kLqLutSize    = 512;

[[gnu::hot]]
void paintliquidglass(framebuffer& fb, float t) {
    if (!fb.px || fb.w <= 0 || fb.h <= 0) return;

    static bool lutready = false;
    static uint8_t lut[kLqLutSize * 3];
    if (!lutready) {
        for (int i = 0; i < kLqLutSize; ++i) {
            float field = (float)i / (float)(kLqLutSize - 1) * kLqFieldMax;
            float r, g, b;
            if (field < 0.40f) {
                float s = field / 0.40f;
                r = 14.0f + s * 40.0f; g = 12.0f + s * 16.0f; b = 11.0f + s * 8.0f;
            } else if (field < 0.85f) {
                float s = (field - 0.40f) / 0.45f;
                r = 54.0f + s * 120.0f; g = 28.0f + s * 46.0f; b = 19.0f + s * 8.0f;
            } else {
                float s = (field - 0.85f) / 0.90f;
                if (s > 1.0f) s = 1.0f;
                r = 174.0f + s * 70.0f; g = 74.0f + s * 70.0f; b = 27.0f + s * 20.0f;
            }
            float edge = 1.0f - std::fabs(field - 0.85f) * 3.0f;
            if (edge < 0.0f) edge = 0.0f;
            edge *= edge;
            r += edge * 110.0f; g += edge * 80.0f; b += edge * 45.0f;
            if (r > 255.0f) r = 255.0f;
            if (g > 255.0f) g = 255.0f;
            if (b > 255.0f) b = 255.0f;
            lut[i * 3 + 0] = (uint8_t)r;
            lut[i * 3 + 1] = (uint8_t)g;
            lut[i * 3 + 2] = (uint8_t)b;
        }
        lutready = true;
    }

    static float*   vig = nullptr;
    static uint8_t* cov = nullptr;
    static int vigw = 0, vigh = 0;
    if (!vig || !cov || vigw != fb.w || vigh != fb.h) {
        if (vig) std::free(vig);
        if (cov) std::free(cov);
        vig = (float*)std::malloc((size_t)fb.w * fb.h * sizeof(float));
        cov = (uint8_t*)std::malloc((size_t)fb.w * fb.h);
        vigw = fb.w; vigh = fb.h;
        if (vig && cov) {
            float iw = 1.0f / (float)fb.w, ih = 1.0f / (float)fb.h;
            float hw = (float)fb.w * 0.5f, hh = (float)fb.h * 0.5f;
            const float radius = 14.0f;
            for (int y = 0; y < fb.h; ++y) {
                float vy = (float)y * ih - 0.5f;
                float py = (float)y + 0.5f;
                for (int x = 0; x < fb.w; ++x) {
                    float vx = (float)x * iw - 0.5f;
                    float v = 1.0f - (vx * vx + vy * vy) * 0.42f;
                    if (v < 0.0f) v = 0.0f;
                    vig[(size_t)y * fb.w + x] = v;

                    float px = (float)x + 0.5f;
                    float dx = std::fabs(px - hw) - hw + radius;
                    float dy = std::fabs(py - hh) - hh + radius;
                    float ax = dx > 0.0f ? dx : 0.0f;
                    float ay = dy > 0.0f ? dy : 0.0f;
                    float inside = (dx > dy ? dx : dy);
                    if (inside > 0.0f) inside = 0.0f;
                    float d = inside + std::sqrt(ax * ax + ay * ay) - radius;
                    float c = 0.5f - d;
                    if (c < 0.0f) c = 0.0f; else if (c > 1.0f) c = 1.0f;
                    cov[(size_t)y * fb.w + x] = (uint8_t)(c * 165.0f);
                }
            }
        }
    }
    if (!vig || !cov) return;

    float bx[5], by[5];
    bx[0] = 0.30f + 0.20f * std::sin(t * 0.53f); by[0] = 0.40f + 0.18f * std::cos(t * 0.41f);
    bx[1] = 0.72f + 0.16f * std::cos(t * 0.71f); by[1] = 0.32f + 0.16f * std::sin(t * 0.63f);
    bx[2] = 0.52f + 0.22f * std::sin(t * 0.37f); by[2] = 0.68f + 0.14f * std::cos(t * 0.59f);
    bx[3] = 0.20f + 0.12f * std::cos(t * 0.83f); by[3] = 0.60f + 0.16f * std::sin(t * 0.47f);
    bx[4] = 0.62f + 0.14f * std::sin(t * 0.29f); by[4] = 0.50f + 0.20f * std::cos(t * 0.67f);
    const float br[5] = { 0.050f, 0.042f, 0.046f, 0.038f, 0.040f };

    static float xw[1024];
    static float yw[1024];
    int ww = fb.w < 1024 ? fb.w : 1024;
    int wh = fb.h < 1024 ? fb.h : 1024;
    for (int i = 0; i < ww; ++i) {
        float q = (float)i / (float)ww * 6.0f;
        xw[i] = (std::sin(q + t * 0.48f) + 0.6f * std::sin(q * 2.1f + t * 0.31f)) * 0.035f;
    }
    for (int i = 0; i < wh; ++i) {
        float q = (float)i / (float)wh * 6.0f;
        yw[i] = (std::cos(q + t * 0.55f) + 0.6f * std::cos(q * 2.3f - t * 0.37f)) * 0.035f;
    }

    float sheenpos = t * 0.18f;
    sheenpos -= (float)(int)sheenpos;
    sheenpos = sheenpos * 1.4f - 0.2f;

    uint32_t tnoise = (uint32_t)(t * 60.0f);
    float infw = 1.0f / (float)fb.w;
    float infh = 1.0f / (float)fb.h;
    const float lqscale = (float)(kLqLutSize - 1) / kLqFieldMax;
    const float invsheen = 1.0f / 0.10f;

    for (int py = 0; py < fb.h; ++py) {
        float fy  = (float)py * infh;
        float ywp = yw[py < 1024 ? py : 1023];
        float fyw = fy + ywp;
        const float*   vigrow = vig + (size_t)py * fb.w;
        const uint8_t* covrow = cov + (size_t)py * fb.w;
        uint8_t* row = fb.px + (size_t)(fb.h - 1 - py) * fb.w * 4;

        float diag = (0.0f + fy) * 0.5f;
        const float diagstep = infw * 0.5f;

        for (int px = 0; px < fb.w; ++px, diag += diagstep) {
            float fx  = (float)px * infw;
            float fxw = fx + xw[px < 1024 ? px : 1023];

            float field = 0.0f;
            for (int i = 0; i < 5; ++i) {
                float dx = fxw - bx[i];
                float dy = fyw - by[i];
                field += br[i] / (dx * dx + dy * dy + 0.0010f);
            }
            field *= vigrow[px];

            int li = (int)(field * lqscale);
            if (li < 0) li = 0; else if (li > kLqLutSize - 1) li = kLqLutSize - 1;
            const uint8_t* col = &lut[li * 3];
            float r = (float)col[0], g = (float)col[1], b = (float)col[2];

            float sd = std::fabs(diag - sheenpos);
            if (sd < 0.10f) {
                float sheen = 1.0f - sd * invsheen;
                sheen *= sheen;
                r += sheen * 55.0f; g += sheen * 45.0f; b += sheen * 32.0f;
            }

            uint32_t h = (uint32_t)(px * 73856093) ^ (uint32_t)(py * 19349663) ^ tnoise;
            float gr = (((h >> 9) & 0xFF) * (1.0f / 255.0f) - 0.5f) * 6.0f;
            r += gr; g += gr; b += gr;

            if (r < 0.0f) r = 0.0f; else if (r > 255.0f) r = 255.0f;
            if (g < 0.0f) g = 0.0f; else if (g > 255.0f) g = 255.0f;
            if (b < 0.0f) b = 0.0f; else if (b > 255.0f) b = 255.0f;

            row[px * 4 + 0] = (uint8_t)r;
            row[px * 4 + 1] = (uint8_t)g;
            row[px * 4 + 2] = (uint8_t)b;
            row[px * 4 + 3] = covrow[px];
        }
    }
}

}
