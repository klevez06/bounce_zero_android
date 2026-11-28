// graphics_android.c - Рендерер Bounce Zero на OpenGL ES 2.0.
//
// Заменяет PSP-подсистему (sceGu*). Основные отличия от PSP-версии:
//  - Фреймбуфер не в VRAM, а в FBO (цветной буфер RGBA8888).
//  - Ширина экрана произвольная (адаптация под разрешение телефона).
//  - Текстуры в RAM, загружаются в GL по требованию.
//
// Ключевая идея адаптации: игровая логика работает в фиксированном
// разрешении 480x272 (виртуальный экран), а рендерер масштабирует
// всё в поверхность телефона (letterbox + aspect-preserving scale).
// Это гарантирует, что UI и физика не ломаются ни на каком экране.

#include "platform.h"
#include "game.h"
#include "cbmf_gl.h"

#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

// ------------------------------------------------------------------
// Константы
// ------------------------------------------------------------------

#define VIRTUAL_W 480
#define VIRTUAL_H 272

// Максимум спрайтов в одной пачке (как в PSP-версии)
#define MAX_SPRITES_PER_BATCH 256

// ------------------------------------------------------------------
// Состояние
// ------------------------------------------------------------------

static int   s_surface_w = 0;
static int   s_surface_h = 0;
static float s_scale = 1.0f;
static float s_offset_x = 0.0f;
static float s_offset_y = 0.0f;

// Видимая область виртуального экрана (в координатах 480x272).
// Используется камерой: чтобы не показывать "обрезанные" края уровня.
static float s_visible_x = 0.0f;
static float s_visible_y = 0.0f;
static float s_visible_w = (float)VIRTUAL_W;
static float s_visible_h = (float)VIRTUAL_H;

// Размер виртуального экрана, используемый игровой логикой.
// Объявлен в types.h как g_virtual_width / g_virtual_height.
int g_virtual_width  = VIRTUAL_W;
int g_virtual_height = VIRTUAL_H;

// Текущий размер виртуального экрана (может отличаться от базовых
// 480x272 - зависит от соотношения сторон дисплея).
static int s_virtual_w = VIRTUAL_W;
static int s_virtual_h = VIRTUAL_H;

// Шейдерная программа
static GLuint s_program = 0;
static GLuint s_vbo = 0;
static GLint  s_attr_pos = -1;
static GLint  s_attr_uv = -1;
static GLint  s_attr_color = -1;
static GLint  s_uniform_mvp = -1;
static GLint  s_uniform_tex = -1;
static GLint  s_uniform_use_tex = -1;
static GLint  s_uniform_texture_size = -1;

// FBO для offscreen рендера в виртуальном разрешении
static GLuint s_fbo = 0;
static GLuint s_fbo_tex = 0;
static GLuint s_fbo_depth = 0;

// GL-локация униформамы "uv уже нормализованы" (1 - да, 0 - нет).
static GLint   s_uniform_uv_normalized = -1;
// GL-локация униформы "текстура - маска" (1 - одноканальная маска шрифта).
static GLint   s_uniform_mask_mode = -1;

// Текущая привязанная текстура (для батчинга)
static GLuint s_bound_tex = 0;
// Размер привязанной текстуры в пикселях. Нужен, чтобы нормализовать
// UV: игровой код задаёт UV в пикселях атласа, а GL ожидает 0..1.
static float  s_bound_tex_w = 1.0f;
static float  s_bound_tex_h = 1.0f;

// Батч спрайтов.
// Каждый спрайт раскладывается в 2 треугольника = 6 вершин.
typedef struct {
    float    u, v;
    u32      color;
    float    x, y;
} BatchVertex;

#define VERTICES_PER_SPRITE 6

static BatchVertex s_batch[MAX_SPRITES_PER_BATCH * VERTICES_PER_SPRITE];
static int         s_batch_count = 0;

// Сбрасывает привязанную текстуру и её размер (для нормализации UV).
static void reset_bound_texture(void) {
    s_bound_tex = 0;
    s_bound_tex_w = 1.0f;
    s_bound_tex_h = 1.0f;
}

// Текстуры, загруженные через tex_load (кэш GL-объектов)
#define MAX_CACHED_TEXTURES 64
static texture_t* s_tex_cache[MAX_CACHED_TEXTURES];
static int        s_tex_cache_count = 0;

