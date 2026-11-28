// main_android.c - Точка входа и игровой цикл на Android.
//
// Игровой цикл полностью повторяет PSP-версию (src/main.c):
//  - фиксированный тик физики 30 мс для игровых состояний
//  - переменный тик для меню (полная частота рендера)
//  - рендер каждый кадр.
//
// Отличия от PSP:
//  - нет PSP-колбэков (HOME), выход обрабатывается из Java
//  - время берётся из clock_gettime(CLOCK_MONOTONIC)
//  - цикл крутится в отдельном потоке, вызванном из Java

#include "platform.h"
#include "game.h"
#include "graphics.h"
#include "input.h"
#include "sound.h"
#include "types.h"

#include <android/log.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

// Фиксированный тик физики в миллисекундах (30 ms => ~33.33 Hz)
#define PHYSICS_DT_MS 30

// Игровые функции из портированных модулей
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
void gfx_set_surface_size(int w, int h);

void tex_load_all_assets(void);

// Состояние потока
static pthread_t  s_thread;
static volatile bool s_running = false;
static volatile bool s_paused = false;
static volatile bool s_exit_requested = false;
static volatile bool s_surface_ready = false;

static int s_pending_w = 0;
static int s_pending_h = 0;

static char s_files_dir[512] = {0};

// ------------------------------------------------------------------
// Время
// ------------------------------------------------------------------

uint64_t platform_time_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

// ------------------------------------------------------------------
// Файлы
// ------------------------------------------------------------------

void platform_set_files_dir(const char* path) {
    if (!path) return;
    snprintf(s_files_dir, sizeof(s_files_dir), "%s", path);
}

const char* platform_get_files_dir(void) {
    return s_files_dir[0] ? s_files_dir : NULL;
}

FILE* util_open_file(const char* path, const char* mode) {
    if (!path || !mode) return NULL;

    // Сначала пробуем assets (для read-only ресурсов)
    if (mode[0] == 'r') {
        extern FILE* platform_fopen_assets(const char* p, const char* m);
        FILE* f = platform_fopen_assets(path, mode);
        if (f) return f;
    }

    // Затем приватный каталог приложения
    extern FILE* platform_fopen_files(const char* p, const char* m);
    return platform_fopen_files(path, mode);
}

// Закрытие файла с освобождением внутреннего буфера (для assets).
void util_close_file(FILE* f) {
    if (!f) return;
    extern void platform_fclose(FILE* ff);
    platform_fclose(f);
}

// ------------------------------------------------------------------
// Выход
// ------------------------------------------------------------------

void platform_request_exit(void) {
    s_exit_requested = true;
}

// ------------------------------------------------------------------
// Игровой цикл
// ------------------------------------------------------------------

static void* game_thread(void* arg) {
    (void)arg;

    __android_log_print(ANDROID_LOG_INFO, "bounce", "Game thread started");

    // Ждём готовности GL-поверхности
    while (!s_surface_ready && s_running) {
        usleep(5000);
    }
    if (!s_running) return NULL;

    gfx_init();
    gfx_set_surface_size(s_pending_w, s_pending_h);

    input_init();

    if (sound_init() < 0) {
        __android_log_print(ANDROID_LOG_ERROR, "bounce",
                            "sound init failed, continuing without audio");
    }

    save_init();
    game_init();

    unsigned long long prev_time_ms = platform_time_ms();
    int physics_time_acc_ms = 0;
    GameState prev_state = g_game.state;

    while (s_running && !s_exit_requested && g_game.state != STATE_EXIT) {
        if (s_paused) {
            usleep(16000);
            prev_time_ms = platform_time_ms();
            physics_time_acc_ms = 0;
            continue;
        }

        input_update();

        const game_state_handler_t* handler = game_get_state_handler(g_game.state);
        if (!handler) break;

        if (g_game.state != prev_state) {
            const game_state_handler_t* prev_handler = game_get_state_handler(prev_state);
            const int was_fixed = (prev_handler && prev_handler->tick_mode == GAME_TICK_FIXED);
            const int is_fixed = (handler->tick_mode == GAME_TICK_FIXED);

            // Канонично как в Java TileCanvas: stop() сбрасывает состояние
            // таймера, start() запускает новый 30ms таймер.
            if (was_fixed && !is_fixed) {
                physics_time_acc_ms = 0;
            } else if (!was_fixed && is_fixed) {
                prev_time_ms = platform_time_ms();
                physics_time_acc_ms = PHYSICS_DT_MS;
            }

            if (g_game.state == STATE_MENU && prev_state != STATE_MENU) {
                save_flush();
            }
            input_reset_edges();
            prev_state = g_game.state;
        }

        // === Меню и интерфейс: каждый кадр ===
        if (handler->tick_mode == GAME_TICK_VARIABLE) {
            game_state_update();
        }
        // === Физика: фиксированный тик 30 мс ===
        else if (handler->tick_mode == GAME_TICK_FIXED) {
            if (input_pressed(BTN_START)) {
                g_game.saved_game_state = SAVED_GAME_IN_PROGRESS;
                g_game.state = STATE_MENU;
            }

            unsigned long long now_ms = platform_time_ms();
            int delta_ms = (int)(now_ms - prev_time_ms);
            prev_time_ms = now_ms;

            if (delta_ms > 200) delta_ms = 200;
            if (delta_ms < 0) delta_ms = 0;

            physics_time_acc_ms += delta_ms;

            while (physics_time_acc_ms >= PHYSICS_DT_MS) {
                game_state_update();
                physics_time_acc_ms -= PHYSICS_DT_MS;

                handler = game_get_state_handler(g_game.state);
                if (!handler || handler->tick_mode != GAME_TICK_FIXED) {
                    break;
                }
            }
        }

        // Рендеринг
        gfx_start_frame();
        game_state_render();
        gfx_end_frame();
    }

    game_shutdown();
    save_shutdown();
    sound_shutdown();
    gfx_shutdown();

    __android_log_print(ANDROID_LOG_INFO, "bounce", "Game thread finished");
    return NULL;
}

