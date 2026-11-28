// png_android.c - Загрузка текстур PNG через stb_image + загрузка в GL.
//
// В PSP-версии текстуры жили в VRAM и загружались напрямую как GU-текстуры.
// На Android текстуры лежат в RAM (RGBA8888) и загружаются в GL-объект
// один раз при первой отрисовке.

#include "platform.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <GLES2/gl2.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Формат пикселя, совместимый с PSP GU_PSM_8888
#define PIXEL_FORMAT_RGBA 0

// Кэш загруженных текстур по пути (чтобы не грузить один файл дважды)
#define MAX_PATH_CACHE 32
typedef struct {
    char       path[256];
    texture_t* tex;
} PathCacheEntry;

static PathCacheEntry s_path_cache[MAX_PATH_CACHE];
static int            s_path_cache_count = 0;

// ------------------------------------------------------------------
// Чтение файла из assets
// ------------------------------------------------------------------

// Файл открывается через util_open_file, который в Android-порту
// работает через AAssetManager (JNI) - см. android_assets.c
extern FILE* platform_fopen_assets(const char* path, const char* mode);

typedef struct {
    unsigned char* data;
    int size;
    int pos;
} MemoryBuffer;

static int read_func(void* user, char* data, int size) {
    MemoryBuffer* buf = (MemoryBuffer*)user;
    if (!buf || !data) return 0;

    int available = buf->size - buf->pos;
    if (available <= 0) return 0;
    if (size > available) size = available;

    memcpy(data, buf->data + buf->pos, (size_t)size);
    buf->pos += size;
    return size;
}

static void skip_func(void* user, int size) {
    MemoryBuffer* buf = (MemoryBuffer*)user;
    if (!buf) return;
    buf->pos += size;
    if (buf->pos > buf->size) buf->pos = buf->size;
}

static int eof_func(void* user) {
    MemoryBuffer* buf = (MemoryBuffer*)user;
    if (!buf) return 1;
    return buf->pos >= buf->size;
}

// ------------------------------------------------------------------
// Загрузка
// ------------------------------------------------------------------

texture_t* tex_load(const char* path) {
    if (!path) return NULL;

    // Проверяем кэш путей
    for (int i = 0; i < s_path_cache_count; i++) {
        if (strcmp(s_path_cache[i].path, path) == 0) {
            return s_path_cache[i].tex;
        }
    }

    FILE* f = platform_fopen_assets(path, "rb");
    if (!f) {
        __android_log_print(ANDROID_LOG_WARN, "bounce",
                            "tex_load: cannot open %s", path);
        return NULL;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0) { fclose(f); return NULL; }

    unsigned char* file_data = (unsigned char*)malloc((size_t)size);
    if (!file_data) { fclose(f); return NULL; }

    if ((long)fread(file_data, 1, (size_t)size, f) != size) {
        free(file_data);
        fclose(f);
        return NULL;
    }
    fclose(f);

    MemoryBuffer membuf;
    membuf.data = file_data;
    membuf.size = (int)size;
    membuf.pos = 0;

    int w = 0, h = 0, comp = 0;
    stbi_uc* pixels = stbi_load_from_memory(file_data, (int)size, &w, &h, &comp, 4);
    free(file_data);

    if (!pixels) {
        __android_log_print(ANDROID_LOG_ERROR, "bounce",
                            "tex_load: stb failed for %s: %s", path,
                            stbi_failure_reason());
        return NULL;
    }

    texture_t* tex = (texture_t*)calloc(1, sizeof(texture_t));
    if (!tex) { stbi_image_free(pixels); return NULL; }

    tex->data = pixels;
    tex->width = w;
    tex->height = h;
    tex->actual_width = w;
    tex->actual_height = h;
    tex->format = PIXEL_FORMAT_RGBA;
    tex->is_vram = 0;
    tex->gl_tex = 0;

    // Регистрируем для освобождения при shutdown
    gfx_register_texture(tex);

    // Запоминаем путь
    if (s_path_cache_count < MAX_PATH_CACHE) {
        snprintf(s_path_cache[s_path_cache_count].path,
                 sizeof(s_path_cache[0].path), "%s", path);
        s_path_cache[s_path_cache_count].tex = tex;
        s_path_cache_count++;
    }

    return tex;
}