// ------------------------------------------------------------------
// Шейдеры
// ------------------------------------------------------------------

static const char* VERTEX_SHADER =
    "attribute vec2 a_pos;\n"
    "attribute vec2 a_uv;\n"
    "attribute vec4 a_color;\n"
    "uniform mat4 u_mvp;\n"
    "varying vec2 v_uv;\n"
    "varying vec4 v_color;\n"
    "void main() {\n"
    "    gl_Position = u_mvp * vec4(a_pos, 0.0, 1.0);\n"
    "    v_uv = a_uv;\n"
    "    v_color = a_color;\n"
    "}\n";

static const char* FRAGMENT_SHADER =
    "#ifdef GL_ES\n"
    "precision mediump float;\n"
    "#endif\n"
    "varying vec2 v_uv;\n"
    "varying vec4 v_color;\n"
    "uniform sampler2D u_tex;\n"
    "uniform int u_use_tex;\n"
    "uniform vec2 u_texture_size;\n"
    "uniform int u_uv_normalized;\n"
    "uniform int u_mask_mode;\n"
    "void main() {\n"
    "    if (u_use_tex == 1) {\n"
    "        // UV приходят в пикселях атласа, а texture2D ждёт 0..1.\n"
    "        // Для спрайтов нормализуем по размеру привязанной текстуры;\n"
    "        // для блита FBO UV уже в 0..1 (u_uv_normalized = 1).\n"
    "        vec2 uv = v_uv;\n"
    "        if (u_uv_normalized == 0) uv = v_uv / u_texture_size;\n"
    "        vec4 t = texture2D(u_tex, uv);\n"
    "        if (u_mask_mode == 1) {\n"
    "            // Шрифт CBMF: текстура одноканальная (GL_LUMINANCE),\n"
    "            // маска глифа лежит в красном канале, а альфа всегда 1.\n"
    "            // Поэтому берём маску из .r и красим ею цвет текста.\n"
    "            float mask = t.r;\n"
    "            if (mask < 0.004) discard;\n"
    "            gl_FragColor = vec4(v_color.rgb * mask, v_color.a * mask);\n"
    "        } else {\n"
    "            // Обычная RGBA-текстура спрайта.\n"
    "            // Отсечение полностью прозрачных пикселей (аналог GU_ALPHA_TEST)\n"
    "            if (t.a < 0.004) discard;\n"
    "            gl_FragColor = t * v_color;\n"
    "        }\n"
    "    } else {\n"
    "        gl_FragColor = v_color;\n"
    "    }\n"
    "}\n";

static GLuint compile_shader(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    if (!sh) return 0;
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);

    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        GLsizei len = 0;
        glGetShaderInfoLog(sh, sizeof(log), &len, log);
        __android_log_print(ANDROID_LOG_ERROR, "bounce",
                            "Shader compile failed: %s", log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static int create_program(void) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, VERTEX_SHADER);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, FRAGMENT_SHADER);
    if (!vs || !fs) return 0;

    GLuint prog = glCreateProgram();
    if (!prog) return 0;
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        GLsizei len = 0;
        glGetProgramInfoLog(prog, sizeof(log), &len, log);
        __android_log_print(ANDROID_LOG_ERROR, "bounce",
                            "Program link failed: %s", log);
        glDeleteProgram(prog);
        prog = 0;
    }

    glDeleteShader(vs);
    glDeleteShader(fs);
    return (int)prog;
}

// ------------------------------------------------------------------
// Матрицы (ортографическая проекция)
// ------------------------------------------------------------------

static void ortho(float* m, float l, float r, float b, float t, float n, float f) {
    memset(m, 0, 16 * sizeof(float));
    m[0]  = 2.0f / (r - l);
    m[5]  = 2.0f / (t - b);
    m[10] = -2.0f / (f - n);
    m[12] = -(r + l) / (r - l);
    m[13] = -(t + b) / (t - b);
    m[14] = -(f + n) / (f - n);
    m[15] = 1.0f;
}

// Перегрузка для 2D-проекции: near=0, far=1
static void ortho2d(float* m, float l, float r, float b, float t) {
    ortho(m, l, r, b, t, -1.0f, 1.0f);
}

// ------------------------------------------------------------------
// Инициализация
// ------------------------------------------------------------------

