// cbmf_gl.c - GL-бэкенд шрифтов CBMF для Android (порт cbmf_psp.c).
//
// Отличие от PSP-версии: вместо T4-текстуры + CLUT используется
// одноканальная R8 текстура-альфа-маска. Цвет текста задаётся вершиной,
// поэтому один и тот же кэш глифов работает с любым цветом.
//
// Слот-кеш и round-robin вытеснение сохранены из оригинала:
// глифы маленькие, кэш всегда попадает в hot path.

#include "cbmf_gl.h"
#include "platform.h"

#include <GLES2/gl2.h>

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define FONT_COUNT 5

#define FONT_IDX_9  0
#define FONT_IDX_12 1
#define FONT_IDX_16 2
#define FONT_IDX_23 3
#define FONT_IDX_24 4

#define CBMF_EMPTY_SLOT 0xFFFFFFFFu

// Размеры текстуры-кэша (в пикселях)
#define TEX_W    128
#define TEX_H    128
#define TEX23_W  256

typedef struct {
    const CbmfFont *font;

    uint8_t *tex_pixels;   // R8 альфа-маска (1 байт на пиксель)
    uint16_t tex_width;
    uint16_t tex_height;

    uint16_t slot_width;
    uint16_t slot_height;
    uint16_t slots_x;
    uint16_t slots_y;
    uint16_t slot_count;

    uint32_t *slot_codepoints;

    uint16_t next_slot;
    bool     tex_dirty;
    GLuint   gl_tex;
} CbmfGlRenderer;

static const char *s_font_paths[FONT_COUNT] = {
    "fonts/0012-0002.cbmf",
    "fonts/0015-0064.cbmf",
    "fonts/0019-0128.cbmf",
    "fonts/0026-0002.cbmf",
    "fonts/0027-0032.cbmf",
};

static const int s_font_heights[FONT_COUNT] = { 9, 12, 16, 23, 24 };

// slot_w чётный - обязательно для выравнивания байт T4 (sx >> 1)
static const uint16_t s_slot_w[FONT_COUNT] = { 12, 14, 18, 24, 16 };
static const uint16_t s_slot_h[FONT_COUNT] = {  9, 12, 16, 23, 24 };

static const uint16_t s_tex_w[FONT_COUNT]  = { TEX_W, TEX_W, TEX_W, TEX23_W, TEX_W };
static const uint16_t s_tex_h[FONT_COUNT]  = { TEX_H, TEX_H, TEX_H, TEX_H,   TEX_H };

static uint32_t s_slots9 [140];
static uint32_t s_slots12[ 90];
static uint32_t s_slots16[ 56];
static uint32_t s_slots23[ 50];
static uint32_t s_slots24[ 40];

static uint32_t *s_slot_bufs[FONT_COUNT] = {
    s_slots9, s_slots12, s_slots16, s_slots23, s_slots24
};
static const uint16_t s_slot_counts[FONT_COUNT] = { 140, 90, 56, 50, 40 };

static void        *s_font_data[FONT_COUNT];
static CbmfFont     s_fonts[FONT_COUNT];
static CbmfGlRenderer s_renderers[FONT_COUNT];

// ------------------------------------------------------------------
// UTF-8 декодирование (идентично PSP-версии)
// ------------------------------------------------------------------

