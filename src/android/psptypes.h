// psptypes.h - Android-совместимые базовые типы.
//
// Подменяет PSP-заголовок <psptypes.h> в Android-сборке.
// Определяет u32/u16/u8 и ScePspFVector, которые используются
// в level.h и tile_table.h.

#ifndef PSPTYPES_ANDROID_H
#define PSPTYPES_ANDROID_H

#include <stdint.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t   s8;
typedef int16_t  s16;
typedef int32_t  s32;

#endif
