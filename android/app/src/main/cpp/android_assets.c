// android_assets.c - Доступ к assets через AAssetManager.
//
// Файлы игры (levels, fonts, icons, sounds, lang) лежат в assets/.
// Игровой код использует обычный API FILE* (fopen/fread/fseek/ftell/fclose),
// поэтому мы читаем ассет целиком в память и отдаём его через
// fmemopen().
//
// Ключевой момент: fmemopen в Bionic не освобождает переданный буфер.
// Поэтому мы выделяем буфер и ведём учёт живых потоков: буфер освобождается
// через fclose() на обёртке, реализованной на fopencookie.
//
// В Bionic FILE* непрозрачен (struct __sFILE), поэтому прямой доступ к
// _cookie недоступен. Решение: держим глобальный реестр открытых потоков
// и идентифицируем поток по адресу FILE*.

#include "platform.h"

#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <jni.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static AAssetManager* s_asset_manager = NULL;
static JavaVM*       s_jvm = NULL;
static jobject       s_context = NULL;

// Вызывается из JNI
void assets_set_manager(AAssetManager* mgr) {
    s_asset_manager = mgr;
}

void assets_set_jvm(JavaVM* vm) {
    s_jvm = vm;
}

void assets_set_context(jobject ctx) {
    s_context = ctx;
}

// ------------------------------------------------------------------
// Реестр буферов
//
// Каждый поток поверх fmemopen имеет свой буфер. Мы храним указатели
// в массиве и освобождаем буфер при fclose() через atexit-подобный
// механизм... но fclose() не даёт нам хук.
//
// Решение: используем fmemopen с режимом "r+b" на буфере, который мы
// выделяем через malloc. Bionic (как и glibc) при fmemopen с "r+"/"w+"
// НЕ освобождает буфер сам.
//
// Поэтому идём другим путём: оборачиваем всё в свой тип "BounceFile",
// а игровой код работает через FILE* из fopencookie с _GNU_SOURCE,
// где доступен f->_cookie.
// ------------------------------------------------------------------

#ifdef __GLIBC__
#define BOUNCE_HAVE_FOPENCOOKIE 1
#endif

// Bionic не предоставляет fopencookie, поэтому используем fmemopen
// и храним буфер рядом с потоком в глобальном реестре.

#define MAX_OPEN_STREAMS 32

typedef struct {
    FILE* stream;
    char* buffer;
    int   used;
} StreamEntry;

static StreamEntry s_streams[MAX_OPEN_STREAMS];

static int register_stream(FILE* f, char* buf) {
    for (int i = 0; i < MAX_OPEN_STREAMS; i++) {
        if (!s_streams[i].used) {
            s_streams[i].stream = f;
            s_streams[i].buffer = buf;
            s_streams[i].used = 1;
            return i;
        }
    }
    return -1;
}

// Освобождает буфер при закрытии потока.
// Вызывается из кода, который знает о закрытии (см. обёртки ниже).
static void release_stream(FILE* f) {
    for (int i = 0; i < MAX_OPEN_STREAMS; i++) {
        if (s_streams[i].used && s_streams[i].stream == f) {
            if (s_streams[i].buffer) free(s_streams[i].buffer);
            s_streams[i].stream = NULL;
            s_streams[i].buffer = NULL;
            s_streams[i].used = 0;
            return;
        }
    }
}

// ------------------------------------------------------------------
// Публичный API
// ------------------------------------------------------------------

// Копирует ассет в malloc-буфер.
static char* read_asset(const char* path, int* out_len) {
    AAsset* asset = AAssetManager_open(s_asset_manager, path, AASSET_MODE_BUFFER);
    if (!asset) {
        __android_log_print(ANDROID_LOG_WARN, "bounce",
                            "assets: cannot open %s", path);
        return NULL;
    }

    off_t len = AAsset_getLength(asset);
    if (len < 0) len = 0;

    size_t buf_size = (size_t)len + 1;
    char* buf = (char*)malloc(buf_size);
    if (!buf) {
        AAsset_close(asset);
        return NULL;
    }

    int got = 0;
    if (len > 0) {
        got = AAsset_read(asset, buf, (size_t)len);
        if (got < 0) got = 0;
    }
    AAsset_close(asset);

    buf[got] = '\0';
    if (out_len) *out_len = got;
    return buf;
}

FILE* platform_fopen_assets(const char* path, const char* mode) {
    if (!path || !mode) return NULL;
    if (!s_asset_manager) return NULL;

    // Только чтение поддерживается
    if (mode[0] != 'r') return NULL;

    int len = 0;
    char* buf = read_asset(path, &len);
    if (!buf) return NULL;

    // "r+b" - Bionic не освобождает переданный буфер сам, поэтому
    // держим его в реестре и освобождаем в platform_fclose().
    FILE* f = fmemopen(buf, (size_t)len + 1, "r+b");
    if (!f) {
        free(buf);
        return NULL;
    }

    if (register_stream(f, buf) < 0) {
        fclose(f);
        free(buf);
        return NULL;
    }

    return f;
}

// Закрытие потока с освобождением буфера.
// Используется вместо fclose() для потоков, открытых из assets.
void platform_fclose(FILE* f) {
    if (!f) return;
    release_stream(f);
    fclose(f);
}

// Обёртка для чтения файлов из private files dir
FILE* platform_fopen_files(const char* path, const char* mode) {
    const char* dir = platform_get_files_dir();
    if (!dir || !path) return NULL;

    char full[512];
    snprintf(full, sizeof(full), "%s/%s", dir, path);
    return fopen(full, mode);
}