static int decode_utf8_one(const char **cursor, uint32_t *out_cp) {
    const uint8_t *s;
    uint32_t cp;
    uint8_t b0;

    if (!cursor || !*cursor || !out_cp) return CBMF_ERR_NULL;

    s = (const uint8_t *)(*cursor);
    b0 = s[0];
    if (b0 == 0) return CBMF_ERR_NOT_FOUND;

    if (b0 < 0x80u) {
        *out_cp = (uint32_t)b0;
        *cursor += 1;
        return CBMF_OK;
    }

    if ((b0 & 0xE0u) == 0xC0u) {
        uint8_t b1 = s[1];
        if ((b1 & 0xC0u) != 0x80u) return CBMF_ERR_BAD_UTF8;
        cp = ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(b1 & 0x3Fu);
        if (cp < 0x80u) return CBMF_ERR_BAD_UTF8;
        *out_cp = cp;
        *cursor += 2;
        return CBMF_OK;
    }

    if ((b0 & 0xF0u) == 0xE0u) {
        uint8_t b1 = s[1];
        uint8_t b2 = s[2];
        if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) return CBMF_ERR_BAD_UTF8;
        cp = ((uint32_t)(b0 & 0x0Fu) << 12) |
             ((uint32_t)(b1 & 0x3Fu) << 6) |
             (uint32_t)(b2 & 0x3Fu);
        if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) return CBMF_ERR_BAD_UTF8;
        *out_cp = cp;
        *cursor += 3;
        return CBMF_OK;
    }

    if ((b0 & 0xF8u) == 0xF0u) {
        uint8_t b1 = s[1];
        uint8_t b2 = s[2];
        uint8_t b3 = s[3];
        if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u ||
            (b3 & 0xC0u) != 0x80u) return CBMF_ERR_BAD_UTF8;
        cp = ((uint32_t)(b0 & 0x07u) << 18) |
             ((uint32_t)(b1 & 0x3Fu) << 12) |
             ((uint32_t)(b2 & 0x3Fu) << 6) |
             (uint32_t)(b3 & 0x3Fu);
        if (cp < 0x10000u || cp > 0x10FFFFu) return CBMF_ERR_BAD_UTF8;
        *out_cp = cp;
        *cursor += 4;
        return CBMF_OK;
    }

    return CBMF_ERR_BAD_UTF8;
}

static int get_glyph_with_fallback(const CbmfFont *font, uint32_t codepoint,
                                   CbmfGlyphView *out) {
    int rc = cbmf_get_glyph(font, codepoint, out);
    if (rc == CBMF_OK) return CBMF_OK;
    if (rc != CBMF_ERR_NOT_FOUND || !font) return rc;
    if (font->fallback_codepoint == codepoint) return CBMF_ERR_NOT_FOUND;
    return cbmf_get_glyph(font, font->fallback_codepoint, out);
}

// ------------------------------------------------------------------
// Кэш глифов
// ------------------------------------------------------------------

static void clear_slot(CbmfGlRenderer *r, uint16_t slot) {
    uint16_t sx = (uint16_t)((slot % r->slots_x) * r->slot_width);
    uint16_t sy = (uint16_t)((slot / r->slots_x) * r->slot_height);
    uint16_t y;
    for (y = 0; y < r->slot_height; ++y) {
        uint8_t *dst = r->tex_pixels + (uint32_t)(sy + y) * r->tex_width + sx;
        memset(dst, 0, r->slot_width);
    }
}

// Распаковывает T4-битмаску глифа (1 бит на пиксель) в R8 (1 байт на пиксель).
// В CBMF битмаска хранится построчно: row_bytes байт на строку,
// в каждом байте 8 пикселей, старший бит - левый.
static int unpack_glyph_to_slot(CbmfGlRenderer *r, const CbmfGlyphView *glyph,
                                uint16_t slot) {
    if (!r || !glyph) return CBMF_ERR_NULL;
    if (glyph->width > r->slot_width || glyph->height > r->slot_height) {
        return CBMF_ERR_BAD_BOUNDS;
    }

    clear_slot(r, slot);

    uint16_t sx = (uint16_t)((slot % r->slots_x) * r->slot_width);
    uint16_t sy = (uint16_t)((slot / r->slots_x) * r->slot_height);

    for (uint16_t y = 0; y < glyph->height; ++y) {
        const uint8_t *src = glyph->bitmap + (uint32_t)y * glyph->row_bytes;
        uint8_t *dst = r->tex_pixels + (uint32_t)(sy + y) * r->tex_width + sx;

        for (uint16_t x = 0; x < glyph->width; ++x) {
            uint16_t byte_index = (uint16_t)(x >> 3);
            uint8_t  bit_index  = (uint8_t)(7u - (x & 7u));
            uint8_t  bit = 0;

            if (byte_index < glyph->row_bytes) {
                bit = (src[byte_index] >> bit_index) & 1u;
            }
            dst[x] = bit ? 255u : 0u;
        }
    }

    r->slot_codepoints[slot] = glyph->codepoint;
    r->tex_dirty = true;
    return CBMF_OK;
}

static int find_cached_slot(const CbmfGlRenderer *r, uint32_t codepoint,
                            uint16_t *out_slot) {
    for (uint16_t i = 0; i < r->slot_count; ++i) {
        if (r->slot_codepoints[i] == codepoint) {
            *out_slot = i;
            return CBMF_OK;
        }
    }
    return CBMF_ERR_NOT_FOUND;
}