// Создаёт (или пересоздаёт) offscreen-буфер под текущий виртуальный размер.
static void create_fbo(int vw, int vh) {
    if (vw <= 0 || vh <= 0) return;

    if (s_fbo) {
        glDeleteFramebuffers(1, &s_fbo);
        s_fbo = 0;
    }
    if (s_fbo_tex) {
        glDeleteTextures(1, &s_fbo_tex);
        s_fbo_tex = 0;
    }
    if (s_fbo_depth) {
        glDeleteRenderbuffers(1, &s_fbo_depth);
        s_fbo_depth = 0;
    }

    glGenTextures(1, &s_fbo_tex);
    glBindTexture(GL_TEXTURE_2D, s_fbo_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, vw, vh, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenRenderbuffers(1, &s_fbo_depth);
    glBindRenderbuffer(GL_RENDERBUFFER, s_fbo_depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, vw, vh);

    glGenFramebuffers(1, &s_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, s_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                           GL_TEXTURE_2D, s_fbo_tex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                              GL_RENDERBUFFER, s_fbo_depth);

    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        __android_log_print(ANDROID_LOG_ERROR, "bounce",
                            "FBO incomplete (%dx%d): 0x%x", vw, vh, status);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void gfx_init(void) {
    // Размеры поверхности запрашиваются из Java (см. JNI onSurfaceChanged)
    s_surface_w = VIRTUAL_W;
    s_surface_h = VIRTUAL_H;

    s_program = (GLuint)create_program();
    if (!s_program) return;

    glUseProgram(s_program);
    s_attr_pos   = glGetAttribLocation(s_program, "a_pos");
    s_attr_uv    = glGetAttribLocation(s_program, "a_uv");
    s_attr_color = glGetAttribLocation(s_program, "a_color");
    s_uniform_mvp           = glGetUniformLocation(s_program, "u_mvp");
    s_uniform_tex           = glGetUniformLocation(s_program, "u_tex");
    s_uniform_use_tex       = glGetUniformLocation(s_program, "u_use_tex");
    s_uniform_texture_size  = glGetUniformLocation(s_program, "u_texture_size");
    s_uniform_uv_normalized = glGetUniformLocation(s_program, "u_uv_normalized");
    s_uniform_mask_mode = glGetUniformLocation(s_program, "u_mask_mode");

    // VBO для батча
    glGenBuffers(1, &s_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 sizeof(BatchVertex) * MAX_SPRITES_PER_BATCH * VERTICES_PER_SPRITE,
                 NULL, GL_STREAM_DRAW);

    create_fbo(VIRTUAL_W, VIRTUAL_H);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    // Инициализация рендерера шрифтов
    cbmf_gl_init();

    reset_bound_texture();
    s_batch_count = 0;
}

void gfx_shutdown(void) {
    cbmf_gl_shutdown();

    for (int i = 0; i < s_tex_cache_count; i++) {
        if (s_tex_cache[i]) {
            if (s_tex_cache[i]->gl_tex) glDeleteTextures(1, &s_tex_cache[i]->gl_tex);
            free(s_tex_cache[i]->data);
            free(s_tex_cache[i]);
            s_tex_cache[i] = NULL;
        }
    }
    s_tex_cache_count = 0;

    if (s_fbo) { glDeleteFramebuffers(1, &s_fbo); s_fbo = 0; }
    if (s_fbo_tex) { glDeleteTextures(1, &s_fbo_tex); s_fbo_tex = 0; }
    if (s_fbo_depth) { glDeleteRenderbuffers(1, &s_fbo_depth); s_fbo_depth = 0; }
    if (s_vbo) { glDeleteBuffers(1, &s_vbo); s_vbo = 0; }
    if (s_program) { glDeleteProgram(s_program); s_program = 0; }
}

// Вызывается из Java при изменении размера поверхности
void gfx_set_surface_size(int w, int h) {
    if (w <= 0 || h <= 0) return;
    s_surface_w = w;
    s_surface_h = h;

    // --- Полноэкранная адаптация (без чёрных полос и без обрезки) ---
    //
    // Игровая логика работает в "виртуальном экране" - координатном
    // пространстве, в котором рисуется уровень, HUD и меню.
    //
    // Базовое разрешение - 480x272 (как на PSP). Чтобы игра заняла
    // ВЕСЬ экран телефона без искажений и без чёрных полос, мы
    // РАСШИРЯЕМ виртуальный экран по той оси, где есть запас:
    //
    //   - экран шире по соотношению -> расширяем ширину
    //   - экран выше -> расширяем высоту
    //
    // Масштаб всегда считается по ОДНОМУ коэффициенту для обеих осей,
    // поэтому один виртуальный пиксель соответствует одинаковому
    // числу экранных пикселей по X и по Y (нет сплющивания/растяжения).
    //
    // Расширение виртуального экрана означает, что игрок видит БОЛЬШЕ
    // уровня на широких экранах - это преимущество, а не поломка.
    // Камера центрирует игрока по расширенной области, поэтому мяч
    // всегда в центре экрана и никогда не пропадает за край.

    float aspect        = (float)w / (float)h;
    float base_aspect   = (float)VIRTUAL_W / (float)VIRTUAL_H;

    int virtual_w;
    int virtual_h;

    if (aspect > base_aspect) {
        // Экран шире базового - расширяем по X
        virtual_h = VIRTUAL_H;
        virtual_w = (int)((float)VIRTUAL_H * aspect + 0.5f);
        if (virtual_w > VIRTUAL_W * 3) virtual_w = VIRTUAL_W * 3;
    } else {
        // Экран выше базового - расширяем по Y
        virtual_w = VIRTUAL_W;
        virtual_h = (int)((float)VIRTUAL_W / aspect + 0.5f);
        if (virtual_h > VIRTUAL_H * 3) virtual_h = VIRTUAL_H * 3;
    }

    s_virtual_w = virtual_w;
    s_virtual_h = virtual_h;

    // Пересоздаём offscreen-буфер под новый размер
    if (s_fbo) {
        create_fbo(virtual_w, virtual_h);
    }

    // Размер виртуального экрана для игровой логики (types.h)
    g_virtual_width  = virtual_w;
    g_virtual_height = virtual_h;

    // Единый масштаб для обеих осей
    float s  = (float)w / (float)virtual_w;
    float s2 = (float)h / (float)virtual_h;
    if (s2 < s) s = s2;

    s_scale = s;
    s_offset_x = ((float)w - (float)virtual_w * s) * 0.5f;
    s_offset_y = ((float)h - (float)virtual_h * s) * 0.5f;

    // Видимая область = весь виртуальный экран (обрезания нет)
    s_visible_x = 0.0f;
    s_visible_y = 0.0f;
    s_visible_w = (float)virtual_w;
    s_visible_h = (float)virtual_h;
}

int  gfx_surface_width(void)  { return s_surface_w; }
int  gfx_surface_height(void) { return s_surface_h; }
float gfx_scale(void)         { return s_scale; }

// Видимая область виртуального экрана
void gfx_get_visible_area(float* x, float* y, float* w, float* h) {
    if (x) *x = s_visible_x;
    if (y) *y = s_visible_y;
    if (w) *w = s_visible_w;
    if (h) *h = s_visible_h;
}

// ------------------------------------------------------------------
// Кадр
// ------------------------------------------------------------------

void gfx_start_frame(void) {
    // Рендерим игру в offscreen буфер виртуального разрешения.
    glBindFramebuffer(GL_FRAMEBUFFER, s_fbo);
    glViewport(0, 0, s_virtual_w, s_virtual_h);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    s_batch_count = 0;
    reset_bound_texture();
}

void gfx_end_frame(void) {
    gfx_flush_batch();

    // Теперь блитим FBO на экран телефона.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, s_surface_w, s_surface_h);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(s_program);

    float m[16];
    // Проекция: экран телефона в пикселях, Y вверх
    ortho2d(m, 0.0f, (float)s_surface_w, (float)s_surface_h, 0.0f);
    glUniformMatrix4fv(s_uniform_mvp, 1, GL_FALSE, m);

    // Полноэкранный квад с текстурой FBO.
    // Держим UV/цвет в отдельных статических VBO, чтобы не мешать батчу.
    static GLuint aux_vbo = 0;
    static GLuint aux_vbo2 = 0;
    if (!aux_vbo) {
        glGenBuffers(1, &aux_vbo);
        glGenBuffers(1, &aux_vbo2);
    }

    float quad[] = {
        s_offset_x,                          s_offset_y + s_virtual_h * s_scale,
        s_offset_x + s_virtual_w * s_scale,  s_offset_y + s_virtual_h * s_scale,
        s_offset_x,                          s_offset_y,
        s_offset_x + s_virtual_w * s_scale,  s_offset_y,
    };
    static const float uvs[] = {
        0.0f, 1.0f,
        1.0f, 1.0f,
        0.0f, 0.0f,
        1.0f, 0.0f,
    };
    static const u32 colors[] = { 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF };

    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STREAM_DRAW);
    glEnableVertexAttribArray(s_attr_pos);
    glEnableVertexAttribArray(s_attr_uv);
    glEnableVertexAttribArray(s_attr_color);
    glVertexAttribPointer(s_attr_pos, 2, GL_FLOAT, GL_FALSE, 0, (void*)0);

    glBindBuffer(GL_ARRAY_BUFFER, aux_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(uvs), uvs, GL_STREAM_DRAW);
    glVertexAttribPointer(s_attr_uv, 2, GL_FLOAT, GL_FALSE, 0, (void*)0);

    glBindBuffer(GL_ARRAY_BUFFER, aux_vbo2);
    glBufferData(GL_ARRAY_BUFFER, sizeof(colors), colors, GL_STREAM_DRAW);
    glVertexAttribPointer(s_attr_color, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, (void*)0);

    glUniform1i(s_uniform_use_tex, 1);
    glUniform1i(s_uniform_tex, 0);
    // UV блита уже в диапазоне 0..1 - нормализация не нужна.
    glUniform1i(s_uniform_uv_normalized, 1);
    glUniform1i(s_uniform_mask_mode, 0);
    glUniform2f(s_uniform_texture_size, (float)s_virtual_w, (float)s_virtual_h);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s_fbo_tex);
    glEnable(GL_TEXTURE_2D);

    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    glDisableVertexAttribArray(s_attr_pos);
    glDisableVertexAttribArray(s_attr_uv);
    glDisableVertexAttribArray(s_attr_color);
    glDisable(GL_TEXTURE_2D);
}