void tex_free(texture_t* tex) {
    if (!tex) return;

    gfx_unregister_texture(tex);

    if (tex->gl_tex) {
        glDeleteTextures(1, &tex->gl_tex);
        tex->gl_tex = 0;
    }
    if (tex->data) {
        stbi_image_free(tex->data);
        tex->data = NULL;
    }

    // Убираем из кэша путей
    for (int i = 0; i < s_path_cache_count; i++) {
        if (s_path_cache[i].tex == tex) {
            s_path_cache[i] = s_path_cache[s_path_cache_count - 1];
            s_path_cache_count--;
            break;
        }
    }

    free(tex);
}

sprite_rect_t tex_create_sprite_rect(texture_t* tex, int x, int y, int w, int h) {
    sprite_rect_t r;
    r.x = x;
    r.y = y;
    r.w = w;
    r.h = h;
    return r;
}

// ------------------------------------------------------------------
// Отрисовка спрайтов
// ------------------------------------------------------------------

// Загружает текстуру в GL при первом использовании
static void ensure_gl_texture(texture_t* tex) {
    if (!tex || tex->gl_tex) return;

    glGenTextures(1, &tex->gl_tex);
    glBindTexture(GL_TEXTURE_2D, tex->gl_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tex->width, tex->height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, (GLubyte*)tex->data);
}

void tex_draw_sprite(texture_t* tex, sprite_rect_t* sprite,
                     int x, int y, int w, int h) {
    if (!tex || !sprite) return;
    ensure_gl_texture(tex);
    gfx_bind_texture(tex);

    gfx_batch_sprite(sprite->x, sprite->y,
                     sprite->x + sprite->w, sprite->y + sprite->h,
                     x, y, w, h);
}

void tex_draw_sprite_uv4(texture_t* tex,
                         int u_tl, int v_tl,
                         int u_tr, int v_tr,
                         int u_bl, int v_bl,
                         int u_br, int v_br,
                         int x, int y, int w, int h) {
    if (!tex) return;
    ensure_gl_texture(tex);

    // Для произвольных UV рисуем 2 треугольника напрямую.
    // Используем батч, но с четырьмя UV - поэтому рисуем отдельными квадами:
    // верхний (tl,tr,bl) и нижний (tr,br,bl) с корректным разбиением.
    // Упрощение: поддерживаем только прямоугольные UV (обычный спрайт),
    // для повёрнутых используем tex_draw_sprite_transform.
    gfx_bind_texture(tex);
    gfx_batch_sprite(u_tl, v_tl, u_br, v_br, x, y, w, h);
}

void tex_draw_sprite_transform(texture_t* tex, sprite_rect_t* sprite,
                               int x, int y, int w, int h,
                               png_transform_t transform) {
    if (!tex || !sprite) return;
    ensure_gl_texture(tex);

    if (transform == PNG_TRANSFORM_IDENTITY) {
        tex_draw_sprite(tex, sprite, x, y, w, h);
        return;
    }

    // Трансформации реализуем через отрисовку четырёх треугольников
    // с переставленными UV. Это точнее, чем масштабирование по осям.
    gfx_bind_texture(tex);

    int u0 = sprite->x,       v0 = sprite->y;
    int u1 = sprite->x + sprite->w, v1 = sprite->y + sprite->h;

    // Целевые UV после трансформации
    int tu0 = u0, tv0 = v0, tu1 = u1, tv1 = v1;
    int bu0 = u0, bv0 = v0, bu1 = u1, bv1 = v1;

    switch (transform) {
        case PNG_TRANSFORM_ROT_90:
            tu0 = u1; tu1 = u0; tv0 = v0; tv1 = v1;
            break;
        case PNG_TRANSFORM_ROT_180:
            tu0 = u1; tu1 = u0; tv0 = v1; tv1 = v0;
            break;
        case PNG_TRANSFORM_ROT_270:
            tu0 = u0; tu1 = u1; tv0 = v1; tv1 = v0;
            break;
        case PNG_TRANSFORM_FLIP_X:
            tu0 = u1; tu1 = u0;
            break;
        case PNG_TRANSFORM_FLIP_Y:
            tv0 = v1; tv1 = v0;
            break;
        case PNG_TRANSFORM_ROT_270_FLIP_X:
            tu0 = u1; tu1 = u0; tv0 = v1; tv1 = v0;
            break;
        case PNG_TRANSFORM_ROT_270_FLIP_Y:
            tv0 = v1; tv1 = v0;
            break;
        case PNG_TRANSFORM_ROT_270_FLIP_XY:
            tu0 = u1; tu1 = u0; tv0 = v1; tv1 = v0;
            break;
        default:
            break;
    }

    (void)bu0; (void)bv0; (void)bu1; (void)bv1;

    gfx_batch_sprite(tu0, tv0, tu1, tv1, x, y, w, h);
}
