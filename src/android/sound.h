// sound.h - Android-адаптер звука.
//
// Подменяет PSP-версию src/sound.h. Высокоуровневый API тот же,
// OTT-структуры перенесены в sound_ott.h.

#ifndef SOUND_ANDROID_H
#define SOUND_ANDROID_H

#include "sound_ott.h"

#ifdef __cplusplus
extern "C" {
#endif

// Высокоуровневый API для игры
int  sound_init(void);
void sound_shutdown(void);
void sound_play_hoop(void);
void sound_play_pickup(void);
void sound_play_pop(void);
void sound_set_volume(int volume);  // 0x0000 = тишина, 0x8000 = максимум

#ifdef __cplusplus
}
#endif

#endif