void gfx_clear(u32 color) {
    float a = ((color >> 24) & 0xFF) / 255.0f;
    float r = ((color >> 16) & 0xFF) / 255.0f;
    float g = ((color >> 8) & 0xFF) / 255.0f;
    float b = (color & 0xFF) / 255.0f;
    glClearColor(r, g, b, a);
    glClear(GL_COLOR_BUFFER_BIT);
}

// Прямоугольник без текстуры - заливается сплошным цветом вершины.
// Цвет передаётся как ABGR (0xAABBGGRR), как на PSP.
void gfx_draw_rect(int x, int y, int w, int h, u32 color) {
    gfx_flush_batch();

    glUseProgram(s_program);

    float m[16];
    ortho2d(m, 0.0f, (float)s_virtual_w, (float)s_virtual_h, 0.0f);
    glUniformMatrix4fv(s_uniform_mvp, 1, GL_FALSE, m);

    glUniform1i(s_uniform_use_tex, 0);
    glUniform1i(s_uniform_tex, 0);

    float x0 = (float)x,       y0 = (float)y;
    float x1 = (float)(x + w), y1 = (float)(y + h);

    BatchVertex v[6];
    v[0].x = x0; v[0].y = y0; v[0].u = 0; v[0].v = 0; v[0].color = color;
    v[1].x = x1; v[1].y = y0; v[1].u = 0; v[1].v = 0; v[1].color = color;
    v[2].x = x0; v[2].y = y1; v[2].u = 0; v[2].v = 0; v[2].color = color;
    v[3].x = x1; v[3].y = y0; v[3].u = 0; v[3].v = 0; v[3].color = color;
    v[4].x = x1; v[4].y = y1; v[4].u = 0; v[4].v = 0; v[4].color = color;
    v[5].x = x0; v[5].y = y1; v[5].u = 0; v[5].v = 0; v[5].color = color;

    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(v), v, GL_STREAM_DRAW);

    glEnableVertexAttribArray(s_attr_pos);
    glEnableVertexAttribArray(s_attr_uv);
    glEnableVertexAttribArray(s_attr_color);

    glVertexAttribPointer(s_attr_pos, 2, GL_FLOAT, GL_FALSE, sizeof(BatchVertex),
                           (void*)offsetof(BatchVertex, x));
    glVertexAttribPointer(s_attr_uv, 2, GL_FLOAT, GL_FALSE, sizeof(BatchVertex),
                           (void*)offsetof(BatchVertex, u));
    glVertexAttribPointer(s_attr_color, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(BatchVertex),
                           (void*)offsetof(BatchVertex, color));

    glDrawArrays(GL_TRIANGLES, 0, 6);

    glDisableVertexAttribArray(s_attr_pos);
    glDisableVertexAttribArray(s_attr_uv);
    glDisableVertexAttribArray(s_attr_color);
}

