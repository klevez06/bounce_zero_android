// android_shims.c - Реализация функций из адаптеров заголовков.
//
// Адаптеры в src/android/*.h объявляют функции с PSP-именами
// (graphics_*, png_*), чтобы игровая логика не требовала изменений.
// Здесь эти функции перенаправляются в платформенный слой Android.

#include "graphics.h"
#include "png.h"
#include "input.h"
#include "sound.h"

#include <GLES2/gl2.h>

// ------------------------------------------------------------------
// Графика
// ------------------------------------------------------------------

void graphics_init(void) {
    gfx_init();
}

void graphics_shutdown(void) {
    gfx_shutdown();
}

void graphics_start_frame(void) {
    gfx_start_frame();
}

void graphics_end_frame(void) {
    gfx_end_frame();
}

void graphics_clear(u32 color) {
    gfx_clear(color);
}

void graphics_draw_rect(int x, int y, int w, int h, u32 color) {
    gfx_draw_rect(x, y, w, h, color);
}

void graphics_draw_text(int x, int y, const char* text, u32 color, int font_height) {
    gfx_draw_text(x, y, text, color, font_height);
}

int graphics_measure_text(const char* text, int font_height) {
    return gfx_measure_text(text, font_height);
}

void graphics_draw_number(int x, int y, int number, u32 color) {
    gfx_draw_number(x, y, number, color);
}

int graphics_measure_number(int number) {
    return gfx_measure_number(number);
}

void graphics_bind_texture(texture_t* tex) {
    gfx_bind_texture(tex);
}

void graphics_batch_sprite(int u1, int v1, int u2, int v2,
                          int x, int y, int w, int h) {
    gfx_batch_sprite(u1, v1, u2, v2, x, y, w, h);
}

void graphics_batch_sprite_colored(int u1, int v1, int u2, int v2,
                          int x, int y, int w, int h, u32 color) {
    gfx_batch_sprite_colored(u1, v1, u2, v2, x, y, w, h, color);
}

void graphics_flush_batch(void) {
    gfx_flush_batch();
}

// В GL текстурирование всегда включено в шейдере - состояние не нужно.
void graphics_set_texturing(int enabled) {
    (void)enabled;
}

void graphics_begin_plain(void) {
    // Перед примитивами сбрасываем накопленный батч спрайтов,
    // чтобы порядок отрисовки сохранился.
    gfx_flush_batch();
}

void graphics_begin_textured(void) {
    // Ничего не делаем: шейдер сам выбирает текстуру/примитив.
}

int graphics_get_texturing_state(void) {
    return 1;
}

void graphics_set_scissor_fullscreen(void) {
    // Scissor в GL не используется - всё рисуется в offscreen FBO
    // виртуального разрешения.
}

// ------------------------------------------------------------------
// Текстуры
// ------------------------------------------------------------------

texture_t* png_load_texture_vram(const char* path) {
    return tex_load(path);
}

void png_free_texture(texture_t* tex) {
    tex_free(tex);
}

sprite_rect_t png_create_sprite_rect(texture_t* tex, int x, int y, int w, int h) {
    (void)tex;
    sprite_rect_t r;
    r.x = x;
    r.y = y;
    r.w = w;
    r.h = h;
    return r;
}

void png_draw_sprite(texture_t* tex, sprite_rect_t* sprite, int x, int y, int w, int h) {
    tex_draw_sprite(tex, sprite, x, y, w, h);
}

void png_draw_sprite_uv4(texture_t* tex,
                         int u_tl, int v_tl,
                         int u_tr, int v_tr,
                         int u_bl, int v_bl,
                         int u_br, int v_br,
                         int x, int y, int w, int h) {
    tex_draw_sprite_uv4(tex, u_tl, v_tl, u_tr, v_tr, u_bl, v_bl, u_br, v_br,
                       x, y, w, h);
}

void png_draw_sprite_transform(texture_t* tex, sprite_rect_t* sprite,
                           int x, int y, int w, int h,
                           png_transform_t transform) {
    tex_draw_sprite_transform(tex, sprite, x, y, w, h, transform);
}
