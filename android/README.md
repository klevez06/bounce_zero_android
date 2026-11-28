# Bounce Zero — нативный Android порт

Полностью нативный порт PSP-игры [Bounce Zero](https://github.com/amdray/bounce_zero).
Никаких webview, обёрток и игровых движков — вся игра написана на C и
выполняется нативным кодом через OpenGL ES 2.0.

* **Язык игровой логики:** C (исходники PSP переиспользуются как есть)
* **Графика:** OpenGL ES 2.0 (шейдеры + спрайт-батчинг + offscreen FBO)
* **Звук:** AAudio (FMOD-подобный плеер `sound_ott.c` перенесён на AAudio)
* **Ввод:** мультитач `GamepadView` в стиле оригинала + физическая клавиатура/геймпад
* **Сборка:** Gradle + CMake + Android NDK r26b

---

## Готовый APK

Готовая сборка выложена в релиз GitHub:

**[BounceZero-Android-v1.2.apk](https://github.com/klevez06/bounce_zero_android/releases/download/android-v1.2/BounceZero-Android-v1.2.apk)**

Контрольная сумма (`.sha256` прилагается к релизу):

```
ef08562ea5a2ea36b2fd3c091fcb16eebd64e125276e8e5abc25d44e3d3a5187  BounceZero-Android-v1.2.apk
```

Это debug-сборка — при установке нужно разрешить «Установку неизвестных
приложений» для источника APK.

---

## Сборка

```bash
export JAVA_HOME=/path/to/jdk-17
export ANDROID_HOME=/path/to/android-sdk
cd android
./gradlew assembleDebug
```

Готовый APK: `android/app/build/outputs/apk/debug/app-debug.apk`

APK содержит нативные библиотеки для четырёх ABI:
`arm64-v8a`, `armeabi-v7a`, `x86`, `x86_64`.

| Параметр | Значение |
|---|---|
| `minSdk` | 26 (Android 8.0) |
| `targetSdk` / `compileSdk` | 34 (Android 14) |
| NDK | 26.1.10909125 |
| Gradle | 8.7 |

---

## Архитектура

```
GameActivity  ──►  BounceSurfaceView (GLSurfaceView)
                          │
                          ▼  GL-поток (владеет EGL-контекстом)
                   BounceRenderer
                          │  onSurfaceCreated → nativeSurfaceCreated()
                          │  onSurfaceChanged → nativeSurfaceChanged()
                          │  onDrawFrame      → nativeRenderFrame()
                          ▼
                   jni_bridge.c → main_android.c → src/*.c
```

### Игровой цикл в GL-потоке

Изначально цикл крутился в отдельном потоке, что давало гонку за
GL-ресурсы: `onSurfaceCreated` вызывался в потоке `GLSurfaceView`,
а игровой цикл — в другом. Исправлено: **весь** цикл (обновление
физики + рендер) выполняется в `onDrawFrame`, то есть в потоке,
которому принадлежит GL-контекст.

`main_android.c` предоставляет три точки входа:

| Функция | Когда вызывается |
|---|---|
| `android_surface_created()` | создание/пересоздание GL-контекста → инициализация ресурсов |
| `android_surface_changed(w, h)` | поворот экрана или изменение размера поверхности |
| `android_render_frame()` | каждый кадр → фиксированный тик физики + рендер |

### Тик физики

Полностью повторяет оригинальную PSP-логику (`src/main.c`):

* Игровые состояния — **фиксированный тик 30 мс** (~33.33 Гц)
* Меню и интерфейс — **переменный тик** (каждый кадр)
* При смене состояния аккумулятор таймера сбрасывается (как `stop()`/`start()`
  в оригинальном `TileCanvas`)

### Координаты текстур (важно)

Игровой код задаёт UV спрайтов **в пикселях атласа** (например, тайл
12×12 в атласе 48×72 — это UV от 12 до 24). Это тот же формат, что и на
PSP, и хост-тест использует его же.

GL, в отличие от PSP, ожидает нормализованные UV в диапазоне 0..1.
Поэтому:

* **Спрайты** (`gfx_batch_sprite`) — UV нормализуются в шейдере по
  размеру привязанной текстуры (`u_texture_size` + `u_uv_normalized = 0`).
  Размер текстуры отслеживается в `gfx_bind_texture()`.
* **Блит FBO на экран** (`gfx_end_frame`) — UV уже 0..1
  (`u_uv_normalized = 1`).
* **Глифы шрифта** (`cbmf_gl.c`) — UV уже нормированы делением на
  размер текстуры глифа (`u_uv_normalized = 1`).

Кроме того, текстура шрифта **одноканальная** (`GL_LUMINANCE`): маска
глифа лежит в красном канале, а альфа всегда равна 1. Поэтому шейдер
работает с ней в отдельном режиме `u_mask_mode = 1` — берёт маску из
`.r` и красит ею цвет текста. Для обычных RGBA-спрайтов
`u_mask_mode = 0`.

Если забыть про нормализацию, `GL_CLAMP_TO_EDGE` обрежет все UV больше 1
до края атласа, и все спрайты рисуются одним растянутым пикселем.
Если забыть про `u_mask_mode`, текст отобразится некорректно.
Это проверяется тестами `tools/host_test/gl_uv_test.c` и
`tools/host_test/font_mask_test.c`.

---

## Полноэкранный режим и адаптация к разрешению

Игра полностью нативная и сама подстраивается под экран телефона.

### Immersive fullscreen

* `FLAG_FULLSCREEN` + `WindowInsetsController.hide(systemBars())`
* `BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE` (API 30+)
* Fallback на `SYSTEM_UI_FLAG_IMMERSIVE_STICKY` для API < 30
* `FLAG_KEEP_SCREEN_ON` — экран не гаснет во время игры
* Повторное применение в `onWindowFocusChanged`

### Виртуальный экран вместо кропа

Чтобы не было чёрных полос **и** не ломалась геометрия уровней,
используется не «cover» с обрезкой, а **расширение виртуального экрана**
под соотношение сторон дисплея:

```
виртуальная_высота = SCREEN_HEIGHT                       (база 272)
виртуальная_ширина = SCREEN_HEIGHT * (ширина_экрана / высота_экрана)
```

Например, на экране 1080×2400 виртуальный экран становится
480×1067 — игра занимает весь экран, а по бокам/сверху открывается
дополнительное игровое поле вместо чёрных полос.

* `graphics_android.c` пересчитывает `g_virtual_width` / `g_virtual_height`
* FBO пересоздаётся под новый виртуальный размер
* Используется **один** коэффициент масштаба для обеих осей — нет искажений
* `gfx_get_visible_area()` отдаёт весь виртуальный экран
* `src/game.c` использует видимые размеры для расчёта камеры

Результат: портрет — поле центрируется, HUD закрепляется снизу;
ландшафт — видно больше уровня по горизонтали.

### Поворот экрана

`onSurfaceChanged` → `android_surface_changed()` → `gfx_set_surface_size()`.
FBO пересоздаётся под новый виртуальный размер, камера сбрасывается
через `game_reset_camera()`.

---

## Экранное управление

`GamepadView` — полупрозрачный оверлей в стиле оригинальной PSP-игры,
реализованный как `View` с мультитачем (несколько пальцев одновременно).

| Элемент | Кнопка PSP |
|---|---|
| D-Pad (4 направления) | `BTN_UP/DOWN/LEFT/RIGHT` |
| Кнопка действия | `BTN_CROSS` |
| Start | `BTN_START` |

Поддерживается одновременное удержание нескольких кнопок.
Физическая клавиатура и геймпад Android тоже работают
(маппинг `KeyEvent` → PSP-маски в `BounceNative.keyEventToMask`).

---

## Структура проекта

```
android/
├── app/
│   ├── build.gradle                 конфигурация модуля (SDK, NDK, ABI)
│   └── src/main/
│       ├── AndroidManifest.xml
│       ├── assets/                  оригинальные уровни, звуки, иконки, шрифты, языки
│       ├── cpp/
│       │   ├── main_android.c       жизненный цикл и игровой цикл
│       │   ├── jni_bridge.c         мост Java <-> C
│       │   ├── graphics_android.c   GLES2-рендерер, FBO, виртуальный экран
│       │   ├── android_shims.c      PSP-совместимые обёртки графики
│       │   ├── cbmf_gl.c/.h         GLES-бэкенд шрифта CBMF
│       │   ├── input_android.c      ввод (маски кнопок)
│       │   ├── sound_android.c      аудио на AAudio
│       │   ├── save_android.c       сохранения
│       │   ├── local_android.c      локализация
│       │   ├── png_android.c        загрузка текстур
│       │   └── platform.h           общий нативный API
│       └── java/ua/klevez/bouncezero/
│           ├── GameActivity.java    immersive Activity, жизненный цикл
│           ├── BounceRenderer.java  GL-рендерер (вызовы в GL-потоке)
│           ├── BounceNative.java    JNI-объявления, маппинг клавиш
│           └── GamepadView.java     экранные кнопки (мультитач)
└── ...
src/                                оригинальные PSP-исходники (переиспользуются)
src/android/                        Android-адаптеры заголовков PSP
tools/host_test/                    нативный хост-тест (без Android)
```

### Переиспользованные оригинальные модули

`src/game.c`, `src/level.c`, `src/player.c`, `src/enemy.c`, `src/rings.c`,
`src/gem.c`, `src/menu.c`, `src/font.c`, `src/local.c`, `src/sound_ott.c`,
`src/input.c` и другие — компилируются как есть, изменения минимальны.

---

## Хост-тест (без Android)

Позволяет проверить игровую логику и рендер на обычной машине:

```bash
export PATH=/path/to/android-sdk/cmake/3.22.1/bin:$PATH
cd tools/host_test
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4

./build/host_test ../../android/app/src/main/assets 1080 2400 out.ppm
```

Хост-тест загружает уровень, прогоняет 300 тиков физики, проверяет
сбор кольца и сохраняет кадр в PPM.

Проверенные разрешения: 480×272, 1080×2400, 1080×1920,
1440×3120, 720×1600, 2400×1080.

Отдельно есть тест нормализации UV в GL-шейдере:

```bash
./build/gl_uv_test ../../android/app/src/main/assets
```

Он повторяет вычисления шейдера на настоящем атласе тайлов и
проверяет, что каждый тайл сэмплится из своей ячейки (а также что
старый вариант без нормализации давал бы неверный пиксель).

Есть и тест маски шрифта:

```bash
./build/font_mask_test ../../android/app/src/main/assets
```

Он проверяет, что маска глифа CBMF неоднородна (буква не сплошной
блок) и что режим маски шейдера даёт правильную альфу.

---

## Лицензия

Код оригинальной игры распространяется на условиях оригинальной лицензии
(см. `LICENSE` в корне репозитория). Android-порт — производная работа,
использующая тот же стиль лицензирования.