// ------------------------------------------------------------------
// API для JNI
// ------------------------------------------------------------------

int android_start_game(void) {
    if (s_running) return 0;

    s_running = true;
    s_exit_requested = false;
    s_paused = false;

    if (pthread_create(&s_thread, NULL, game_thread, NULL) != 0) {
        __android_log_print(ANDROID_LOG_ERROR, "bounce",
                            "Failed to create game thread");
        s_running = false;
        return -1;
    }
    return 0;
}

void android_stop_game(void) {
    if (!s_running) return;
    s_running = false;
    s_exit_requested = true;
    pthread_join(s_thread, NULL);
}

void android_pause_game(void) {
    s_paused = true;
}

void android_resume_game(void) {
    s_paused = false;
}

void android_surface_changed(int w, int h) {
    s_pending_w = w;
    s_pending_h = h;
    s_surface_ready = true;
    if (s_running) {
        gfx_set_surface_size(w, h);
    }
}

// Нажатие экранной кнопки
void android_set_button(unsigned int mask, int down) {
    input_set_virtual_button(mask, down ? true : false);
}

// Обработка аппаратной клавиатуры
// keycode - Android KeyEvent код
void android_handle_key(int keycode, int action) {
    unsigned int mask = 0;
    bool down = (action == 1); // ACTION_DOWN == 1

    switch (keycode) {
        case 19: mask = BTN_UP;      break;      // KEYCODE_DPAD_UP
        case 20: mask = BTN_DOWN;    break;      // KEYCODE_DPAD_DOWN
        case 21: mask = BTN_LEFT;    break;      // KEYCODE_DPAD_LEFT
        case 22: mask = BTN_RIGHT;   break;      // KEYCODE_DPAD_RIGHT
        case 23: mask = BTN_CROSS;   break;      // KEYCODE_DPAD_CENTER
        case 66: mask = BTN_CROSS;   break;      // KEYCODE_ENTER
        case 82: mask = BTN_CROSS;   break;      // KEYCODE_SPACE
        case 96: mask = BTN_START;   break;      // KEYCODE_BUTTON_START
        case 97: mask = BTN_SELECT;  break;      // KEYCODE_BUTTON_SELECT
        case 99: mask = BTN_LEFT;    break;      // KEYCODE_BUTTON_L1
        case 100: mask = BTN_RIGHT;  break;      // KEYCODE_BUTTON_R1
        case 104: mask = BTN_CIRCLE; break;      // KEYCODE_BUTTON_A
        case 105: mask = BTN_SQUARE; break;      // KEYCODE_BUTTON_B
        case 106: mask = BTN_TRIANGLE; break;   // KEYCODE_BUTTON_X
        case 107: mask = BTN_CIRCLE; break;      // KEYCODE_BUTTON_Y
        case 62:  mask = BTN_RTRIGGER; break;    // KEYCODE_SPACE (alt)
        default: return;
    }

    input_set_virtual_button(mask, down);
}

void android_set_files_dir(const char* path) {
    platform_set_files_dir(path);
}

void android_set_language(const char* lang) {
    extern void local_set_lang(const char* l);
    local_set_lang(lang);
}
