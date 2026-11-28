cmake_minimum_required(VERSION 3.22.1)
project(bouncezero C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# Расположение исходников
#
#   ../../../src/*.c        - игровая логика, портированная с PSP
#   ./*.c                  - платформенный слой Android
#
# Игровые модули из ../../../src компилируются без PSP-заголовков:
# их PSP-специфичные зависимости вынесены в адаптеры ниже.
# ---------------------------------------------------------------------------

set(GAME_SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../src)
set(PLATFORM_SRC ${CMAKE_CURRENT_SOURCE_DIR})

# Каталог с Android-адаптерами заголовков.
# Эти заголовки подменяют PSP-версии (graphics.h, input.h, png.h, sound.h,
# pspctrl.h) и дают игровой логике тот же API, что и на PSP.
set(ANDROID_SHIM_DIR ${GAME_SRC_DIR}/android)

add_library(bouncezero SHARED
    # --- Платформенный слой Android ---
    ${PLATFORM_SRC}/main_android.c
    ${PLATFORM_SRC}/jni_bridge.c
    ${PLATFORM_SRC}/graphics_android.c
    ${PLATFORM_SRC}/png_android.c
    ${PLATFORM_SRC}/cbmf_gl.c
    ${PLATFORM_SRC}/input_android.c
    ${PLATFORM_SRC}/sound_android.c
    ${PLATFORM_SRC}/sound_ott.c
    ${PLATFORM_SRC}/save_android.c
    ${PLATFORM_SRC}/local_android.c
    ${PLATFORM_SRC}/android_assets.c
    ${PLATFORM_SRC}/android_shims.c

    # --- Общая игровая логика (портированная из PSP) ---
    ${GAME_SRC_DIR}/game.c
    ${GAME_SRC_DIR}/physics.c
    ${GAME_SRC_DIR}/level.c
    ${GAME_SRC_DIR}/menu.c
    ${GAME_SRC_DIR}/splash.c
    ${GAME_SRC_DIR}/tile_table.c
    ${GAME_SRC_DIR}/cbmf.c
    ${GAME_SRC_DIR}/local_extra.c
)

# Каталог Android-адаптеров заголовков идёт ПЕРВЫМ - он перекрывает
# PSP-версии graphics.h/input.h/png.h/sound.h/pspctrl.h
target_include_directories(bouncezero PRIVATE
    ${PLATFORM_SRC}
    ${ANDROID_SHIM_DIR}
    ${GAME_SRC_DIR}
)

target_compile_options(bouncezero PRIVATE
    -O2
    -ffast-math
    -fvisibility=hidden
    -Wall
    -Wno-unused-parameter
    -DANDROID
    -DBOUNCE_ANDROID=1
)

# ---- Линковка ----
# find_library в NDK toolchain ищет по sysroot, но aaudio/gl требуют
# явных путей - указываем их напрямую.
target_link_libraries(bouncezero
    log
    aaudio
    android
    GLESv2
    m
)