// ------------------------------------------------------------------
// Батчинг спрайтов
// ------------------------------------------------------------------

void gfx_flush_batch(void) {
    if (s_batch_count <= 0) return;

    glUseProgram(s_program);

    float m[16];
    // Проекция виртуального экрана 480x272, Y вниз (как в PSP)
    ortho2d(m, 0.0f, (float)s_virtual_w, (float)s_virtual_h, 0.0f);
    glUniformMatrix4fv(s_uniform_mvp, 1, GL_FALSE, m);

    glUniform1i(s_uniform_use_tex, s_bound_tex ? 1 : 0);
    glUniform1i(s_uniform_tex, 0);
    // Спрайты задают UV в пикселях атласа - шейдер нормализует их
    // по размеру привязанной текстуры.
    glUniform1i(s_uniform_uv_normalized, 0);
    glUniform1i(s_uniform_mask_mode, 0);
    glUniform2f(s_uniform_texture_size, s_bound_tex_w, s_bound_tex_h);

    if (s_bound_tex) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, s_bound_tex);
        glEnable(GL_TEXTURE_2D);
    } else {
        glDisable(GL_TEXTURE_2D);
    }

    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 sizeof(BatchVertex) * (size_t)s_batch_count * VERTICES_PER_SPRITE,
                 s_batch, GL_STREAM_DRAW);

    glEnableVertexAttribArray(s_attr_pos);
    glEnableVertexAttribArray(s_attr_uv);
    glEnableVertexAttribArray(s_attr_color);

    glVertexAttribPointer(s_attr_pos, 2, GL_FLOAT, GL_FALSE, sizeof(BatchVertex),
                           (void*)offsetof(BatchVertex, x));
    glVertexAttribPointer(s_attr_uv, 2, GL_FLOAT, GL_FALSE, sizeof(BatchVertex),
                           (void*)offsetof(BatchVertex, u));
    glVertexAttribPointer(s_attr_color, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(BatchVertex),
                           (void*)offsetof(BatchVertex, color));

    glDrawArrays(GL_TRIANGLES, 0, s_batch_count * VERTICES_PER_SPRITE);

    glDisableVertexAttribArray(s_attr_pos);
    glDisableVertexAttribArray(s_attr_uv);
    glDisableVertexAttribArray(s_attr_color);

    s_batch_count = 0;
}

