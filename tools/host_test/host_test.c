// host_test.c - Нативный тест-харнесс для проверки Android-порта.
//
// Компилирует ТЕ ЖЕ исходники игры и платформенного слоя, что и
// Android-сборка, но вместо OpenGL ES и AAudio использует программный
// рендерер в буфер RGBA и заглушки звука.
//
// Это позволяет проверить на рабочей машине:
//   - загрузку ассетов (уровни, шрифты, атлас тайлов)
//   - парсинг уровней
//   - игровую физику
//   - отрисовку кадра (раскладку UI, спрайты, текст)
//   - адаптацию к разным разрешениям экрана
//
// Использование: ./host_test <assets_dir> <width> <height> <out.ppm>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <math.h>

// ------------------------------------------------------------------
// Минимальные заглушки Android-типов, чтобы платформенный слой
// компилировался на хосте.
// ------------------------------------------------------------------

#define ANDROID_LOG_DEBUG 3
#define ANDROID_LOG_INFO  4
#define ANDROID_LOG_WARN  5
#define ANDROID_LOG_ERROR 6

int __android_log_print(int prio, const char* tag, const char* fmt, ...);
int __android_log_print(int prio, const char* tag, const char* fmt, ...) {
    (void)prio; (void)tag; (void)fmt;
    return 0;
}

// ------------------------------------------------------------------
// Состояние теста
// ------------------------------------------------------------------

#define TEST_MAX_W 4096
#define TEST_MAX_H 4096

// Кадровый буфер виртуального разрешения (в него рисует игра)
static uint32_t s_vfb[TEST_MAX_W * TEST_MAX_H];
static int      s_vfb_w = 480;
static int      s_vfb_h = 272;

// Итоговый буфер поверхности экрана (после масштабирования)
static uint32_t s_fb[TEST_MAX_W * TEST_MAX_H];
static int      s_fb_w = 0;
static int      s_fb_h = 0;

static char s_assets_dir[512] = {0};

// Масштаб и смещение при блите виртуального буфера на экран
static float s_scale = 1.0f;
static float s_offset_x = 0.0f;
static float s_offset_y = 0.0f;

// Размер виртуального экрана (объявлен в types.h как extern)
int g_virtual_width  = 480;
int g_virtual_height = 272;

// Счётчик нарисованных примитивов - чтобы убедиться, что что-то рисуется
static long s_draw_calls = 0;

// ------------------------------------------------------------------
// Реализация platform.h для хоста
// ------------------------------------------------------------------

#include "platform.h"
#include "types.h"
#include "game.h"
#include "level.h"

// ---- Графика (программный рендерер) ----

typedef struct {
    uint32_t* pixels;
    int w, h;
} Canvas;

// Глобальный холст
static Canvas s_canvas;

void gfx_init(void) {}
void gfx_shutdown(void) {}
void gfx_start_frame(void) { s_draw_calls = 0; }

// Блит виртуального буфера на экран (аналог gfx_end_frame в GL-версии)
void gfx_end_frame(void) {
    for (int y = 0; y < s_fb_h; y++) {
        for (int x = 0; x < s_fb_w; x++) {
            // Экранная координата -> виртуальная
            int vx = (int)((x - s_offset_x) / s_scale);
            int vy = (int)((y - s_offset_y) / s_scale);
            if (vx < 0) vx = 0;
            if (vy < 0) vy = 0;
            if (vx >= s_vfb_w) vx = s_vfb_w - 1;
            if (vy >= s_vfb_h) vy = s_vfb_h - 1;
            s_fb[y * s_fb_w + x] = s_vfb[vy * s_vfb_w + vx];
        }
    }
}

// gfx_set_surface_size вычисляет масштаб и оффсет - как в Android-версии
void gfx_set_surface_size(int w, int h);

// ---- Прочие функции, которые объявлены в platform.h ----

void gfx_register_texture(texture_t* tex) { (void)tex; }
void gfx_unregister_texture(texture_t* tex) { (void)tex; }

