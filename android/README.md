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

**[BounceZero-Android-v1.0.apk](https://github.com/klevez06/bounce_zero_android/releases/download/android-v1.0/BounceZero-Android-v1.0.apk)**

Контрольная сумма (`.sha256` прилагается к релизу):

```
e26a32bb03876f1a2cbdc0c5c7d933914afdd4fdd86450a249def42aaf0b0f16  BounceZero-Android-v1.0.apk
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

---

## Лицензия

Код оригинальной игры распространяется на условиях оригинальной лицензии
(см. `LICENSE` в корне репозитория). Android-порт — производная работа,
использующая тот же стиль лицензирования.