static int get_cached_slot(CbmfGlRenderer *r, const CbmfGlyphView *glyph,
                           uint16_t *out_slot) {
    int rc = find_cached_slot(r, glyph->codepoint, out_slot);
    if (rc == CBMF_OK) return CBMF_OK;

    uint16_t slot = r->next_slot;
    r->next_slot = (uint16_t)((r->next_slot + 1u) % r->slot_count);
    rc = unpack_glyph_to_slot(r, glyph, slot);
    if (rc != CBMF_OK) return rc;
    *out_slot = slot;
    return CBMF_OK;
}

// ------------------------------------------------------------------
// Загрузка шрифтов
// ------------------------------------------------------------------

static int load_and_mount(int idx) {
    FILE *f = fopen(s_font_paths[idx], "rb");
    if (!f) return -1;

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0) { fclose(f); return -1; }

    void *buf = malloc((size_t)size);
    if (!buf) { fclose(f); return -1; }

    if ((long)fread(buf, 1, (size_t)size, f) != size) {
        free(buf);
        fclose(f);
        return -1;
    }
    fclose(f);

    int rc = cbmf_mount(&s_fonts[idx], buf, (size_t)size);
    if (rc != CBMF_OK) { free(buf); return rc; }

    s_font_data[idx] = buf;
    return CBMF_OK;
}

static int init_renderer(int idx) {
    CbmfGlRenderer *r = &s_renderers[idx];

    r->tex_width  = s_tex_w[idx];
    r->tex_height = s_tex_h[idx];
    r->slot_width = s_slot_w[idx];
    r->slot_height = s_slot_h[idx];
    r->slots_x = (uint16_t)(r->tex_width / r->slot_width);
    r->slots_y = (uint16_t)(r->tex_height / r->slot_height);
    r->slot_count = s_slot_counts[idx];
    r->slot_codepoints = s_slot_bufs[idx];
    r->font = &s_fonts[idx];

    size_t tex_size = (size_t)r->tex_width * r->tex_height;
    r->tex_pixels = (uint8_t*)calloc(1, tex_size);
    if (!r->tex_pixels) return -1;

    for (uint16_t i = 0; i < r->slot_count; ++i) {
        r->slot_codepoints[i] = CBMF_EMPTY_SLOT;
    }
    r->next_slot = 0;

    // Создаём GL текстуру
    glGenTextures(1, &r->gl_tex);
    glBindTexture(GL_TEXTURE_2D, r->gl_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, (GLsizei)r->tex_width,
                 (GLsizei)r->tex_height, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE,
                 r->tex_pixels);

    return 0;
}

int cbmf_gl_init(void) {
    memset(s_font_data, 0, sizeof(s_font_data));
    memset(s_renderers, 0, sizeof(s_renderers));

    for (int i = 0; i < FONT_COUNT; i++) {
        int rc = load_and_mount(i);
        if (rc != CBMF_OK) {
            __android_log_print(ANDROID_LOG_ERROR, "bounce",
                                "Failed to load font %s (rc=%d)",
                                s_font_paths[i], rc);
            return rc;
        }
        if (init_renderer(i) != 0) return -1;
    }
    return 0;
}

void cbmf_gl_shutdown(void) {
    for (int i = 0; i < FONT_COUNT; i++) {
        if (s_renderers[i].gl_tex) {
            glDeleteTextures(1, &s_renderers[i].gl_tex);
            s_renderers[i].gl_tex = 0;
        }
        if (s_renderers[i].tex_pixels) {
            free(s_renderers[i].tex_pixels);
            s_renderers[i].tex_pixels = NULL;
        }
        if (s_font_data[i]) {
            free(s_font_data[i]);
            s_font_data[i] = NULL;
        }
    }
}

static int height_to_idx(int font_height) {
    for (int i = 0; i < FONT_COUNT; i++) {
        if (s_font_heights[i] == font_height) return i;
    }
    return FONT_IDX_9;
}

// ------------------------------------------------------------------
// Отрисовка
// ------------------------------------------------------------------

typedef struct {
    float u, v;
    uint32_t color;
    float x, y;
} GlyphVert;

#define GLYPH_VERT_COUNT 6

