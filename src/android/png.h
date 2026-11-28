// png.h - Android-адаптер загрузки текстур.
//
// Подменяет PSP-версию src/png.h. Структуры texture_t и sprite_rect_t
// определены в platform.h.

#ifndef PNG_ANDROID_H
#define PNG_ANDROID_H

#include "platform.h"

#ifdef __cplusplus
extern "C" {
#endif

texture_t* png_load_texture_vram(const char* path);
void png_free_texture(texture_t* tex);

sprite_rect_t png_create_sprite_rect(texture_t* tex, int x, int y, int w, int h);

void png_draw_sprite(texture_t* tex, sprite_rect_t* sprite, int x, int y, int w, int h);

void png_draw_sprite_uv4(texture_t* tex,
                         int u_tl, int v_tl,
                         int u_tr, int v_tr,
                         int u_bl, int v_bl,
                         int u_br, int v_br,
                         int x, int y, int w, int h);

void png_draw_sprite_transform(texture_t* tex, sprite_rect_t* sprite,
                           int x, int y, int w, int h,
                           png_transform_t transform);

#ifdef __cplusplus
}
#endif

#endif
