package ua.klevez.bouncezero;

import android.opengl.GLSurfaceView;
import android.util.Log;

import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

/**
 * GL-рендерер. Вся отрисовка выполняется в нативном коде (C/GLES2).
 *
 * Важно: GL-контекст принадлежит именно этому потоку (потоку
 * GLSurfaceView). Поэтому игровой цикл тоже должен выполняться здесь -
 * иначе GL-вызовы из другого потока будут некорректны.
 *
 * Поэтому в onDrawFrame мы делаем один вызов в нативный код, который
 * выполняет и обновление, и рендер одного кадра.
 */
final class BounceRenderer implements GLSurfaceView.Renderer {

    private static final String TAG = "bounce";

    /** Вызывается нативным кодом, когда он хочет, чтобы кадр был отрисован. */
    interface FrameCallback {
        void onFrame();
    }

    private FrameCallback callback;

    void setFrameCallback(FrameCallback cb) {
        this.callback = cb;
    }

    @Override
    public void onSurfaceCreated(GL10 gl, EGLConfig config) {
        Log.i(TAG, "GL surface created");
        // Контекст создан в этом потоке - сообщаем нативному коду,
        // что теперь можно инициализировать GL-ресурсы.
        BounceNative.nativeSurfaceCreated();
    }

    @Override
    public void onSurfaceChanged(GL10 gl, int width, int height) {
        Log.i(TAG, "GL surface changed: " + width + "x" + height);
        BounceNative.nativeSurfaceChanged(width, height);
    }

    @Override
    public void onDrawFrame(GL10 gl) {
        // Один вызов в нативный код: он сам обновляет состояние игры
        // и рисует кадр (в offscreen FBO + блит на экран).
        if (callback != null) {
            callback.onFrame();
        }
    }
}
