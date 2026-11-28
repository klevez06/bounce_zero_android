// png_android_api.h - Объявления функций загрузки/отрисовки текстур
// для Android-сборки.
//
// Имена полностью совпадают с PSP-версией (src/png.h), поэтому игровая
// логика не требует изменений. Реализация - в android_shims.c.

#ifndef PNG_ANDROID_API_H
#define PNG_ANDROID_API_H

#include "platform.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Загрузить PNG-файл как текстуру (в RAM, затем в GL при первом
 * использовании).
 */
texture_t* png_load_texture_vram(const char* path);

/**
 * Создать прямоугольник спрайта в координатах атласа.
 */
sprite_rect_t png_create_sprite_rect(texture_t* tex, int x, int y, int w, int h);

/**
 * Отрисовать спрайт из атласа текстуры.
 */
void png_draw_sprite(texture_t* tex, sprite_rect_t* sprite, int x, int y, int w, int h);

/**
 * Освободить текстуру.
 */
void png_free_texture(texture_t* tex);

/**
 * Отрисовать спрайт с четырьмя произвольными UV (для поворотов/зеркал).
 */
void png_draw_sprite_uv4(texture_t* tex,
                         int u_tl, int v_tl,
                         int u_tr, int v_tr,
                         int u_bl, int v_bl,
                         int u_br, int v_br,
                         int x, int y, int w, int h);

/**
 * Отрисовать спрайт с трансформацией (поворот/зеркало).
 */
void png_draw_sprite_transform(texture_t* tex, sprite_rect_t* sprite,
                               int x, int y, int w, int h,
                               png_transform_t transform);

#ifdef __cplusplus
}
#endif

#endif