static void sync_texture_if_dirty(CbmfGlRenderer *r) {
    if (!r->tex_dirty) return;
    glBindTexture(GL_TEXTURE_2D, r->gl_tex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                    (GLsizei)r->tex_width, (GLsizei)r->tex_height,
                    GL_LUMINANCE, GL_UNSIGNED_BYTE, r->tex_pixels);
    r->tex_dirty = false;
}

void cbmf_gl_draw_utf8(int x, int y, const char *text, uint32_t color,
                       int font_height) {
    if (!text || *text == '\0') return;

    CbmfGlRenderer *r = &s_renderers[height_to_idx(font_height)];
    if (!r || !r->font || !r->tex_pixels) return;

    const char *p = text;
    int pen_x = x;

    GlyphVert verts[GLYPH_VERT_COUNT];
    int vert_count = 0;

    while (*p) {
        uint32_t cp;
        CbmfGlyphView glyph;
        int rc;

        rc = decode_utf8_one(&p, &cp);
        if (rc != CBMF_OK) return;

        rc = get_glyph_with_fallback(r->font, cp, &glyph);
        if (rc != CBMF_OK) return;

        if (glyph.width > r->slot_width || glyph.height > r->slot_height) return;

        uint16_t slot;
        rc = get_cached_slot(r, &glyph, &slot);
        if (rc != CBMF_OK) return;

        sync_texture_if_dirty(r);

        uint16_t u0 = (uint16_t)((slot % r->slots_x) * r->slot_width);
        uint16_t v0 = (uint16_t)((slot / r->slots_x) * r->slot_height);
        float u1 = (float)(u0 + glyph.width);
        float v1 = (float)(v0 + glyph.height);

        float gx = (float)(pen_x + (int)glyph.offset_x);
        float gy = (float)(y + (int)glyph.offset_y);
        float gx1 = gx + (float)glyph.width;
        float gy1 = gy + (float)glyph.height;

        // Нормализуем UV (текстура R8, амплитуда 1.0)
        float tu0 = (float)u0 / (float)r->tex_width;
        float tv0 = (float)v0 / (float)r->tex_height;
        float tu1 = u1 / (float)r->tex_width;
        float tv1 = v1 / (float)r->tex_height;

        verts[vert_count + 0].u = tu0; verts[vert_count + 0].v = tv0;
        verts[vert_count + 0].x = gx;  verts[vert_count + 0].y = gy;
        verts[vert_count + 0].color = color;
        verts[vert_count + 1].u = tu1; verts[vert_count + 1].v = tv0;
        verts[vert_count + 1].x = gx1; verts[vert_count + 1].y = gy;
        verts[vert_count + 1].color = color;
        verts[vert_count + 2].u = tu0; verts[vert_count + 2].v = tv1;
        verts[vert_count + 2].x = gx;  verts[vert_count + 2].y = gy1;
        verts[vert_count + 2].color = color;
        verts[vert_count + 3].u = tu1; verts[vert_count + 3].v = tv0;
        verts[vert_count + 3].x = gx1; verts[vert_count + 3].y = gy;
        verts[vert_count + 3].color = color;
        verts[vert_count + 4].u = tu1; verts[vert_count + 4].v = tv1;
        verts[vert_count + 4].x = gx1; verts[vert_count + 4].y = gy1;
        verts[vert_count + 4].color = color;
        verts[vert_count + 5].u = tu0; verts[vert_count + 5].v = tv1;
        verts[vert_count + 5].x = gx;  verts[vert_count + 5].y = gy1;
        verts[vert_count + 5].color = color;

        vert_count += GLYPH_VERT_COUNT;

        // Если накопилось много - рисуем пачкой (в GL это один draw call)
        if (vert_count >= GLYPH_VERT_COUNT * 32) {
            gfx_draw_glyph_batch(r->gl_tex, verts, vert_count);
            vert_count = 0;
        }

        pen_x += (int)glyph.advance_x;
    }

    if (vert_count > 0) {
        gfx_draw_glyph_batch(r->gl_tex, verts, vert_count);
    }
}

int cbmf_gl_text_width(const char *text, int font_height) {
    if (!text) return 0;
    const CbmfFont *f = &s_fonts[height_to_idx(font_height)];
    if (!f->base) return 0;
    int32_t w = 0;
    if (cbmf_text_width_utf8(f, text, &w) != CBMF_OK) return 0;
    return (int)w;
}