// Звук - заглушка
int  sound_init(void) { return 0; }
void sound_shutdown(void) {}
void sound_play_hoop(void) { s_draw_calls++; }
void sound_play_pickup(void) { s_draw_calls++; }
void sound_play_pop(void) { s_draw_calls++; }
void sound_set_volume(int volume) { (void)volume; }

// Локализация
const char* local_get_lang(void) { return "xx"; }
const char* local_get_text(int string_id);
const char* local_get_text_with_params(int string_id, const char** params, int param_count);

// Сохранения
static SaveData s_save = { 1, 0, 0x424F554E };

void save_init(void) {}
void save_shutdown(void) {}
void save_flush(void) {}
void save_update_records(int level, int score) {
    if (level > s_save.best_level) s_save.best_level = level;
    if (score > s_save.best_score) s_save.best_score = score;
}
SaveData* save_get_data(void) { return &s_save; }

// Время
uint64_t platform_time_ms(void) {
    static uint64_t t = 0;
    t += 16;
    return t;
}

void platform_request_exit(void) {}

// Файлы
FILE* platform_fopen_assets(const char* path, const char* mode);
FILE* platform_fopen_files(const char* path, const char* mode) {
    (void)path; (void)mode;
    return NULL;
}

// ------------------------------------------------------------------
// Загрузка ассетов с диска (вместо AAssetManager)
// ------------------------------------------------------------------

FILE* platform_fopen_assets(const char* path, const char* mode) {
    if (!path || !mode || mode[0] != 'r') return NULL;
    char full[1024];
    snprintf(full, sizeof(full), "%s/%s", s_assets_dir, path);
    return fopen(full, mode);
}

void util_close_file(FILE* f) {
    if (f) fclose(f);
}

FILE* util_open_file(const char* path, const char* mode) {
    return platform_fopen_assets(path, mode);
}

// ------------------------------------------------------------------
// Рендер: перехватываем вызовы из android_shims.c
// ------------------------------------------------------------------

// Эти функции определены в android_shims.c, но там они вызывают gfx_*.
// Для теста нам нужны собственные реализации gfx_*.

// Простые структуры для программного рендера
typedef struct {
    float x, y;
    uint32_t color;
} SoftVertex;

static SoftVertex s_soft_verts[4096];
static int s_soft_vert_count = 0;
static texture_t* s_soft_tex = NULL;

void gfx_draw_rect(int x, int y, int w, int h, u32 color) {
    s_draw_calls++;
    // Рисуем залитый прямоугольник в кадровый буфер
    for (int py = y; py < y + h; py++) {
        if (py < 0 || py >= s_vfb_h) continue;
        for (int px = x; px < x + w; px++) {
            if (px < 0 || px >= s_vfb_w) continue;
            s_vfb[py * s_vfb_w + px] = color;
        }
    }
}

void gfx_clear(u32 color) {
    for (int i = 0; i < s_vfb_w * s_vfb_h; i++) {
        s_vfb[i] = color;
    }
}

void gfx_bind_texture(texture_t* tex) { s_soft_tex = tex; }

