package ua.klevez.bouncezero;

import android.content.Context;
import android.content.res.AssetManager;
import android.view.KeyEvent;

/**
 * Обёртка над нативным игровым движком.
 * Загружает libbouncezero.so и проксирует вызовы в C-код игры.
 */
public final class BounceNative {

    static {
        System.loadLibrary("bouncezero");
    }

    // Маски виртуальных кнопок - совпадают с platform.h
    public static final int BTN_SELECT   = 0x0001;
    public static final int BTN_START    = 0x0002;
    public static final int BTN_UP       = 0x0010;
    public static final int BTN_DOWN     = 0x0020;
    public static final int BTN_LEFT     = 0x0040;
    public static final int BTN_RIGHT    = 0x0080;
    public static final int BTN_CIRCLE   = 0x0100;
    public static final int BTN_CROSS    = 0x0200;
    public static final int BTN_SQUARE   = 0x0400;
    public static final int BTN_TRIANGLE = 0x0800;
    public static final int BTN_LTRIGGER = 0x1000;
    public static final int BTN_RTRIGGER = 0x2000;

    private BounceNative() {}

    public static native void nativeSetAssetManager(AssetManager assetManager);
    public static native void nativeSetFilesDir(String path);
    public static native void nativeSetLanguage(String lang);
    public static native void nativeStart();
    public static native void nativeStop();
    public static native void nativePause();
    public static native void nativeResume();
    public static native void nativeSurfaceCreated();
    public static native void nativeSurfaceChanged(int width, int height);
    public static native void nativeRenderFrame();
    public static native void nativeSetButton(int mask, boolean down);
    public static native void nativeHandleKey(int keycode, int action);

    /** Маппинг Android KeyEvent -> маска игровых кнопок. */
    public static int keyEventToMask(int keyCode) {
        switch (keyCode) {
            case KeyEvent.KEYCODE_DPAD_UP:    return BTN_UP;
            case KeyEvent.KEYCODE_DPAD_DOWN:  return BTN_DOWN;
            case KeyEvent.KEYCODE_DPAD_LEFT:  return BTN_LEFT;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return BTN_RIGHT;
            case KeyEvent.KEYCODE_DPAD_CENTER:
            case KeyEvent.KEYCODE_ENTER:
            case KeyEvent.KEYCODE_SPACE:
            case KeyEvent.KEYCODE_NUMPAD_ENTER:
                return BTN_CROSS;
            case KeyEvent.KEYCODE_BUTTON_START: return BTN_START;
            case KeyEvent.KEYCODE_BUTTON_SELECT: return BTN_SELECT;
            case KeyEvent.KEYCODE_BUTTON_L1: return BTN_LTRIGGER;
            case KeyEvent.KEYCODE_BUTTON_R1: return BTN_RTRIGGER;
            case KeyEvent.KEYCODE_BUTTON_A:  return BTN_CROSS;
            case KeyEvent.KEYCODE_BUTTON_B:  return BTN_CIRCLE;
            case KeyEvent.KEYCODE_BUTTON_X:  return BTN_SQUARE;
            case KeyEvent.KEYCODE_BUTTON_Y:  return BTN_TRIANGLE;
            default: return 0;
        }
    }

    /** Определяет код языка в формате, ожидаемом игрой (lang.lang.<код>). */
    public static String resolveLanguage(Context ctx) {
        String tag = null;
        try {
            tag = ctx.getResources().getConfiguration().getLocales().get(0).toLanguageTag();
        } catch (Throwable ignored) {
            // На очень старых API - используем устаревший вызов
            try {
                tag = ctx.getResources().getConfiguration().locale.toLanguageTag();
            } catch (Throwable ignored2) {
                tag = null;
            }
        }
        if (tag == null || tag.isEmpty()) return "xx";

        // Приводим "ru-RU" -> "ru-RU", "de-DE" -> "de", "en-US" -> "xx" (английский)
        String[] parts = tag.split("-");
        String lang = parts[0].toLowerCase();

        switch (lang) {
            case "ru": return "ru-RU";
            case "de": return "de";
            case "da": return "da-DK";
            case "fi": return "fi-FI";
            case "is": return "is-IS";
            case "no":
            case "nb":
            case "nn": return "no-NO";
            case "sv": return "sv";
            case "en":
            default:  return "xx";
        }
    }
}
