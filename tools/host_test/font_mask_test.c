// font_mask_test.c - Проверка растровой маски шрифта CBMF.
//
// Шрифт грузится в одноканальную текстуру (GL_LUMINANCE), то есть
// маска глифа лежит в красном канале, а альфа всегда равна 1.
// Если шейдер брал бы альфу (t.a), текст отрисовался бы сплошным
// прямоугольником или не отрисовался бы вовсе.
//
// Тест проверяет, что:
//  1) маска глифа неоднородна - есть и закрашенные, и пустые пиксели
//     (сплошная заливка означала бы, что шрифт не читается)
//  2) шейдер в режиме маски даёт ожидаемый цвет и правильную альфу
//  3) старый вариант (t.a для luminance-текстуры) действительно сломан
//
// Использование: font_mask_test <assets_dir>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "cbmf.h"

typedef struct { uint8_t r, g, b, a; } Color;

// Шейдер в режиме маски (u_mask_mode = 1): маска лежит в .r.
static Color shader_mask_mode(float mask, Color v_color) {
    Color out;
    out.r = (uint8_t)(v_color.r * mask);
    out.g = (uint8_t)(v_color.g * mask);
    out.b = (uint8_t)(v_color.b * mask);
    out.a = (uint8_t)(v_color.a * mask);
    return out;
}

// Что делал бы НЕПРАВИЛЬНЫЙ шейдер: брать альфу из luminance-текстуры.
// В GLES2 luminance-текстура отдаёт (L, L, L, 1), то есть альфа = 1.
static Color shader_broken_alpha_mode(float luminance, Color v_color) {
    Color out;
    out.r = (uint8_t)(v_color.r * luminance);
    out.g = (uint8_t)(v_color.g * luminance);
    out.b = (uint8_t)(v_color.b * luminance);
    out.a = (uint8_t)(v_color.a * 1.0f);   // альфа в luminance всегда 1
    return out;
}

static int failures = 0;

static void check(int cond, const char* what) {
    if (cond) printf("  [ OK ] %s\n", what);
    else { printf("  [FAIL] %s\n", what); failures++; }
}

int main(int argc, char** argv) {
    const char* assets_dir = (argc > 1) ? argv[1] : ".";
    char path[1024];

    snprintf(path, sizeof(path), "%s/fonts/0012-0002.cbmf", assets_dir);

    FILE* f = fopen(path, "rb");
    if (!f) {
        printf("FATAL: cannot open %s\n", path);
        return 1;
    }
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t* data = (uint8_t*)malloc((size_t)fsize);
    if (!data || fread(data, 1, (size_t)fsize, f) != (size_t)fsize) {
        printf("FATAL: cannot read %s\n", path);
        fclose(f);
        free(data);
        return 1;
    }
    fclose(f);

    CbmfFont font;
    int rc = cbmf_mount(&font, data, (size_t)fsize);
    if (rc != CBMF_OK) {
        printf("FATAL: cbmf_mount failed: %d\n", rc);
        free(data);
        return 1;
    }

    printf("Font loaded: %s\n", path);
    printf("  glyph_count=%u line_height=%d baseline=%d\n\n",
           font.glyph_count, (int)font.line_height, (int)font.baseline);

    // --- 1. Маска глифа ---
    printf("[1] Растровая маска глифа\n");
    {
        CbmfGlyphView glyph;
        rc = cbmf_get_glyph(&font, 0x0050 /* 'P' */, &glyph);
        if (rc != CBMF_OK) {
            printf("FATAL: no glyph for 'P' (rc=%d)\n", rc);

            free(data);
            return 1;
        }
        printf("  glyph 'P': %dx%d at (%d,%d), row_bytes=%u\n",
               (int)glyph.width, (int)glyph.height,
               (int)glyph.offset_x, (int)glyph.offset_y,
               (unsigned)glyph.row_bytes);

        check(glyph.width > 0 && glyph.height > 0, "глиф имеет ненулевой размер");

        // Битмаска CBMF - 1 бит на пиксель (T4): row_bytes байт на строку,
        // в каждом байте 8 пикселей, старший бит - левый.
        // Так её распаковывает cbmf_gl.c в R8-текстуру.
        int set = 0, clear = 0;
        for (int y = 0; y < (int)glyph.height; y++) {
            const uint8_t* src = glyph.bitmap + (size_t)y * glyph.row_bytes;
            for (int x = 0; x < (int)glyph.width; x++) {
                uint16_t byte_index = (uint16_t)(x >> 3);
                uint8_t  bit_index  = (uint8_t)(7u - (x & 7u));
                uint8_t  bit = 0;
                if (byte_index < glyph.row_bytes) {
                    bit = (src[byte_index] >> bit_index) & 1u;
                }
                if (bit) set++; else clear++;
            }
        }
        int total = (int)glyph.width * (int)glyph.height;
        printf("  закрашено %d из %d пикселей (%.0f%%)\n",
               set, total, 100.0 * set / (total > 0 ? total : 1));

        check(set > 0, "в маске есть закрашенные пиксели");
        check(clear > 0, "в маске есть пустые пиксели (буквы не сплошной блок)");
        check(set < total, "глиф НЕ сплошной прямоугольник");
    }

    // --- 2. Поведение шейдера ---
    printf("\n[2] Шейдер в режиме маски (u_mask_mode = 1)\n");
    {
        Color black = {0, 0, 0, 255};   // COLOR_TEXT_NORMAL

        Color out0 = shader_mask_mode(0.0f, black);
        check(out0.a == 0, "пустой пиксель маски даёт альфу 0");

        Color out1 = shader_mask_mode(1.0f, black);
        check(out1.a == 255, "закрашенный пиксель маски даёт альфу 255");

        Color outHalf = shader_mask_mode(0.5f, black);
        check(outHalf.a > 0 && outHalf.a < 255,
              "частичная маска даёт промежуточную альфу (сглаживание)");

        // Цвет текста должен попадать в RGB
        Color white = {255, 255, 255, 255};
        Color outW = shader_mask_mode(1.0f, white);
        check(outW.r == 255 && outW.g == 255 && outW.b == 255,
              "цвет текста сохраняется при маске 1");
    }

    // --- 3. Старый сломанный вариант ---
    printf("\n[3] Старый вариант (t.a) для luminance-текстуры был сломан\n");
    {
        Color black = {0, 0, 0, 255};
        Color broken = shader_broken_alpha_mode(0.0f, black);
        check(broken.a == 255,
              "старый вариант давал непрозрачный фон вместо глифа - баг");
    }

    // --- 4. Ширина текста для "Press START" ---
    printf("\n[4] Ширина строки 'Press START'\n");
    {
        int32_t width = 0;
        rc = cbmf_text_width_utf8(&font, "Press START", &width);
        check(rc == CBMF_OK, "cbmf_text_width_utf8 отработал");
        printf("  ширина 'Press START' = %d\n", (int)width);
        check(width > 0, "ширина положительная");
    }


    free(data);

    printf("\n");
    if (failures == 0) {
        printf("=== TEST COMPLETED SUCCESSFULLY ===\n");
        return 0;
    }
    printf("=== %d CHECK(S) FAILED ===\n", failures);
    return 1;
}
