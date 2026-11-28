// input_android.c - Ввод на Android: экранные кнопки + физическая клавиатура.
//
// Состояние кнопок полностью повторяет модель PSP-версии (pressed/held/
// released + edge-накопители), поэтому игровая логика не меняется.
// Java вызывает input_set_virtual_button() при нажатии экранных кнопок
// и input_set_key() при событиях клавиатуры.

#include "platform.h"

#include <string.h>
#include <stdlib.h>

static unsigned int s_buttons = 0;
static unsigned int s_prev_buttons = 0;
static unsigned int s_pressed_frame = 0;
static unsigned int s_released_frame = 0;
static unsigned int s_pressed_accum = 0;
static unsigned int s_released_accum = 0;
static unsigned int s_lock_mask = 0;

void input_init(void) {
    s_buttons = 0;
    s_prev_buttons = 0;
    s_pressed_frame = 0;
    s_released_frame = 0;
    s_pressed_accum = 0;
    s_released_accum = 0;
    s_lock_mask = 0;
}

// Вызывается из JNI в начале каждого кадра.
void input_update(void) {
    unsigned int pressed  = s_buttons & ~s_prev_buttons;
    unsigned int released = ~s_buttons & s_prev_buttons;

    s_pressed_frame = pressed;
    s_released_frame = released;
    s_pressed_accum |= pressed;
    s_released_accum |= released;
    s_prev_buttons = s_buttons;

    // Разблокируем удержание, когда кнопку отпустили
    s_lock_mask &= ~released;
}

bool input_pressed(unsigned int button) {
    return (s_pressed_frame & button & ~s_lock_mask) != 0;
}

bool input_held(unsigned int button) {
    return (s_buttons & button & ~s_lock_mask) != 0;
}

bool input_released(unsigned int button) {
    return (s_released_frame & button) != 0;
}

bool input_consume_pressed(unsigned int button) {
    unsigned int masked = s_pressed_accum & ~s_lock_mask;
    if (masked & button) {
        s_pressed_accum &= ~button;
        return true;
    }
    return false;
}

bool input_consume_released(unsigned int button) {
    if (s_released_accum & button) {
        s_released_accum &= ~button;
        return true;
    }
    return false;
}

void input_reset_edges(void) {
    s_pressed_accum = 0;
    s_released_accum = 0;
    s_pressed_frame = 0;
    s_released_frame = 0;
    s_prev_buttons = s_buttons;
}

void input_lock_held(void) {
    s_lock_mask |= s_buttons;
}

// ------------------------------------------------------------------
// Ввод с экрана / клавиатуры
// ------------------------------------------------------------------

// mask - битовая маска кнопки, down - нажата или отпущена
void input_set_virtual_button(unsigned int mask, bool down) {
    if (down) {
        s_buttons |= mask;
    } else {
        s_buttons &= ~mask;
    }
}
