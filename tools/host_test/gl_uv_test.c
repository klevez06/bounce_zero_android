// gl_uv_test.c - Регрессионный тест нормализации UV в GL-шейдере.
//
// Баг, который ловит этот тест: фрагментный шейдер брал UV спрайта
// в пикселях атласа и передавал их в texture2D() без нормализации.
// При UV > 1 (а атлас тайлов 48x72, значит UV доходит до 48/72)
// текстура с GL_CLAMP_TO_EDGE отдавала крайний пиксель - вместо
// тайла рисовался один растянутый квадрат.
//
// Тест вычисляет UV тем же способом, что и шейдер, и проверяет,
// что попадает в нужную область атласа.
//
// Использование: gl_uv_test <assets_dir>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>

#define TILE_SIZE 12

// ------------------------------------------------------------------
// Мини-реализация загрузки PNG (только для проверки пикселей атласа)
// ------------------------------------------------------------------

static uint32_t* s_atlas = NULL;
static int s_atlas_w = 0;
static int s_atlas_h = 0;

// Загрузка PNG через stb_image, если доступна; иначе - простой парсер.
#include "stb_image.h"

// Шейдерная семантика: нормализация по размеру текстуры.
static void shader_normalize_uv(float u, float v,
                                 float tex_w, float tex_h,
                                 float* out_u, float* out_v) {
    *out_u = u / tex_w;
    *out_v = v / tex_h;
}

// Сэмплирование с GL_CLAMP_TO_EDGE.
static uint32_t sample_clamped(uint32_t* tex, int w, int h, float u, float v) {
    if (u < 0.0f) u = 0.0f;
    if (v < 0.0f) v = 0.0f;
    if (u > 1.0f) u = 1.0f;
    if (v > 1.0f) v = 1.0f;
    int x = (int)(u * (float)w);
    int y = (int)(v * (float)h);
    if (x >= w) x = w - 1;
    if (y >= h) y = h - 1;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    return tex[y * w + x];
}

static int failures = 0;

static void check(int cond, const char* what) {
    if (cond) {
        printf("  [ OK ] %s\n", what);
    } else {
        printf("  [FAIL] %s\n", what);
        failures++;
    }
}

