// graphics.h - Android-адаптер интерфейса графики.
//
// Этот заголовок подменяет PSP-версию src/graphics.h при сборке
// Android-порта. Игровая логика обращается к тем же именам функций,
// поэтому её не нужно менять.
//
// Определяется при сборке с -DBOUNCE_ANDROID=1 (см. CMakeLists.txt).

#ifndef GRAPHICS_ANDROID_H
#define GRAPHICS_ANDROID_H

#include "platform.h"

#ifdef __cplusplus
extern "C" {
#endif

// Игровое разрешение. На Android вся игра рендерится в offscreen-буфер
// этого размера, а затем масштабируется на экран телефона.
// Это гарантирует, что физика и UI не ломаются на любых разрешениях.
#define SCREEN_WIDTH  480
#define SCREEN_HEIGHT 272

// --- Инициализация / жизненный цикл ---
void graphics_init(void);
void graphics_shutdown(void);
void graphics_start_frame(void);
void graphics_end_frame(void);

// --- Очистка и примитивы ---
void graphics_clear(u32 color);
void graphics_draw_rect(int x, int y, int w, int h, u32 color);

// --- Текст ---
void graphics_draw_text(int x, int y, const char* text, u32 color, int font_height);
int  graphics_measure_text(const char* text, int font_height);
void graphics_draw_number(int x, int y, int number, u32 color);
int  graphics_measure_number(int number);

// --- Батчинг спрайтов ---
void graphics_bind_texture(texture_t* tex);
void graphics_batch_sprite(int u1, int v1, int u2, int v2,
                          int x, int y, int w, int h);
void graphics_batch_sprite_colored(int u1, int v1, int u2, int v2,
                          int x, int y, int w, int h, u32 color);
void graphics_flush_batch(void);

// --- Режим текстурирования (в GL всегда включено через шейдер) ---
void graphics_set_texturing(int enabled);
void graphics_begin_plain(void);
void graphics_begin_textured(void);
int  graphics_get_texturing_state(void);

void graphics_set_scissor_fullscreen(void);

// --- Адаптация к разрешению экрана ---
//
// Виртуальный экран расширяется под соотношение сторон дисплея,
// чтобы игра занимала весь экран без чёрных полос и без обрезки.
// Видимая область - весь виртуальный экран.
void gfx_get_visible_area(float* x, float* y, float* w, float* h);

#ifdef __cplusplus
}
#endif

#endif
