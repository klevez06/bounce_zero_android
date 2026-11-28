/* stb_image.c - отдельная единица компиляции для stb_image.
 *
 * Нужна для хост-тестхарнесса: на Android stb_image включается
 * непосредственно в png_android.c (STB_IMAGE_IMPLEMENTATION).
 *
 * Здесь реализация собрана без STBI_NO_STDIO, чтобы можно было
 * читать PNG обычным fopen.
 */

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_THREAD_LOCALS
#include "stb_image.h"