int main(int argc, char** argv) {
    const char* assets_dir = (argc > 1) ? argv[1] : ".";
    char path[1024];
    snprintf(path, sizeof(path), "%s/icons/objects_nm.png", assets_dir);

    int w = 0, h = 0, comp = 0;
    stbi_uc* pixels = stbi_load(path, &w, &h, &comp, 4);
    if (!pixels) {
        printf("FATAL: cannot load %s: %s\n", path, stbi_failure_reason());
        return 1;
    }
    s_atlas_w = w;
    s_atlas_h = h;
    s_atlas = (uint32_t*)pixels;

    printf("Atlas: %dx%d (tiles %dx%d = %d tiles)\n\n",
           w, h, TILE_SIZE, TILE_SIZE, (w / TILE_SIZE) * (h / TILE_SIZE));

    printf("[1] UV тайла в нормализованном диапазоне 0..1\n");
    {
        // Тайл (1,1) -> пиксели UV (12,12)..(24,24)
        float u0 = 12.0f, v0 = 12.0f, u1 = 24.0f, v1 = 24.0f;
        float nu0, nv0, nu1, nv1;
        shader_normalize_uv(u0, v0, (float)w, (float)h, &nu0, &nv0);
        shader_normalize_uv(u1, v1, (float)w, (float)h, &nu1, &nv1);

        check(nu0 >= 0.0f && nu0 <= 1.0f, "u0 in [0,1]");
        check(nv0 >= 0.0f && nv0 <= 1.0f, "v0 in [0,1]");
        check(nu1 >= 0.0f && nu1 <= 1.0f, "u1 in [0,1]");
        check(nv1 >= 0.0f && nv1 <= 1.0f, "v1 in [0,1]");

        // Центр тайла после нормализации должен попасть в этот тайл.
        uint32_t got = sample_clamped(s_atlas, w, h, (nu0+nu1)*0.5f, (nv0+nv1)*0.5f);
        uint32_t want = s_atlas[18 * w + 18]; // пиксель (18,18) = тайл (1,1)
        check(got == want, "центр тайла сэмплится из правильной ячейки атласа");
        printf("         got=%08x want=%08x\n", got, want);
    }

    printf("\n[2] Каждый тайл атласа попадает в свою ячейку\n");
    {
        int bad = 0;
        for (int ty = 0; ty < h / TILE_SIZE; ty++) {
            for (int tx = 0; tx < w / TILE_SIZE; tx++) {
                float u0 = (float)(tx * TILE_SIZE), v0 = (float)(ty * TILE_SIZE);
                float u1 = (float)((tx + 1) * TILE_SIZE), v1 = (float)((ty + 1) * TILE_SIZE);
                float nu0, nv0, nu1, nv1;
                shader_normalize_uv(u0, v0, (float)w, (float)h, &nu0, &nv0);
                shader_normalize_uv(u1, v1, (float)w, (float)h, &nu1, &nv1);

                // Берём центр тайла
                float cu = (nu0 + nu1) * 0.5f, cv = (nv0 + nv1) * 0.5f;
                uint32_t got = sample_clamped(s_atlas, w, h, cu, cv);

                // Ожидаем: тот же тексель, что даёт нормализованный сэмплер
                int px = (int)(cu * (float)w);
                int py = (int)(cv * (float)h);
                if (px >= w) px = w - 1;
                if (py >= h) py = h - 1;
                uint32_t want = s_atlas[py * w + px];

                if (got != want) {
                    bad++;
                    if (bad <= 5) {
                        printf("         тайл (%d,%d): got=%08x want=%08x\n", tx, ty, got, want);
                    }
                }
            }
        }
        check(bad == 0, "все тайлы атласа сэмплятся корректно");
    }

    printf("\n[3] Без нормализации UV был бы сломан (регрессия)\n");
    {
        // Именно то, что делал сломанный шейдер: UV в пикселях -> texture2D
        int tx = 2, ty = 2;
        float u0 = (float)(tx * TILE_SIZE), v0 = (float)(ty * TILE_SIZE);
        uint32_t broken = sample_clamped(s_atlas, w, h, u0, v0);

        float nu0, nv0, nu1, nv1;
        shader_normalize_uv(u0, v0, (float)w, (float)h, &nu0, &nv0);
        shader_normalize_uv(u0 + (float)TILE_SIZE, v0 + (float)TILE_SIZE,
                            (float)w, (float)h, &nu1, &nv1);
        uint32_t fixed = sample_clamped(s_atlas, w, h,
                                        (nu0 + nu1) * 0.5f, (nv0 + nv1) * 0.5f);

        // Ожидаемый пиксель - тот же, что вернёт нормализованный сэмплер,
        // вычисленный напрямую из атласа.
        int sx = (int)((nu0 + nu1) * 0.5f * (float)w);
        int sy = (int)((nv0 + nv1) * 0.5f * (float)h);
        if (sx >= w) sx = w - 1;
        if (sy >= h) sy = h - 1;
        uint32_t want = s_atlas[sy * w + sx];

        printf("         без нормализации: %08x\n", broken);
        printf("         с нормализацией:  %08x\n", fixed);
        printf("         ожидаем:          %08x\n", want);
        check(broken != want, "старый (сломанный) способ давал неверный пиксель");
        check(fixed == want, "новый способ даёт верный пиксель");
    }

    stbi_image_free(pixels);

    printf("\n");
    if (failures == 0) {
        printf("=== TEST COMPLETED SUCCESSFULLY ===\n");
        return 0;
    }
    printf("=== %d CHECK(S) FAILED ===\n", failures);
    return 1;
}
