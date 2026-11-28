// local_android.c - Локализация на Android.
//
// Логика парсинга бинарного формата lang.* полностью перенесена из
// PSP-версии (src/local.c) - формат файлов тот же.
// Отличие: язык определяется через JNI (java.util.Locale), а не через
// PSP-системные параметры.

#include "platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#define MAX_STRING_ID 32
#define MAX_STRING_LENGTH 1024

static char s_phone_lang[8] = "xx";
static char s_string_cache[MAX_STRING_ID][MAX_STRING_LENGTH];
static bool s_cache_initialized = false;

// Вызывается из JNI: код языка (например "ru-RU", "de", "xx")
void local_set_lang(const char* lang) {
    if (!lang) return;
    snprintf(s_phone_lang, sizeof(s_phone_lang), "%s", lang);
    s_cache_initialized = false;
}

const char* local_get_lang(void) {
    return s_phone_lang;
}

extern FILE* platform_fopen_assets(const char* path, const char* mode);

static void initialize_string_cache(void) {
    if (s_cache_initialized) return;

    char filename[64];
    snprintf(filename, sizeof(filename), "lang/lang.%s", s_phone_lang);

    FILE* file = platform_fopen_assets(filename, "rb");
    if (!file) {
        // Если не найден, пробуем английский
        file = platform_fopen_assets("lang/lang.xx", "rb");
        if (!file) {
            for (int i = 0; i < MAX_STRING_ID; i++) {
                strcpy(s_string_cache[i], "NoLang");
            }
            s_cache_initialized = true;
            return;
        }
    }

    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);

    if (file_size <= 0) {
        fclose(file);
        for (int i = 0; i < MAX_STRING_ID; i++) {
            strcpy(s_string_cache[i], "Err");
        }
        s_cache_initialized = true;
        return;
    }

    unsigned char* buffer = (unsigned char*)malloc(file_size);
    if (!buffer) {
        fclose(file);
        for (int i = 0; i < MAX_STRING_ID; i++) {
            strcpy(s_string_cache[i], "Err");
        }
        s_cache_initialized = true;
        return;
    }

    size_t read = fread(buffer, 1, (size_t)file_size, file);
    fclose(file);
    if ((long)read != file_size) {
        free(buffer);
        for (int i = 0; i < MAX_STRING_ID; i++) {
            strcpy(s_string_cache[i], "Err");
        }
        s_cache_initialized = true;
        return;
    }

    // Сначала определяем сколько строк в файле
    int actual_string_count = 0;
    for (int string_id = 0; string_id < 100; string_id++) {
        size_t offset = (size_t)string_id * 2;
        if (offset + 2 > (size_t)file_size) break;

        unsigned short string_offset = (buffer[offset] << 8) | buffer[offset + 1];
        if (string_offset + 2 > file_size) break;

        unsigned short length = (buffer[string_offset] << 8) | buffer[string_offset + 1];
        if (string_offset + 2 + length > file_size) break;

        actual_string_count = string_id + 1;
    }

    // Загружаем все строки в кэш
    for (int string_id = 0; string_id < MAX_STRING_ID && string_id < actual_string_count; string_id++) {
        size_t offset = (size_t)string_id * 2;

        if (offset + 2 > (size_t)file_size) {
            strcpy(s_string_cache[string_id], "Err");
            continue;
        }

        unsigned short string_offset = (buffer[offset] << 8) | buffer[offset + 1];
        offset = string_offset;

        if (offset + 2 > (size_t)file_size) {
            strcpy(s_string_cache[string_id], "Err");
            continue;
        }

        unsigned short length = (buffer[offset] << 8) | buffer[offset + 1];
        offset += 2;

        if (offset + length > (size_t)file_size) {
            strcpy(s_string_cache[string_id], "Err");
            continue;
        }

        if (length > 0 && length < MAX_STRING_LENGTH - 1) {
            memcpy(s_string_cache[string_id], buffer + offset, length);
            s_string_cache[string_id][length] = '\0';
        } else if (length == 0) {
            s_string_cache[string_id][0] = '\0';
        } else {
            strcpy(s_string_cache[string_id], "TooLong");
        }
    }

    free(buffer);
    s_cache_initialized = true;
}

const char* local_get_text(int string_id) {
    initialize_string_cache();

    if (string_id < 0 || string_id >= MAX_STRING_ID) {
        return "BadID";
    }

    return s_string_cache[string_id];
}

// Вспомогательная функция замены подстроки (как replace() в Java Local.java)
static char* str_replace(char* dest, size_t dest_size, const char* src,
                        const char* search, const char* replace) {
    const char* pos = strstr(src, search);

    if (pos == NULL) {
        size_t src_len = strlen(src);
        if (src_len >= dest_size) src_len = dest_size - 1;
        memcpy(dest, src, src_len);
        dest[src_len] = '\0';
        return dest;
    }

    size_t prefix_len = pos - src;
    size_t search_len = strlen(search);
    size_t replace_len = strlen(replace);
    size_t suffix_len = strlen(pos + search_len);

    if (prefix_len + replace_len + suffix_len >= dest_size) {
        size_t src_len = strlen(src);
        if (src_len >= dest_size) src_len = dest_size - 1;
        memcpy(dest, src, src_len);
        dest[src_len] = '\0';
        return dest;
    }

    memcpy(dest, src, prefix_len);
    memcpy(dest + prefix_len, replace, replace_len);
    strcpy(dest + prefix_len + replace_len, pos + search_len);

    return dest;
}

const char* local_get_text_with_params(int string_id, const char** params, int param_count) {
    const char* base_str = local_get_text(string_id);

    if (param_count <= 0 || params == NULL) {
        return base_str;
    }

    static char result_buffer[MAX_STRING_LENGTH];
    static char temp_buffer[MAX_STRING_LENGTH];

    strncpy(result_buffer, base_str, MAX_STRING_LENGTH - 1);
    result_buffer[MAX_STRING_LENGTH - 1] = '\0';

    if (param_count == 1) {
        str_replace(temp_buffer, MAX_STRING_LENGTH, result_buffer, "%U", params[0]);
        strcpy(result_buffer, temp_buffer);
    } else {
        for (int i = 0; i < param_count && i < 99; i++) {
            char placeholder[16];
            snprintf(placeholder, sizeof(placeholder), "%%%dU", i);
            str_replace(temp_buffer, MAX_STRING_LENGTH, result_buffer, placeholder, params[i]);
            strcpy(result_buffer, temp_buffer);
        }
    }

    return result_buffer;
}
