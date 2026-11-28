// host_png.c - Загрузка PNG для хост-тестхарнесса.
//
// Использует ту же функцию stb_image, что и Android-версия, но читает
// файлы с диска вместо assets.

#include "platform.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

texture_t* png_load_texture_vram(const char* path) {
    if (!path) return NULL;

    FILE* f = fopen(path, "rb");
    if (!f) {
        // Пробуем через assets-обёртку
        extern FILE* platform_fopen_assets(const char* p, const char* m);
        f = platform_fopen_assets(path, "rb");
        if (!f) return NULL;
    }

    int w = 0, h = 0, comp = 0;
    unsigned char* pixels = stbi_load_from_file(f, &w, &h, &comp, 4);
    fclose(f);

    if (!pixels) {
        fprintf(stderr, "host: cannot load PNG %s: %s\n", path, stbi_failure_reason());
        return NULL;
    }

    texture_t* tex = (texture_t*)calloc(1, sizeof(texture_t));
    if (!tex) { stbi_image_free(pixels); return NULL; }

    tex->data = pixels;
    tex->width = w;
    tex->height = h;
    tex->actual_width = w;
    tex->actual_height = h;
    tex->format = 0;
    tex->is_vram = 0;
    tex->gl_tex = 0;
    return tex;
}

void png_free_texture(texture_t* tex) {
    if (!tex) return;
    if (tex->data) stbi_image_free(tex->data);
    free(tex);
}

sprite_rect_t png_create_sprite_rect(texture_t* tex, int x, int y, int w, int h) {
    (void)tex;
    sprite_rect_t r = { x, y, w, h };
    return r;
}

void png_draw_sprite(texture_t* tex, sprite_rect_t* sprite, int x, int y, int w, int h) {
    if (!tex || !sprite) return;
    gfx_bind_texture(tex);
    gfx_batch_sprite(sprite->x, sprite->y,
                     sprite->x + sprite->w, sprite->y + sprite->h,
                     x, y, w, h);
}

void png_draw_sprite_uv4(texture_t* tex,
                         int u_tl, int v_tl,
                         int u_tr, int v_tr,
                         int u_bl, int v_bl,
                         int u_br, int v_br,
                         int x, int y, int w, int h) {
    if (!tex) return;
    gfx_bind_texture(tex);
    gfx_batch_sprite(u_tl, v_tl, u_br, v_br, x, y, w, h);
}

void png_draw_sprite_transform(texture_t* tex, sprite_rect_t* sprite,
                               int x, int y, int w, int h,
                               png_transform_t transform) {
    if (!tex || !sprite) return;
    if (transform == PNG_TRANSFORM_IDENTITY) {
        png_draw_sprite(tex, sprite, x, y, w, h);
        return;
    }
    gfx_bind_texture(tex);
    int u0 = sprite->x, v0 = sprite->y;
    int u1 = sprite->x + sprite->w, v1 = sprite->y + sprite->h;
    switch (transform) {
        case PNG_TRANSFORM_FLIP_X:
        case PNG_TRANSFORM_ROT_180:
        case PNG_TRANSFORM_ROT_270_FLIP_X:
        case PNG_TRANSFORM_ROT_270_FLIP_XY:
            gfx_batch_sprite(u1, v0, u0, v1, x, y, w, h);
            break;
        default:
            gfx_batch_sprite(u0, v0, u1, v1, x, y, w, h);
            break;
    }
}