void gfx_bind_texture(texture_t* tex) {
    if (!tex) return;
    if (s_bound_tex != tex->gl_tex) {
        gfx_flush_batch();
        s_bound_tex = tex->gl_tex;
        s_bound_tex_w = (float)(tex->width  > 0 ? tex->width  : 1);
        s_bound_tex_h = (float)(tex->height > 0 ? tex->height : 1);
    }
}

void gfx_batch_sprite(int u1, int v1, int u2, int v2,
                      int x, int y, int w, int h) {
    gfx_batch_sprite_colored(u1, v1, u2, v2, x, y, w, h, 0xFFFFFFFF);
}

void gfx_batch_sprite_colored(int u1, int v1, int u2, int v2,
                      int x, int y, int w, int h, u32 color) {
    if (s_batch_count >= MAX_SPRITES_PER_BATCH) {
        gfx_flush_batch();
    }

    const float x0 = (float)x,       y0 = (float)y;
    const float x1 = (float)(x + w), y1 = (float)(y + h);
    const float fu0 = (float)u1, fv0 = (float)v1;
    const float fu1 = (float)u2, fv1 = (float)v2;

    BatchVertex* tv = &s_batch[(size_t)s_batch_count * VERTICES_PER_SPRITE];

    tv[0].x = x0; tv[0].y = y0; tv[0].u = fu0; tv[0].v = fv0; tv[0].color = color;
    tv[1].x = x1; tv[1].y = y0; tv[1].u = fu1; tv[1].v = fv0; tv[1].color = color;
    tv[2].x = x0; tv[2].y = y1; tv[2].u = fu0; tv[2].v = fv1; tv[2].color = color;

    tv[3].x = x1; tv[3].y = y0; tv[3].u = fu1; tv[3].v = fv0; tv[3].color = color;
    tv[4].x = x1; tv[4].y = y1; tv[4].u = fu1; tv[4].v = fv1; tv[4].color = color;
    tv[5].x = x0; tv[5].y = y1; tv[5].u = fu0; tv[5].v = fv1; tv[5].color = color;

    s_batch_count++;
}

