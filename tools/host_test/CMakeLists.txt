cmake_minimum_required(VERSION 3.16)
project(bounce_host_test C)

set(CMAKE_C_STANDARD 11)

# Каталог с игровыми исходниками (общими с Android-портом)
get_filename_component(REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
set(GAME_SRC_DIR ${REPO_ROOT}/src)
set(PLATFORM_SRC ${REPO_ROOT}/android/app/src/main/cpp)

add_executable(host_test
    ${CMAKE_CURRENT_SOURCE_DIR}/host_test.c
    ${CMAKE_CURRENT_SOURCE_DIR}/host_png.c

    # Общая игровая логика
    ${GAME_SRC_DIR}/game.c
    ${GAME_SRC_DIR}/physics.c
    ${GAME_SRC_DIR}/level.c
    ${GAME_SRC_DIR}/menu.c
    ${GAME_SRC_DIR}/splash.c
    ${GAME_SRC_DIR}/tile_table.c
    ${GAME_SRC_DIR}/cbmf.c
    ${GAME_SRC_DIR}/local_extra.c
)

target_include_directories(host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${GAME_SRC_DIR}/android
    ${GAME_SRC_DIR}
    ${PLATFORM_SRC}
)

target_compile_definitions(host_test PRIVATE
    BOUNCE_ANDROID=1
    HOST_TEST=1
)

target_compile_options(host_test PRIVATE
    -O1 -g -Wall -Wno-unused-parameter -Wno-unused-function
)

target_link_libraries(host_test m)

# Нужны stb_image (загрузка атласа тайлов)

# ------------------------------------------------------------------
# Тест нормализации UV в GL-шейдере
#
# Проверяет, что UV спрайтов (в пикселях атласа) корректно
# нормализуются перед сэмплированием в текстуру. Это ловит баг,
# при котором шейдер передавал в texture2D() пиксельные UV без
# нормализации - тогда GL_CLAMP_TO_EDGE отдавал крайний пиксель
# атласа и все спрайты выглядели как один растянутый квадрат.
# ------------------------------------------------------------------
add_executable(gl_uv_test
    ${CMAKE_CURRENT_SOURCE_DIR}/gl_uv_test.c
    ${PLATFORM_SRC}/stb_image.c
)

target_include_directories(gl_uv_test PRIVATE
    ${CURRENT_SOURCE_DIR}
    ${PLATFORM_SRC}
)

target_compile_options(gl_uv_test PRIVATE
    -O1 -g -Wall -Wno-unused-parameter -Wno-unused-function
)

target_link_libraries(gl_uv_test m)

# ------------------------------------------------------------------
# Тест растровой маски шрифта CBMF
#
# Проверяет, что маска глифа неоднородна и что шейдер в режиме маски
# (u_mask_mode) берёт альфу из канала .r, а не из .a - у одноканальной
# текстуры GL_LUMINANCE альфа всегда равна 1.
# ------------------------------------------------------------------
add_executable(font_mask_test
    ${CMAKE_CURRENT_SOURCE_DIR}/font_mask_test.c
    ${GAME_SRC_DIR}/cbmf.c
)

target_include_directories(font_mask_test PRIVATE
    ${CURRENT_SOURCE_DIR}
    ${GAME_SRC_DIR}
)

target_compile_options(font_mask_test PRIVATE
    -O1 -g -Wall -Wno-unused-parameter -Wno-unused-function
)

target_link_libraries(font_mask_test m)


