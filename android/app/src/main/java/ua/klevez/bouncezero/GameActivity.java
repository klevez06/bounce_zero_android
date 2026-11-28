package ua.klevez.bouncezero;

import android.app.Activity;
import android.content.pm.ActivityInfo;
import android.opengl.GLSurfaceView;
import android.os.Build;
import android.os.Bundle;
import android.view.KeyEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

/**
 * Главная Activity игры Bounce Zero.
 *
 * Реализует полноэкранный нативный режим:
 *  - immersive sticky (скрывает системные панели)
 *  - поддержка любой ориентации через configChanges
 *  - игра адаптирует разрешение сама (см. gfx_set_surface_size)
 */
public final class GameActivity extends Activity implements GamepadView.ButtonListener {

    private BounceSurfaceView surfaceView;
    private BounceRenderer renderer;
    private GamepadView gamepad;
    private boolean gameStarted = false;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        // Игра сама управляет ориентацией - разрешаем любую
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_FULL_SENSOR);

        // Полноэкранный режим: уходит в immersive при старте
        Window window = getWindow();
        window.setFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN,
                        WindowManager.LayoutParams.FLAG_FULLSCREEN);
        // Игра должна продолжать работать при выключенном экране
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        surfaceView = new BounceSurfaceView(this);
        gamepad = new GamepadView(this);
        gamepad.setButtonListener(this);

        // Сначала игровой View, потом оверлей геймпада.
        // Порядок важен: setContentView() удаляет все ранее добавленные
        // в content view дочерние View, поэтому addContentView() должен
        // вызываться после него, иначе оверлей исчезнет.
        setContentView(surfaceView);

        // Gamepad поверх игрового View (как overlay)
        android.view.ViewGroup.LayoutParams padLp =
                new android.view.ViewGroup.LayoutParams(
                        android.view.ViewGroup.LayoutParams.MATCH_PARENT,
                        android.view.ViewGroup.LayoutParams.MATCH_PARENT);
        addContentView(gamepad, padLp);

        // Инициализация нативного движка
        initNative();
    }

    // ------------------------------------------------------------------
    // Полноэкранный режим
    // ------------------------------------------------------------------

    private void applyImmersiveMode() {
        Window window = getWindow();

        // Рисуем под вырезом камеры - иначе система добавляет чёрные
        // поля по краям экрана.
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            WindowManager.LayoutParams lp = window.getAttributes();
            lp.layoutInDisplayCutoutMode =
                    WindowManager.LayoutParams
                            .LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            window.setAttributes(lp);
        }

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            WindowInsetsController c = window.getInsetsController();
            if (c != null) {
                c.hide(WindowInsets.Type.systemBars());
                c.setSystemBarsBehavior(
                        WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            window.getDecorView().setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                            | View.SYSTEM_UI_FLAG_FULLSCREEN
                            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        }
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            applyImmersiveMode();
        }
    }

    @Override
    public void onResume() {
        super.onResume();
        applyImmersiveMode();
        surfaceView.onResume();
        if (gameStarted) {
            BounceNative.nativeResume();
        }
    }

    @Override
    public void onPause() {
        super.onPause();
        if (gameStarted) {
            BounceNative.nativePause();
        }
        surfaceView.onPause();
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        if (gameStarted) {
            // nativeStop() просит нативный код освободить GL-ресурсы.
            // Это делается в потоке GLSurfaceView, поэтому даём ему
            // несколько кадров на обработку запроса.
            BounceNative.nativeStop();
            gameStarted = false;
        }
    }

    // ------------------------------------------------------------------
    // Инициализация нативной части
    // ------------------------------------------------------------------

    private void initNative() {
        if (gameStarted) return;

        BounceNative.nativeSetAssetManager(getAssets());
        BounceNative.nativeSetFilesDir(getFilesDir().getAbsolutePath());
        BounceNative.nativeSetLanguage(BounceNative.resolveLanguage(this));

        renderer = new BounceRenderer();
        // Каждый кадр: нативный код обновляет игру и рисует кадр.
        // Это происходит в потоке GLSurfaceView, владеющем GL-контекстом.
        renderer.setFrameCallback(new BounceRenderer.FrameCallback() {
            @Override
            public void onFrame() {
                BounceNative.nativeRenderFrame();
            }
        });

        surfaceView.setRenderer(renderer);
        surfaceView.setRenderMode(GLSurfaceView.RENDERMODE_CONTINUOUSLY);

        BounceNative.nativeStart();
        gameStarted = true;
    }

    // ------------------------------------------------------------------
    // Ввод
    // ------------------------------------------------------------------

    @Override
    public void onButton(int mask, boolean down) {
        BounceNative.nativeSetButton(mask, down);
    }

    @Override
    public boolean onKeyDown(int keyCode, KeyEvent event) {
        int mask = BounceNative.keyEventToMask(keyCode);
        if (mask != 0) {
            BounceNative.nativeSetButton(mask, true);
            return true;
        }
        return super.onKeyDown(keyCode, event);
    }

    @Override
    public boolean onKeyUp(int keyCode, KeyEvent event) {
        int mask = BounceNative.keyEventToMask(keyCode);
        if (mask != 0) {
            BounceNative.nativeSetButton(mask, false);
            return true;
        }
        return super.onKeyUp(keyCode, event);
    }

    // ------------------------------------------------------------------
    // GLSurfaceView
    // ------------------------------------------------------------------

    private static final class BounceSurfaceView extends GLSurfaceView {

        BounceSurfaceView(GameActivity ctx) {
            super(ctx);
            setEGLContextClientVersion(2);
            // 8888 + depth нужен для offscreen FBO
            setEGLConfigChooser(8, 8, 8, 8, 16, 0);
            setPreserveEGLContextOnPause(true);
        }
    }
}