// ------------------------------------------------------------------
// Текст
// ------------------------------------------------------------------

void gfx_draw_text(int x, int y, const char* text, u32 color, int font_height) {
    if (!text) return;
    gfx_flush_batch();
    cbmf_gl_draw_utf8(x, y, text, color, font_height);
}

int gfx_measure_text(const char* text, int font_height) {
    if (!text) return 0;
    return cbmf_gl_text_width(text, font_height);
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

// ------------------------------------------------------------------
// ------------------------------------------------------------------
// Батч глифов (используется рендерером шрифтов)
// ------------------------------------------------------------------

typedef struct {
    float u, v;
    u32   color;
    float x, y;
} GlyphBatchVertex;

// Рисует пачку глифов одной текстурой одним draw call.
// Текстура R8: амплитуда канала используется как alpha маска.
void gfx_draw_glyph_batch(GLuint tex, const void* verts, int vert_count) {
    if (!verts || vert_count <= 0) return;

    glUseProgram(s_program);

    float m[16];
    ortho2d(m, 0.0f, (float)s_virtual_w, (float)s_virtual_h, 0.0f);
    glUniformMatrix4fv(s_uniform_mvp, 1, GL_FALSE, m);

    glUniform1i(s_uniform_use_tex, 1);
    glUniform1i(s_uniform_tex, 0);
    // Глифы уже нормированы (cbmf_gl.c делит UV на размер текстуры).
    glUniform1i(s_uniform_uv_normalized, 1);
    // Текстура глифов одноканальная (GL_LUMINANCE) - маска в .r.
    glUniform1i(s_uniform_mask_mode, 1);
    glUniform2f(s_uniform_texture_size, (float)s_virtual_w, (float)s_virtual_h);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glEnable(GL_TEXTURE_2D);

    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 sizeof(GlyphBatchVertex) * (size_t)vert_count,
                 verts, GL_STREAM_DRAW);

    glEnableVertexAttribArray(s_attr_pos);
    glEnableVertexAttribArray(s_attr_uv);
    glEnableVertexAttribArray(s_attr_color);

    glVertexAttribPointer(s_attr_pos, 2, GL_FLOAT, GL_FALSE, sizeof(GlyphBatchVertex),
                           (void*)offsetof(GlyphBatchVertex, x));
    glVertexAttribPointer(s_attr_uv, 2, GL_FLOAT, GL_FALSE, sizeof(GlyphBatchVertex),
                           (void*)offsetof(GlyphBatchVertex, u));
    glVertexAttribPointer(s_attr_color, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(GlyphBatchVertex),
                           (void*)offsetof(GlyphBatchVertex, color));

    glDrawArrays(GL_TRIANGLES, 0, vert_count);

    glDisableVertexAttribArray(s_attr_pos);
    glDisableVertexAttribArray(s_attr_uv);
    glDisableVertexAttribArray(s_attr_color);
    glDisable(GL_TEXTURE_2D);

    reset_bound_texture();
}

// Кэш GL-текстур// ------------------------------------------------------------------

void gfx_register_texture(texture_t* tex) {
    if (!tex) return;
    if (s_tex_cache_count < MAX_CACHED_TEXTURES) {
        s_tex_cache[s_tex_cache_count++] = tex;
    }
}

void gfx_unregister_texture(texture_t* tex) {
    for (int i = 0; i < s_tex_cache_count; i++) {
        if (s_tex_cache[i] == tex) {
            s_tex_cache[i] = s_tex_cache[s_tex_cache_count - 1];
            s_tex_cache_count--;
            return;
        }
    }
}
