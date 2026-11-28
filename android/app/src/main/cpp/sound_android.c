// sound_android.c - Звук на Android через AAudio.
//
// Оригинальный OTT-парсер и синтезатор нот из PSP-версии переиспользуются
// без изменений; меняется только "железо" воспроизведения: вместо
// pspAudioSetChannelCallback используется AAudioStream с callback-ом.

#include "platform.h"
#include "sound_ott.h"

#include <aaudio/AAudio.h>
#include <android/log.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define AUDIO_SAMPLE_RATE 44100
#define AUDIO_CHANNEL_COUNT 1

// Открытие файла из assets (реализовано в android_assets.c)
extern FILE* platform_fopen_assets(const char* path, const char* mode);

// Плееры (по одному на звук)
#define NUM_PLAYERS 3
#define PLAYER_HOOP   0
#define PLAYER_PICKUP 1
#define PLAYER_POP    2

static AAudioStream* s_stream = NULL;


static struct ott_info_t s_ott_hoop;
static struct ott_info_t s_ott_pickup;
static struct ott_info_t s_ott_pop;

static struct ott_player_t s_players[NUM_PLAYERS];
static bool s_players_active[NUM_PLAYERS];

static int s_volume = 0x6000; // ~75%

// Коллбэк AAudio: смешивает все активные плееры
static int32_t audio_data_callback(AAudioStream* stream, void* userdata,
                                    void* audio_data, int32_t num_frames) {
    (void)stream;
    (void)userdata;

    int16_t* out = (int16_t*)audio_data;

    for (int32_t i = 0; i < num_frames; i++) {
        int32_t mix = 0;

        for (int p = 0; p < NUM_PLAYERS; p++) {
            if (!s_players_active[p]) continue;
            mix += ott_render_next_sample(&s_players[p]);
        }

        // Ограничиваем и применяем громкость
        if (mix > 32767) mix = 32767;
        if (mix < -32768) mix = -32768;

        out[i] = (int16_t)((mix * s_volume) >> 15);
    }

    return num_frames;
}

static void audio_error_callback(AAudioStream* stream, void* userdata,
                                 aaudio_result_t error) {
    (void)stream; (void)userdata;
    __android_log_print(ANDROID_LOG_ERROR, "bounce",
                        "AAudio error: %d", (int)error);
    s_players_active[0] = s_players_active[1] = s_players_active[2] = false;
}

// Загрузка OTT-файла из assets
static int load_ott(const char* path, struct ott_info_t* info) {
    FILE* f = platform_fopen_assets(path, "rb");
    if (!f) {
        __android_log_print(ANDROID_LOG_ERROR, "bounce",
                            "sound: cannot open %s", path);
        return -1;
    }

    int rc = parse_ott(f, info);
    fclose(f);
    return rc;
}

int sound_init(void) {
    // Загружаем звуки
    if (load_ott("sounds/up.ott", &s_ott_hoop) < 0) return -1;
    if (load_ott("sounds/pickup.ott", &s_ott_pickup) < 0) return -1;
    if (load_ott("sounds/pop.ott", &s_ott_pop) < 0) return -1;

    // Создаём AAudioStream
    AAudioStreamBuilder* builder = NULL;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK) {
        __android_log_print(ANDROID_LOG_ERROR, "bounce",
                            "sound: cannot create stream builder");
        return -1;
    }

    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setSampleRate(builder, AUDIO_SAMPLE_RATE);
    AAudioStreamBuilder_setChannelCount(builder, AUDIO_CHANNEL_COUNT);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setDataCallback(builder, audio_data_callback, NULL);
    AAudioStreamBuilder_setErrorCallback(builder, audio_error_callback, NULL);

    aaudio_result_t res = AAudioStreamBuilder_openStream(builder, &s_stream);
    AAudioStreamBuilder_delete(builder);

    if (res != AAUDIO_OK || !s_stream) {
        __android_log_print(ANDROID_LOG_ERROR, "bounce",
                            "sound: openStream failed: %d", (int)res);
        s_stream = NULL;
        return -1;
    }

    // Инициализируем плееры
    ott_player_init(&s_players[PLAYER_HOOP], &s_ott_hoop);
    ott_player_init(&s_players[PLAYER_PICKUP], &s_ott_pickup);
    ott_player_init(&s_players[PLAYER_POP], &s_ott_pop);
    memset(s_players_active, 0, sizeof(s_players_active));

    if (AAudioStream_requestStart(s_stream) != AAUDIO_OK) {
        __android_log_print(ANDROID_LOG_ERROR, "bounce",
                            "sound: requestStart failed");
        AAudioStream_close(s_stream);
        s_stream = NULL;
        return -1;
    }

    return 0;
}

void sound_shutdown(void) {
    if (s_stream) {
        AAudioStream_requestStop(s_stream);
        AAudioStream_close(s_stream);
        s_stream = NULL;
    }
}

// Проигрывает звук, останавливая предыдущий того же типа
static void play_player(int idx) {
    if (!s_stream) return;

    if (s_players_active[idx]) {
        ott_player_stop(&s_players[idx]);
    }
    ott_player_start(&s_players[idx]);
    s_players_active[idx] = true;
}

void sound_play_hoop(void)   { play_player(PLAYER_HOOP); }
void sound_play_pickup(void) { play_player(PLAYER_PICKUP); }
void sound_play_pop(void)    { play_player(PLAYER_POP); }

void sound_set_volume(int volume) {
    if (volume < 0) volume = 0;
    if (volume > 0x8000) volume = 0x8000;
    s_volume = volume;
}