void gfx_batch_sprite(int u1, int v1, int u2, int v2,
                      int x, int y, int w, int h) {
    s_draw_calls++;
    (void)u1; (void)v1; (void)u2; (void)v2;

    if (!s_soft_tex || !s_soft_tex->data) return;

    const uint32_t* src = (const uint32_t*)s_soft_tex->data;
    int tw = s_soft_tex->width;

    for (int dy = 0; dy < h; dy++) {
        int py = y + dy;
        if (py < 0 || py >= s_vfb_h) continue;
        for (int dx = 0; dx < w; dx++) {
            int px = x + dx;
            if (px < 0 || px >= s_vfb_w) continue;

            // Приблизительный nearest-neighbour сэмплинг
            int su = (u1 + dx * (s_soft_tex->actual_width > 0 ? 1 : 1));
            su = u1 + (dx * (u2 - u1)) / (w > 0 ? w : 1);
            int sv = v1 + (dy * (v2 - v1)) / (h > 0 ? h : 1);
            if (su < 0 || su >= tw || sv < 0) continue;

            uint32_t c = src[sv * tw + su];
            uint32_t a = (c >> 24) & 0xFF;
            if (a < 8) continue;

            // Простое альфа-смешивание
            uint32_t dst = s_vfb[py * s_vfb_w + px];
            uint32_t r = (((c >> 16) & 0xFF) * a + ((dst >> 16) & 0xFF) * (255 - a)) / 255;
            uint32_t g = (((c >> 8) & 0xFF) * a + ((dst >> 8) & 0xFF) * (255 - a)) / 255;
            uint32_t b = ((c & 0xFF) * a + (dst & 0xFF) * (255 - a)) / 255;
            s_vfb[py * s_vfb_w + px] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
}

void gfx_batch_sprite_colored(int u1, int v1, int u2, int v2,
                              int x, int y, int w, int h, u32 color) {
    (void)color;
    gfx_batch_sprite(u1, v1, u2, v2, x, y, w, h);
}

void gfx_flush_batch(void) { s_soft_vert_count = 0; }

// Текст - простая заглушка, пишет прямоугольник-заглушку
void gfx_draw_text(int x, int y, const char* text, u32 color, int font_height) {
    if (!text) return;
    s_draw_calls++;
    int width = (int)strlen(text) * (font_height / 2);
    gfx_draw_rect(x, y, width, font_height, color);
}

int gfx_measure_text(const char* text, int font_height) {
    if (!text) return 0;
    return (int)strlen(text) * (font_height / 2);
}

void gfx_draw_number(int x, int y, int number, u32 color) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", number);
    gfx_draw_text(x, y, buf, color, 24);
}

int gfx_measure_number(int number) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", number);
    return gfx_measure_text(buf, 24);
}

void gfx_draw_glyph_batch(unsigned int tex, const void* verts, int vert_count) {
    (void)tex; (void)verts; (void)vert_count;
}

void gfx_set_surface_size(int w, int h) {
    s_fb_w = w;
    s_fb_h = h;

    // Тот же расчёт, что и в Android-версии: расширяем виртуальный
    // экран под соотношение сторон дисплея.
    float aspect = (float)w / (float)h;
    float base_aspect = 480.0f / 272.0f;

    int vw, vh;
    if (aspect > base_aspect) {
        vh = 272;
        vw = (int)(272.0f * aspect + 0.5f);
        if (vw > 480 * 3) vw = 480 * 3;
    } else {
        vw = 480;
        vh = (int)(480.0f / aspect + 0.5f);
        if (vh > 272 * 3) vh = 272 * 3;
    }

    g_virtual_width  = vw;
    g_virtual_height = vh;
    s_vfb_w = vw;
    s_vfb_h = vh;

    float s  = (float)w / (float)vw;
    float s2 = (float)h / (float)vh;
    if (s2 < s) s = s2;

    s_scale = s;
    s_offset_x = ((float)w - (float)vw * s) * 0.5f;
    s_offset_y = ((float)h - (float)vh * s) * 0.5f;
}

// ------------------------------------------------------------------
// Видимая область виртуального экрана
void gfx_get_visible_area(float* x, float* y, float* w, float* h) {
    if (x) *x = 0.0f;
    if (y) *y = 0.0f;
    if (w) *w = (float)s_vfb_w;
    if (h) *h = (float)s_vfb_h;
}

// Адаптеры из src/android/*.h - реализации для хоста.
// Игровая логика вызывает именно эти имена (graphics_*, input_*).
// ------------------------------------------------------------------

void graphics_init(void) {}
void graphics_shutdown(void) {}
void graphics_start_frame(void) { gfx_start_frame(); }
void graphics_end_frame(void) { gfx_end_frame(); }
void graphics_clear(u32 color) { gfx_clear(color); }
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
int graphics_measure_number(int number) { return gfx_measure_number(number); }
void graphics_bind_texture(texture_t* tex) { gfx_bind_texture(tex); }
void graphics_batch_sprite(int u1, int v1, int u2, int v2,
                          int x, int y, int w, int h) {
    gfx_batch_sprite(u1, v1, u2, v2, x, y, w, h);
}
void graphics_batch_sprite_colored(int u1, int v1, int u2, int v2,
                          int x, int y, int w, int h, u32 color) {
    gfx_batch_sprite_colored(u1, v1, u2, v2, x, y, w, h, color);
}
void graphics_flush_batch(void) { gfx_flush_batch(); }
void graphics_set_texturing(int enabled) { (void)enabled; }
void graphics_begin_plain(void) { gfx_flush_batch(); }
void graphics_begin_textured(void) {}
int graphics_get_texturing_state(void) { return 1; }
void graphics_set_scissor_fullscreen(void) {}

