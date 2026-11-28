// pspctrl.h - Android-совместимые маски кнопок.
//
// Подменяет PSP-заголовок <pspctrl.h> в Android-сборке.
// Значения масок совпадают с PSP_CTRL_* по смыслу (битовые позиции),
// поэтому код, написанный под PSP, работает без изменений.
//
// Реальные маски определены в platform.h (BTN_*).

#ifndef PSPCTRL_ANDROID_H
#define PSPCTRL_ANDROID_H

#include "platform.h"

#define PSP_CTRL_SELECT      BTN_SELECT
#define PSP_CTRL_START       BTN_START
#define PSP_CTRL_UP          BTN_UP
#define PSP_CTRL_DOWN        BTN_DOWN
#define PSP_CTRL_LEFT        BTN_LEFT
#define PSP_CTRL_RIGHT       BTN_RIGHT
#define PSP_CTRL_CIRCLE      BTN_CIRCLE
#define PSP_CTRL_CROSS       BTN_CROSS
#define PSP_CTRL_SQUARE      BTN_SQUARE
#define PSP_CTRL_TRIANGLE    BTN_TRIANGLE
#define PSP_CTRL_LTRIGGER    BTN_LTRIGGER
#define PSP_CTRL_RTRIGGER    BTN_RTRIGGER

#define PSP_CTRL_MODE_DIGITAL 0
#define PSP_CTRL_MODE_ANALOG  1

#endif
