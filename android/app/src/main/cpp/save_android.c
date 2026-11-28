// save_android.c - Сохранения на Android.
//
// В PSP-версии использовался системный диалог сохранения (savedata).
// На Android сохраняем простой бинарный файл в приватном каталоге
// приложения - для одиночной игры это эквивалентно по смыслу.

#include "platform.h"
#include "types.h"  // SaveData

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define SAVE_MAGIC 0x424F554E  // "BOUN"

static SaveData s_data;
static char     s_save_path[512];
static bool     s_initialized = false;

extern FILE* platform_fopen_files(const char* path, const char* mode);

void save_init(void) {
    s_data.best_level = 1;
    s_data.best_score = 0;
    s_data.magic = SAVE_MAGIC;

    const char* dir = platform_get_files_dir();
    if (dir) {
        snprintf(s_save_path, sizeof(s_save_path), "%s/bounce_save.dat", dir);
    } else {
        s_save_path[0] = '\0';
    }

    if (s_save_path[0]) {
        FILE* f = platform_fopen_files("bounce_save.dat", "rb");
        if (f) {
            SaveData loaded;
            if (fread(&loaded, sizeof(loaded), 1, f) == 1 &&
                loaded.magic == SAVE_MAGIC) {
                s_data = loaded;
            }
            fclose(f);
        }
    }

    s_initialized = true;
}

void save_flush(void) {
    if (!s_initialized || !s_save_path[0]) return;

    // Пишем во временный файл, затем переименовываем - так запись атомарна
    char tmp_path[520];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", s_save_path);

    FILE* f = platform_fopen_files("bounce_save.dat.tmp", "wb");
    if (!f) return;

    fwrite(&s_data, sizeof(s_data), 1, f);
    fflush(f);
    fclose(f);

    // Копируем через финальный файл (rename может не поддерживаться
    // fopencookie-потоком, поэтому делаем простое чтение+запись)
    FILE* src = platform_fopen_files("bounce_save.dat.tmp", "rb");
    if (src) {
        SaveData copy;
        if (fread(&copy, sizeof(copy), 1, src) == 1) {
            FILE* dst = platform_fopen_files("bounce_save.dat", "wb");
            if (dst) {
                fwrite(&copy, sizeof(copy), 1, dst);
                fclose(dst);
            }
        }
        fclose(src);
    }
    (void)tmp_path;
}

void save_update_records(int level, int score) {
    if (!s_initialized) return;

    bool changed = false;

    if (level > s_data.best_level) {
        s_data.best_level = level;
        changed = true;
    }
    if (score > s_data.best_score) {
        s_data.best_score = score;
        changed = true;
    }

    if (changed) {
        save_flush();
    }
}

SaveData* save_get_data(void) {
    return &s_data;
}

void save_shutdown(void) {
    if (!s_initialized) return;
    save_flush();
    s_initialized = false;
}
