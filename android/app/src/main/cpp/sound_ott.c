// sound_ott.c - Переносимая часть аудио: OTT-парсер и синтезатор.
//
// Выделена из PSP-версии src/sound.c без изменения логики - только
// убраны вызовы PSP Audio (sceKernelCpuSuspendIntr и т.п.) и микшер.
// Функции парсинга и генерации точно соответствуют оригиналу,
// чтобы звук в Android-порте совпадал с PSP-версией.

#include "sound_ott.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// Fixed-point wavetable для оптимизации производительности
#define WAVETABLE_SIZE 1024
#define PHASE_BITS 32
#define PHASE_MASK 0xFFFFFFFF
#define AUDIO_SR 44100

// Константы огибающей (~2-3 мс атака/релиз при 44.1 кГц)
#define ATT_Q15  512   // ≈0.0156
#define REL_Q15  512
#define OTT_BUFFER_SIZE 16738  // Максимальный размер OTT буфера (как в оригинале)

// Предвычисленная синусоидальная таблица (16-bit signed samples)
static short g_sine_table[WAVETABLE_SIZE];
static int g_wavetable_initialized = 0;

// Инициализация wavetable (вызывается один раз)
static void init_wavetable(void) {
    if (g_wavetable_initialized) return;

    for (int i = 0; i < WAVETABLE_SIZE; i++) {
        float angle = 2.0f * (float)M_PI * (float)i / (float)WAVETABLE_SIZE;
        float sine_value = sinf(angle);
        // Полная амплитуда 16-bit: ±32767 (масштабирование вынесено в микшер)
        g_sine_table[i] = (short)(sine_value * 32767.0f);
    }

    g_wavetable_initialized = 1;
}

// Конвертация частоты в fixed-point приращение фазы
static uint32_t frequency_to_phase_inc(float frequency, int sample_rate) {
    if (frequency <= 0.0f) return 0;

    // phase_inc = (frequency / sample_rate) * 2^32
    double phase_inc_float = ((double)frequency / (double)sample_rate) * 4294967296.0;
    return (uint32_t)phase_inc_float;
}

// извлечено из general.c - точная копия
int reverse_tempo(int l)
{
    short int tempo_code[32] = { 25,28,31,35,40,45,50,56,63,70,80,90,100,
                                112,125,140,160,180,200,225,250,285,320,
                                355,400,450,500,565,635,715,800,900 };
    return tempo_code[l];
}

// Extracted from parse_sckl.c - с защитой от переполнения буфера
int get_bits(unsigned char *buffer, int *ptr, int *bitptr, int bits)
{
    unsigned int holding;
    int i;

    // Защита от чтения за границами буфера (размер 16738)
    if (*ptr >= OTT_BUFFER_SIZE - 1) {
        return 0;
    }

    holding = (buffer[*ptr] << 8) + buffer[*ptr + 1];
    i = (holding >> (16 - (bits + (*bitptr)))) & ((1 << bits) - 1);

    *bitptr = *bitptr + bits;
    if (*bitptr > 7)
    {
        *bitptr = *bitptr - 8;
        (*ptr)++;
    }

    return i;
}

// Modified parse_ringtone to store notes instead of outputting them
int parse_ringtone(unsigned char *buffer, int ptr, struct ott_info_t *ott_info)
{
    int bitptr;
    int k, t, x;
    int patterns, count;
    int pattern_id;

    bitptr = 0;
    t = 0;
    ott_info->note_count = 0;

    k = get_bits(buffer, &t, &bitptr, 8);
    get_bits(buffer, &t, &bitptr, 8);
    k = get_bits(buffer, &t, &bitptr, 7);
    k = get_bits(buffer, &t, &bitptr, 3);

    if (k != 1 && k != 2)
    {
        return 0;
    }

    k = get_bits(buffer, &t, &bitptr, 4);

    // Extract song name
    for (x = 0; x < k; x++)
    {
        ott_info->songname[x] = get_bits(buffer, &t, &bitptr, 8);
    }
    ott_info->songname[x] = 0;

    patterns = get_bits(buffer, &t, &bitptr, 8);

    while (t < ptr && t < OTT_BUFFER_SIZE - 1)
    {
        if (patterns == 0) break;

        get_bits(buffer, &t, &bitptr, 3);
        get_bits(buffer, &t, &bitptr, 2);
        ott_info->loop = get_bits(buffer, &t, &bitptr, 4);
        count = get_bits(buffer, &t, &bitptr, 8);

        if (count > 100) count = 100;

        for (x = 0; x < count; x++)
        {
            if (t >= ptr || t >= OTT_BUFFER_SIZE - 1) break;

            k = get_bits(buffer, &t, &bitptr, 3);

            if (k == 0)
            {
                pattern_id = get_bits(buffer, &t, &bitptr, 2);
                (void)pattern_id;
            }
            else if (k == 1)
            {
                // This is a note - store it completely
                if (ott_info->note_count < 1024)
                {
                    struct ott_note_t *note = &ott_info->notes[ott_info->note_count];
                    note->tone = get_bits(buffer, &t, &bitptr, 4);
                    note->length = get_bits(buffer, &t, &bitptr, 3);
                    note->modifier = get_bits(buffer, &t, &bitptr, 2);
                    note->scale = ott_info->scale;
                    note->style = ott_info->style;
                    note->bpm = ott_info->bpm;
                    note->volume = ott_info->volume;
                    ott_info->note_count++;
                }
            }
            else if (k == 2)
            {
                ott_info->scale = get_bits(buffer, &t, &bitptr, 2);
                if (ott_info->scale > 0) ott_info->scale--;
            }
            else if (k == 3)
            {
                ott_info->style = get_bits(buffer, &t, &bitptr, 2);
            }
            else if (k == 4)
            {
                k = get_bits(buffer, &t, &bitptr, 5);
                ott_info->bpm = reverse_tempo(k);
            }
            else if (k == 5)
            {
                ott_info->volume = get_bits(buffer, &t, &bitptr, 4);
            }
        }

        if (t >= ptr) break;
        patterns--;
    }

    return 0;
}