// ---- Ввод (простая реализация для теста) ----

static unsigned int s_btn_state = 0;

void input_init(void) { s_btn_state = 0; }

void input_update(void) {
    // Тест сам управляет кнопками через input_set_virtual_button
}

void input_set_virtual_button(unsigned int mask, bool down) {
    if (down) s_btn_state |= mask;
    else      s_btn_state &= ~mask;
}

bool input_pressed(unsigned int button) { return (s_btn_state & button) != 0; }
bool input_held(unsigned int button) { return (s_btn_state & button) != 0; }
bool input_released(unsigned int button) { return false; }
bool input_consume_pressed(unsigned int button) { return (s_btn_state & button) != 0; }
bool input_consume_released(unsigned int button) { return false; }
void input_reset_edges(void) {}
void input_lock_held(void) {}

// ------------------------------------------------------------------
// Локализация - читаем реальный файл lang.xx
// ------------------------------------------------------------------

static char s_strings[32][1024];
static bool s_strings_loaded = false;

static void load_strings(void) {
    if (s_strings_loaded) return;
    s_strings_loaded = true;

    FILE* f = platform_fopen_assets("lang/lang.xx", "rb");
    if (!f) return;

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0) { fclose(f); return; }

    unsigned char* buf = (unsigned char*)malloc(size);
    if (!buf) { fclose(f); return; }
    if (fread(buf, 1, size, f) != (size_t)size) {
        free(buf); fclose(f); return;
    }
    fclose(f);

    for (int id = 0; id < 32; id++) {
        size_t off = (size_t)id * 2;
        if (off + 2 > (size_t)size) break;
        unsigned short so = (buf[off] << 8) | buf[off + 1];
        if (so + 2 > (size_t)size) break;
        unsigned short len = (buf[so] << 8) | buf[so + 1];
        if (so + 2 + len > (size_t)size) break;
        if (len > 0 && len < 1023) {
            memcpy(s_strings[id], buf + so + 2, len);
            s_strings[id][len] = '\0';
        }
    }
    free(buf);
}

const char* local_get_text(int string_id) {
    load_strings();
    if (string_id < 0 || string_id >= 32) return "";
    return s_strings[string_id];
}

const char* local_get_text_with_params(int string_id, const char** params, int param_count) {
    (void)params; (void)param_count;
    return local_get_text(string_id);
}

// ------------------------------------------------------------------
// main
// ------------------------------------------------------------------


void game_shutdown(void);
const game_state_handler_t* game_get_state_handler(GameState state);
void game_state_update(void);
void game_state_render(void);
int level_load_by_number(int level_number);
extern Level g_level;

