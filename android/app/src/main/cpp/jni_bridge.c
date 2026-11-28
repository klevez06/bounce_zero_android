// jni_bridge.c - Мост между Java и нативным кодом игры.
//
// Здесь и только здесь живут вызовы JNI. Нативный код игры (main_android.c
// и модули) полностью независим от Java.

#include <jni.h>
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <android/log.h>

#include <string.h>

// API из main_android.c
int  android_start_game(void);
void android_stop_game(void);
void android_pause_game(void);
void android_resume_game(void);
void android_surface_created(void);
void android_surface_changed(int w, int h);
void android_render_frame(void);
void android_set_button(unsigned int mask, int down);
void android_handle_key(int keycode, int action);
void android_set_files_dir(const char* path);
void android_set_language(const char* lang);

// Из android_assets.c
void assets_set_manager(AAssetManager* mgr);
void assets_set_jvm(JavaVM* vm);

// Маски виртуальных кнопок (совпадают с platform.h)
#define BTN_SELECT   0x0001
#define BTN_START    0x0002
#define BTN_UP       0x0010
#define BTN_DOWN     0x0020
#define BTN_LEFT     0x0040
#define BTN_RIGHT    0x0080
#define BTN_CIRCLE   0x0100
#define BTN_CROSS    0x0200
#define BTN_SQUARE   0x0400
#define BTN_TRIANGLE 0x0800
#define BTN_LTRIGGER 0x1000
#define BTN_RTRIGGER 0x2000

static JavaVM* s_jvm = NULL;
static AAssetManager* s_asset_manager = NULL;

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)reserved;
    s_jvm = vm;
    assets_set_jvm(vm);
    return JNI_VERSION_1_6;
}

// ------------------------------------------------------------------
// Java -> native
// ------------------------------------------------------------------

JNIEXPORT void JNICALL
Java_ua_klevez_bouncezero_BounceNative_nativeSetAssetManager(JNIEnv* env, jobject thiz,
                                                               jobject assetManager) {
    (void)thiz;
    s_asset_manager = AAssetManager_fromJava(env, assetManager);
    assets_set_manager(s_asset_manager);
}

JNIEXPORT void JNICALL
Java_ua_klevez_bouncezero_BounceNative_nativeStart(JNIEnv* env, jobject thiz) {
    (void)env; (void)thiz;
    android_start_game();
}

JNIEXPORT void JNICALL
Java_ua_klevez_bouncezero_BounceNative_nativeStop(JNIEnv* env, jobject thiz) {
    (void)env; (void)thiz;
    android_stop_game();
}

JNIEXPORT void JNICALL
Java_ua_klevez_bouncezero_BounceNative_nativePause(JNIEnv* env, jobject thiz) {
    (void)env; (void)thiz;
    android_pause_game();
}

JNIEXPORT void JNICALL
Java_ua_klevez_bouncezero_BounceNative_nativeResume(JNIEnv* env, jobject thiz) {
    (void)env; (void)thiz;
    android_resume_game();
}

JNIEXPORT void JNICALL
Java_ua_klevez_bouncezero_BounceNative_nativeSurfaceCreated(JNIEnv* env, jobject thiz) {
    (void)env; (void)thiz;
    android_surface_created();
}

JNIEXPORT void JNICALL
Java_ua_klevez_bouncezero_BounceNative_nativeSurfaceChanged(JNIEnv* env, jobject thiz,
                                                              jint width, jint height) {
    (void)env; (void)thiz;
    android_surface_changed((int)width, (int)height);
}

// Вызывается из onDrawFrame - выполняет обновление и рендер кадра
JNIEXPORT void JNICALL
Java_ua_klevez_bouncezero_BounceNative_nativeRenderFrame(JNIEnv* env, jobject thiz) {
    (void)env; (void)thiz;
    android_render_frame();
}

JNIEXPORT void JNICALL
Java_ua_klevez_bouncezero_BounceNative_nativeSetButton(JNIEnv* env, jobject thiz,
                                                         jint mask, jboolean down) {
    (void)env; (void)thiz;
    android_set_button((unsigned int)mask, down == JNI_TRUE ? 1 : 0);
}

JNIEXPORT void JNICALL
Java_ua_klevez_bouncezero_BounceNative_nativeHandleKey(JNIEnv* env, jobject thiz,
                                                        jint keycode, jint action) {
    (void)env; (void)thiz;
    android_handle_key((int)keycode, (int)action);
}

JNIEXPORT void JNICALL
Java_ua_klevez_bouncezero_BounceNative_nativeSetFilesDir(JNIEnv* env, jobject thiz,
                                                          jstring path) {
    (void)env;
    const char* chars = (*env)->GetStringUTFChars(env, path, NULL);
    if (chars) {
        android_set_files_dir(chars);
        (*env)->ReleaseStringUTFChars(env, path, chars);
    }
    (void)thiz;
}

JNIEXPORT void JNICALL
Java_ua_klevez_bouncezero_BounceNative_nativeSetLanguage(JNIEnv* env, jobject thiz,
                                                         jstring lang) {
    (void)env;
    const char* chars = (*env)->GetStringUTFChars(env, lang, NULL);
    if (chars) {
        android_set_language(chars);
        (*env)->ReleaseStringUTFChars(env, lang, chars);
    }
    (void)thiz;
}