// Extracted from parse_sckl.c - EXACT COPY with minimal modifications
int parse_ott(FILE *in, struct ott_info_t *ott_info)
{
    unsigned char buffer[OTT_BUFFER_SIZE];
    int ptr, ch;

    memset(ott_info, 0, sizeof(struct ott_info_t));
    memset(buffer, 0, sizeof(buffer));

    for (ptr = 0; ptr < (int)sizeof(buffer); ptr++)
    {
        ch = getc(in);
        if (ch == EOF) break;
        buffer[ptr] = ch;
    }

    parse_ringtone(buffer, ptr, ott_info);

    return 0;
}

// Frequency table from ringtonetools WAV generator (EXACT COPY)
static double tone_freqs[13] = {
    0, 261.625, 277.175, 293.675, 311.125, 329.625, 349.225,
    370, 392, 415.3, 440, 466.15, 493.883
};

// конвертируем тон OTT + октаву в частоту (Hz)
float ott_tone_to_frequency(int tone, int scale) {
    if (tone < 0 || tone > 12) return 0.0f;
    if (tone == 0) return 0.0f;

    // Formula from ringtonetools: freq * (1 << scale)
    return (float)(tone_freqs[tone] * (1 << scale));
}

// конвертируем длину OTT + BPM в длительность в секундах
float ott_length_to_duration(int length, int bpm) {
    if (bpm <= 0) bpm = 120;
    if (length < 0 || length > 7) length = 2;

    float beats_per_minute = (float)bpm;
    float seconds_per_beat = 60.0f / beats_per_minute;
    float note_fraction = 4.0f / (float)(1 << length);

    return seconds_per_beat * note_fraction;
}

// Initialize OTT player
void ott_player_init(struct ott_player_t *player, struct ott_info_t *ott_info) {
    init_wavetable();

    player->ott_info = ott_info;
    player->current_note = 0;
    player->note_time = 0.0f;
    player->note_duration = 0.0f;
    player->frequency = 0.0f;
    player->phase = 0;
    player->phase_inc = 0;
    player->env_q15 = 0;
    player->is_playing = 0;
    player->sample_rate = AUDIO_SR;
}

// Start playing OTT
void ott_player_start(struct ott_player_t *player) {
    player->current_note = 0;
    player->note_time = 0.0f;
    player->phase = 0;
    player->phase_inc = 0;

    if (player->ott_info->note_count > 0) {
        struct ott_note_t *note = &player->ott_info->notes[0];
        player->frequency = ott_tone_to_frequency(note->tone, note->scale);
        player->note_duration = ott_length_to_duration(note->length, note->bpm);
        player->phase_inc = frequency_to_phase_inc(player->frequency, player->sample_rate);
    }

    player->is_playing = 1;
}

// Stop playing OTT
void ott_player_stop(struct ott_player_t *player) {
    player->is_playing = 0;
}

// Генерация сэмпла от одного плеера - с огибающей для устранения щелчков
static short generate_player_sample(struct ott_player_t *player, float sample_length) {
    if (!player || !player->ott_info) return 0;

    // Планирование нот - только когда плеер активен
    if (player->is_playing) {
        if (player->note_time >= player->note_duration) {
            player->current_note++;
            player->note_time = 0.0f;

            if (player->current_note >= player->ott_info->note_count) {
                if (player->ott_info->loop) {
                    player->current_note = 0;
                } else {
                    player->is_playing = 0; // перейдём в релиз
                }
            }

            if (player->is_playing) {
                struct ott_note_t *note = &player->ott_info->notes[player->current_note];
                player->frequency     = ott_tone_to_frequency(note->tone, note->scale);
                player->note_duration = ott_length_to_duration(note->length, note->bpm);
                player->phase_inc     = frequency_to_phase_inc(player->frequency, player->sample_rate);
                // НЕ сбрасываем фазу - плавный переход частоты
                // НЕ сбрасываем env_q15 - продолжаем с текущего уровня
            }
        }
    }

    // Осциллятор работает, если либо играем ноту, либо ещё не выдохся релиз
    const int osc_on = (player->is_playing && player->phase_inc) || (player->env_q15 > 0);

    short s = 0;
    if (osc_on && player->phase_inc) {
        uint32_t table_index = (player->phase >> (PHASE_BITS - 10)) & (WAVETABLE_SIZE - 1);
        s = g_sine_table[table_index];
        player->phase += player->phase_inc;
    }

    // Огибающая: атака при проигрывании, релиз - иначе
    if (player->is_playing && player->phase_inc) {
        player->env_q15 += ((32767 - player->env_q15) * ATT_Q15) >> 15;
    } else {
        player->env_q15 -= (player->env_q15 * REL_Q15) >> 15;
    }

    // Применить огибающую
    s = (short)(((int)s * (int)player->env_q15) >> 15);

    // Время ноты тикает только когда играем
    if (player->is_playing) {
        player->note_time += sample_length;
    }
    return s;
}

// Рендерит один моно-сэмпл для аудио-коллбэка
int32_t ott_render_next_sample(struct ott_player_t *player) {
    const float sample_length = 1.0f / (float)AUDIO_SR;
    return (int32_t)generate_player_sample(player, sample_length);
}
