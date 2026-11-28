// cbmf_gl.h - GL-бэкенд для шрифтов CBMF (порт cbmf_psp.c на OpenGL ES 2.0)
#ifndef CBMF_GL_H
#define CBMF_GL_H

#include <stdbool.h>
#include <stdint.h>
#include "cbmf.h"

#ifdef __cplusplus
extern "C" {
#endif

int  cbmf_gl_init(void);
void cbmf_gl_shutdown(void);

// Рисует UTF-8 строку в виртуальных координатах (480x272)
void cbmf_gl_draw_utf8(int x, int y, const char* text, uint32_t color, int font_height);

// Ширина строки в пикселях виртуального экрана
int cbmf_gl_text_width(const char* text, int font_height);

#ifdef __cplusplus
}
#endif

#endif
