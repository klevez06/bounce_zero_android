package ua.klevez.bouncezero;

import android.opengl.GLSurfaceView;

import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

/**
 * GL-рендерер. Фактическая отрисовка выполняется в нативном коде
 * (C/GLES2), этот класс только создаёт контекст и держит его живым.
 *
 * Рендер выполняется в отдельном C-потоке, поэтому нам не нужно
 * ничего рисовать здесь - достаточно не отпускать контекст.
 */
final class BounceRenderer implements GLSurfaceView.Renderer {

    @Override
    public void onSurfaceCreated(GL10 gl, EGLConfig config) {
        // Контекст создан - нативный код подхватит его при следующем
        // вызове GL-функций из игрового потока.
    }

    @Override
    public void onSurfaceChanged(GL10 gl, int width, int height) {
        BounceNative.nativeSurfaceChanged(width, height);
    }

    @Override
    public void onDrawFrame(GL10 gl) {
        // Пусто: весь рендер выполняется в нативном игровом потоке.
        // Здесь мы не вызываем glClear/swapBuffers, чтобы не было
        // конфликта с GL-контекстом нативного потока.
    }
}