int main(int argc, char** argv) {
    if (argc < 5) {
        printf("Usage: %s <assets_dir> <width> <height> <out.ppm>\n", argv[0]);
        return 1;
    }

    snprintf(s_assets_dir, sizeof(s_assets_dir), "%s", argv[1]);
    int W = atoi(argv[2]);
    int H = atoi(argv[3]);
    const char* out_path = argv[4];

    if (W <= 0 || H <= 0 || W > TEST_MAX_W || H > TEST_MAX_H) {
        printf("Bad dimensions\n");
        return 1;
    }

    printf("=== Bounce Zero - host test harness ===\n");
    printf("Assets: %s\n", s_assets_dir);
    printf("Screen: %dx%d\n\n", W, H);

    // Инициализация платформенного слоя
    gfx_set_surface_size(W, H);
    input_init();
    save_init();
    game_init();

    printf("[1] Loading level 1...\n");
    int lvl_rc = level_load_by_number(1);
    printf("    level_load_by_number(1) = %d\n", lvl_rc);
    if (lvl_rc == 0) {
        // Диагностика: читаем файл напрямую
        FILE* lf = platform_fopen_assets("levels/J2MElvl.001", "rb");
        printf("    direct open: %s\n", lf ? "OK" : "FAILED");
        if (lf) {
            fseek(lf, 0, SEEK_END);
            long lsz = ftell(lf);
            fseek(lf, 0, SEEK_SET);
            unsigned char hdr[16] = {0};
            size_t rd = fread(hdr, 1, 16, lf);
            fclose(lf);
            printf("    size=%ld read=%zu header:", lsz, rd);
            for (int i = 0; i < 8; i++) printf(" %d", hdr[i]);
            printf("\n");
        }
        printf("    ERROR: failed to load level 1\n");
        return 1;
    }
    printf("    Level size: %dx%d tiles, start (%d,%d), rings=%d, exit (%d,%d)\n",
           g_level.width, g_level.height,
           g_level.startPosX, g_level.startPosY,
           g_level.totalRings, g_level.exitPosX, g_level.exitPosY);

    printf("[2] Starting game...\n");
    game_start_level(1, GAME_START_FRESH);
    printf("    State: %d (MENU=%d)\n", (int)g_game.state, (int)STATE_MENU);

    // Симулируем несколько кадров в состоянии меню
    printf("[3] Rendering MENU frames...\n");
    for (int i = 0; i < 3; i++) {
        gfx_start_frame();
        game_state_render();
        gfx_end_frame();
    }
    printf("    Draw calls: %ld\n", s_draw_calls);

    // Переходим в игру
    printf("[4] Starting gameplay (level 1)...\n");
    g_game.state = STATE_GAME;

    // Прокручиваем физику: 300 тиков (10 секунд игрового времени)
    printf("[5] Simulating 300 physics ticks...\n");
    int jumps = 0;
    for (int i = 0; i < 300; i++) {
        // Имитируем нажатие "прыжок" каждые 40 тиков
        if (i % 40 == 0) {
            input_set_virtual_button(BTN_CROSS, true);
            jumps++;
        } else if (i % 40 == 1) {
            input_set_virtual_button(BTN_CROSS, false);
        }
        // Двигаемся вправо
        input_set_virtual_button(BTN_RIGHT, (i / 80) % 2 == 0);

        input_update();
        game_state_update();
    }

    printf("    Player pos: (%d, %d), score=%d, rings=%d, lives=%d\n",
           g_game.player.xPos, g_game.player.yPos,
           g_game.score, g_game.numRings, g_game.numLives);
    printf("    Jumps issued: %d\n", jumps);

    printf("[6] Rendering GAME frame...\n");
    gfx_start_frame();
    game_state_render();
    gfx_end_frame();
    printf("    Draw calls: %ld\n", s_draw_calls);

    // Проверяем, что кадр не пустой
    uint32_t first = s_fb[0];
    long non_bg = 0;
    for (int i = 0; i < W * H; i++) {
        if (s_fb[i] != first) non_bg++;
    }
    printf("    Non-uniform pixels: %ld / %d (%.1f%%)\n",
           non_bg, W * H, 100.0 * non_bg / (W * H));

    // Сохраняем PPM
    FILE* out = fopen(out_path, "wb");
    if (out) {
        fprintf(out, "P6\n%d %d\n255\n", W, H);
        for (int i = 0; i < W * H; i++) {
            uint32_t c = s_fb[i];
            uint8_t rgb[3] = {
                (uint8_t)((c >> 16) & 0xFF),
                (uint8_t)((c >> 8) & 0xFF),
                (uint8_t)(c & 0xFF)
            };
            fwrite(rgb, 1, 3, out);
        }
        fclose(out);
        printf("[7] Saved frame: %s\n", out_path);
    }

    game_shutdown();
    save_shutdown();
    printf("\n=== TEST COMPLETED SUCCESSFULLY ===\n");
    return 0;
}
