// input.h - Android-адаптер ввода.
//
// Подменяет PSP-версию src/input.h. API идентичен, маски кнопок
// определены в platform.h и совпадают по смыслу с PSP_CTRL_*.

#ifndef INPUT_ANDROID_H
#define INPUT_ANDROID_H

#include "platform.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void input_init(void);
void input_update(void);

bool input_pressed(unsigned int button);
bool input_held(unsigned int button);
bool input_released(unsigned int button);
bool input_consume_pressed(unsigned int button);
bool input_consume_released(unsigned int button);

void input_reset_edges(void);
void input_lock_held(void);

#ifdef __cplusplus
}
#endif

#endif
