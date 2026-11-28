// platform.h - Абстракция платформы для Android-порта Bounce Zero.
//
// Здесь определены типы и функции, которые заменяют PSP SDK.
// Игровая логика (game.c, physics.c, level.c, menu.c) не знает,
// что работает на Android - она использует только этот слой.

#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

// android/log.h есть только в Android-сборке. Для хост-тестхарнесса
// используется локальная заглушка (см. tools/host_test/).
#ifndef HOST_TEST
#include <android/log.h>
#include <GLES2/gl2.h>
#else
// Хост-тестхарнесс не имеет GL-контекста, но типы GL нужны для
// совместимости структур (texture_t и т.п.).
typedef unsigned int GLuint;
#endif

#ifdef __cplusplus
extern "C" {
#endif

// ------------------------------------------------------------------
// Типы
// ------------------------------------------------------------------

// 32-битный цвет в формате 0xAABBGGRR (как ABGR8888).
// Это тот же формат, что и на PSP (GU_PSM_8888), поэтому палитра
// из level.h переносится без изменений.
typedef uint32_t u32;

// ------------------------------------------------------------------
// Графика (реализация: graphics_android.c)
// ------------------------------------------------------------------

void gfx_init(void);
void gfx_shutdown(void);
void gfx_start_frame(void);
void gfx_end_frame(void);
void gfx_clear(u32 color);
void gfx_draw_rect(int x, int y, int w, int h, u32 color);
void gfx_draw_text(int x, int y, const char* text, u32 color, int font_height);
int  gfx_measure_text(const char* text, int font_height);
void gfx_draw_number(int x, int y, int number, u32 color);
int  gfx_measure_number(int number);

// Размер поверхности в пикселях (устанавливается при создании GL контекста)
int  gfx_surface_width(void);
int  gfx_surface_height(void);

// Множитель масштаба от игрового разрешения 480x272 к поверхности.
float gfx_scale(void);

typedef struct texture_t_s {
    void*  data;          // RGBA8888 пиксели
    int    width;         // полная ширина текстуры (в пикселях)
    int    height;        // полная высота текстуры
    int    actual_width;  // реальная ширина изображения
    int    actual_height; // реальная высота изображения
    int    format;        // формат (для совместимости, всегда RGBA8888)
    int    is_vram;       // 0 - текстура в RAM
    GLuint gl_tex;        // GL texture id
} texture_t;

typedef struct {
    int x, y; // левый верхний угол в пикселях атласа
    int w, h; // размер в пикселях атласа
} sprite_rect_t;

// ------------------------------------------------------------------
// Батчинг (реализация: graphics_android.c)
// ------------------------------------------------------------------

// Привязать текстуру к текущему батчу спрайтов
void gfx_bind_texture(texture_t* tex);
void gfx_batch_sprite(int u1, int v1, int u2, int v2, int x, int y, int w, int h);
void gfx_batch_sprite_colored(int u1, int v1, int u2, int v2,
                              int x, int y, int w, int h, u32 color);
void gfx_flush_batch(void);

// Рисует пачку глифов одной R8-текстурой (используется рендерером шрифтов)
void gfx_draw_glyph_batch(unsigned int tex, const void* verts, int vert_count);

// Установить размер поверхности (вызывается из Java)
void gfx_set_surface_size(int w, int h);

// Видимая область виртуального экрана (в координатах виртуального экрана).
// Используется камерой для центрирования игрока.
void gfx_get_visible_area(float* x, float* y, float* w, float* h);

// ------------------------------------------------------------------
// Текстуры (реализация: png_android.c)
// ------------------------------------------------------------------

// Регистрация текстур для корректного освобождения
void gfx_register_texture(texture_t* tex);
void gfx_unregister_texture(texture_t* tex);

texture_t* tex_load(const char* path);
void tex_free(texture_t* tex);
sprite_rect_t tex_create_sprite_rect(texture_t* tex, int x, int y, int w, int h);
void tex_draw_sprite(texture_t* tex, sprite_rect_t* sprite, int x, int y, int w, int h);

// Трансформации (как в PSP-версии)
typedef enum {
    PNG_TRANSFORM_IDENTITY = 0,
    PNG_TRANSFORM_ROT_90,
    PNG_TRANSFORM_ROT_180,
    PNG_TRANSFORM_ROT_270,
    PNG_TRANSFORM_FLIP_X,
    PNG_TRANSFORM_FLIP_Y,
    PNG_TRANSFORM_ROT_270_FLIP_X,
    PNG_TRANSFORM_ROT_270_FLIP_Y,
    PNG_TRANSFORM_ROT_270_FLIP_XY
} png_transform_t;

void tex_draw_sprite_uv4(texture_t* tex,
                         int u_tl, int v_tl,
                         int u_tr, int v_tr,
                         int u_bl, int v_bl,
                         int u_br, int v_br,
                         int x, int y, int w, int h);

void tex_draw_sprite_transform(texture_t* tex, sprite_rect_t* sprite,
                               int x, int y, int w, int h,
                               png_transform_t transform);

// ------------------------------------------------------------------
// Ввод (реализация: input_android.c)
// ------------------------------------------------------------------

// Маски виртуальных кнопок - полностью совместимы с PSP_CTRL_*,
// чтобы игровая логика не менялась.
#define BTN_SELECT   0x0001
#define BTN_START    0x0002
#define BTN_UP       0x0010
#define BTN_DOWN     0x0020
#define BTN_LEFT     0x0040
#define BTN_RIGHT    0x0080
#define BTN_CIRCLE   0x0100
#define BTN_CROSS    0x0200
#define BTN_SQUARE   0x0400
#define BTN_TRIANGLE 0x0800
#define BTN_LTRIGGER 0x1000
#define BTN_RTRIGGER 0x2000

void input_init(void);
void input_update(void);
bool input_pressed(unsigned int button);
bool input_held(unsigned int button);
bool input_released(unsigned int button);
bool input_consume_pressed(unsigned int button);
bool input_consume_released(unsigned int button);
void input_reset_edges(void);
void input_lock_held(void);

// Вызывается из Java при нажатии экранной кнопки
void input_set_virtual_button(unsigned int mask, bool down);

// ------------------------------------------------------------------
// Звук (реализация: sound_android.c)
// ------------------------------------------------------------------

int  sound_init(void);
void sound_shutdown(void);
void sound_play_hoop(void);
void sound_play_pickup(void);
void sound_play_pop(void);
void sound_set_volume(int volume);

// ------------------------------------------------------------------
// Сохранения (реализация: save_android.c)
// ------------------------------------------------------------------

void save_init(void);
void save_shutdown(void);
void save_flush(void);
void save_update_records(int level, int score);

// ------------------------------------------------------------------
// Локализация (реализация: local_android.c)
// ------------------------------------------------------------------

const char* local_get_lang(void);
const char* local_get_text(int string_id);
const char* local_get_text_with_params(int string_id, const char** params, int param_count);

// ------------------------------------------------------------------
// Прочее
// ------------------------------------------------------------------

// Открывает файл из assets/ или из filesDir
FILE* util_open_file(const char* path, const char* mode);

// Закрывает файл, открытый через util_open_file / platform_fopen_assets.
// Для потоков из assets освобождает также внутренний буфер.
void util_close_file(FILE* f);

// Монotonic time в миллисекундах
uint64_t platform_time_ms(void);

// Запрос выхода из игры (из Java: onBackPressed / onPause)
void platform_request_exit(void);

// Установить/получить путь к приватному каталогу приложения
void platform_set_files_dir(const char* path);
const char* platform_get_files_dir(void);

#ifdef __cplusplus
}
#endif

#endif // PLATFORM_H
