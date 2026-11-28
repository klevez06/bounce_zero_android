// sound_ott.h - Переносимая часть аудио Bounce: OTT-парсер и синтезатор.
//
// Выделена из PSP-версии (src/sound.c) без изменений в логике:
// парсинг OTT-рингтонов и генерация PCM. Платформенно-зависимая часть
// (воспроизведение) вынесена в sound_android.c (AAudio).

#ifndef SOUND_OTT_H
#define SOUND_OTT_H

#include <stdio.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SONGNAME_LEN 64

// Структура для парсинга OTT
struct ott_note_t {
    int tone;          // нота (0-15)
    int length;        // длительность (0-7)
    int modifier;      // модификатор ноты (0-3)
    int scale;         // октава (0-3)
    int style;         // стиль воспроизведения (0-3)
    int bpm;           // темп
    int volume;        // громкость (0-15)
};

struct ott_info_t {
    char songname[SONGNAME_LEN];
    int loop;
    int scale;
    int style;
    int bpm;
    int volume;
    int note_count;
    struct ott_note_t notes[1024];
};

struct ott_player_t {
    struct ott_info_t *ott_info;
    int current_note;
    float note_time;
    float note_duration;
    float frequency;
    uint32_t phase;        // Fixed-point фазовый накопитель (Q32.32)
    uint32_t phase_inc;    // Fixed-point приращение фазы за сэмпл
    uint16_t env_q15;      // 0..32767, огибающая (Q15)
    int is_playing;
    int sample_rate;
};

// --- Парсер ---
int parse_ott(FILE *in, struct ott_info_t *ott_info);
int get_bits(unsigned char *buffer, int *ptr, int *bitptr, int bits);
int reverse_tempo(int l);
int parse_ringtone(unsigned char *buffer, int ptr, struct ott_info_t *ott_info);

// --- Синтезатор ---
float ott_tone_to_frequency(int tone, int scale);
float ott_length_to_duration(int length, int bpm);
void ott_player_init(struct ott_player_t *player, struct ott_info_t *ott_info);
void ott_player_start(struct ott_player_t *player);
void ott_player_stop(struct ott_player_t *player);

// Рендерит один сэмпл (mono, 16-bit). Используется в аудио-коллбэке.
int32_t ott_render_next_sample(struct ott_player_t *player);

#ifdef __cplusplus
}
#endif

#endif
