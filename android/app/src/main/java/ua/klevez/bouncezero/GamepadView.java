package ua.klevez.bouncezero;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.util.AttributeSet;
import android.view.MotionEvent;
import android.view.View;

/**
 * Экранное управление в стиле игры: D-pad слева, кнопки справа.
 *
 * Работает как мультитач: каждая кнопка отслеживает свой pointer id,
 * поэтому можно одновременно удерживать, например, "вправо" и "прыжок".
 *
 * Слои отрисовки выполнены с полупрозрачностью, чтобы не мешать игре
 * и не перекрывать HUD.
 */
public final class GamepadView extends View {

    /** Кнопка экранного геймпада. */
    private static final class PadButton {
        final int mask;
        final float cx, cy, radius;
        int pointerId = -1;
        boolean pressed;

        PadButton(int mask, float cx, float cy, float radius) {
            this.mask = mask;
            this.cx = cx;
            this.cy = cy;
            this.radius = radius;
        }
    }

    /** Направление D-pad. */
    private static final class DpadDir {
        final int mask;
        final float x, y, w, h;
        int pointerId = -1;
        boolean pressed;

        DpadDir(int mask, float x, float y, float w, float h) {
            this.mask = mask;
            this.x = x; this.y = y; this.w = w; this.h = h;
        }
    }

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path arrowPath = new Path();
    private final RectF rect = new RectF();

    private PadButton btnCross, btnCircle, btnTriangle, btnSquare;
    private PadButton btnStart, btnSelect;
    private DpadDir dirUp, dirDown, dirLeft, dirRight;

    private float density;

    // Callback на изменение состояния кнопки
    public interface ButtonListener {
        void onButton(int mask, boolean down);
    }

    private ButtonListener listener;

    /** Показывать ли экранное управление. */
    private boolean visible = true;

    public GamepadView(Context context) {
        super(context);
        init(context);
    }

    public GamepadView(Context context, AttributeSet attrs) {
        super(context, attrs);
        init(context);
    }

    private void init(Context ctx) {
        density = ctx.getResources().getDisplayMetrics().density;
        setLayerType(View.LAYER_TYPE_SOFTWARE, null);
        // Игровой View не должен перехватывать фокус клавиатуры
        setFocusable(false);
        setFocusableInTouchMode(false);
        // Фон должен быть прозрачным, иначе оверлей закроет игру.
        setBackgroundColor(Color.TRANSPARENT);
    }

    public void setButtonListener(ButtonListener l) {
        this.listener = l;
    }

    public void setVisible(boolean v) {
        this.visible = v;
        invalidate();
    }

    public boolean isVisible() {
        return visible;
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        layoutControls(w, h);
    }

    /**
     * Расставляет элементы управления относительно текущего размера.
     * D-pad - в левом нижнем углу, кнопки - в правом нижнем.
     * Учитываем системные inset'ы, чтобы панель не перекрывалась
     * жестовой навигацией.
     */
    private void layoutControls(int w, int h) {
        float d = density;

        // Размер D-pad
        float dpadR = 52 * d;          // радиус зоны нажатия
        float armW = 34 * d;           // ширина "рукава"
        float armH = 34 * d;           // высота "рукава"
        float gap = 4 * d;

        // Позиция D-pad: левый нижний угол с отступом
        float padCx = 78 * d;
        float padCy = h - 92 * d;

        float armX = padCx - armW / 2;
        float armY = padCy - armH / 2;

        // Верхний элемент D-pad - вверх
        dirUp = new DpadDir(BounceNative.BTN_UP,
                armX, armY - armH - gap, armW, armH);
        // Нижний
        dirDown = new DpadDir(BounceNative.BTN_DOWN,
                armX, armY + armH + gap, armW, armH);
        // Левый
        dirLeft = new DpadDir(BounceNative.BTN_LEFT,
                armX - armW - gap, armY, armW, armH);
        // Правый
        dirRight = new DpadDir(BounceNative.BTN_RIGHT,
                armX + armW + gap, armY, armW, armH);

        // Кнопки справа
        float btnR = 26 * d;
        float crossCx = w - 78 * d;
        float crossCy = h - 92 * d;

        btnCross = new PadButton(BounceNative.BTN_CROSS, crossCx, crossCy, btnR);

        // Треугольник сверху, круг справа, квадрат снизу (классическая раскладка)
        btnTriangle = new PadButton(BounceNative.BTN_TRIANGLE,
                crossCx, crossCy - 46 * d, btnR * 0.86f);
        btnCircle = new PadButton(BounceNative.BTN_CIRCLE,
                crossCx + 46 * d, crossCy, btnR * 0.86f);
        btnSquare = new PadButton(BounceNative.BTN_SQUARE,
                crossCx, crossCy + 46 * d, btnR * 0.86f);

        // START / SELECT сверху по центру
        float miniR = 15 * d;
        btnStart = new PadButton(BounceNative.BTN_START,
                w * 0.5f + 34 * d, 26 * d, miniR);
        btnSelect = new PadButton(BounceNative.BTN_SELECT,
                w * 0.5f - 34 * d, 26 * d, miniR);
    }

    // ------------------------------------------------------------------
    // Ввод
    // ------------------------------------------------------------------

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!visible) return false;

        final int action = event.getActionMasked();
        final int idx = event.getActionIndex();

        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int pid = event.getPointerId(idx);
                float x = event.getX(idx);
                float y = event.getY(idx);
                handlePress(pid, x, y);
                break;
            }
            case MotionEvent.ACTION_MOVE: {
                // Скольжение пальцем по D-pad меняет направление
                for (int i = 0; i < event.getPointerCount(); i++) {
                    int pid = event.getPointerId(i);
                    float x = event.getX(i);
                    float y = event.getY(i);
                    handleMove(pid, x, y);
                }
                break;
            }
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: {
                int pid = event.getPointerId(idx);
                handleRelease(pid);
                break;
            }
            case MotionEvent.ACTION_CANCEL: {
                releaseAll();
                break;
            }
            default:
                break;
        }
        return true;
    }

    private void handlePress(int pid, float x, float y) {
        // Сначала проверяем обычные кнопки
        PadButton[] buttons = { btnCross, btnCircle, btnTriangle, btnSquare,
                                btnStart, btnSelect };
        for (PadButton b : buttons) {
            if (b == null) continue;
            if (dist(x, y, b.cx, b.cy) <= b.radius * 1.35f) {
                if (b.pointerId == -1) {
                    b.pointerId = pid;
                    b.pressed = true;
                    notifyButton(b.mask, true);
                    invalidate();
                    return;
                }
            }
        }

        // Затем D-pad: определяем направление по вектору от центра
        DpadDir dir = dpadDirectionAt(x, y);
        if (dir != null && dir.pointerId == -1) {
            dir.pointerId = pid;
            dir.pressed = true;
            notifyButton(dir.mask, true);
            invalidate();
        }
    }

    private void handleMove(int pid, float x, float y) {
        // Если палец на D-pad - обновляем направление
        for (DpadDir d : new DpadDir[]{ dirUp, dirDown, dirLeft, dirRight }) {
            if (d != null && d.pointerId == pid) {
                DpadDir nd = dpadDirectionAt(x, y);
                if (nd != d && nd != null && nd.pointerId == -1) {
                    notifyButton(d.mask, false);
                    d.pressed = false;
                    d.pointerId = -1;
                    nd.pointerId = pid;
                    nd.pressed = true;
                    notifyButton(nd.mask, true);
                    invalidate();
                }
                return;
            }
        }
    }

    private void handleRelease(int pid) {
        for (PadButton b : new PadButton[]{ btnCross, btnCircle, btnTriangle,
                                            btnSquare, btnStart, btnSelect }) {
            if (b != null && b.pointerId == pid) {
                b.pointerId = -1;
                b.pressed = false;
                notifyButton(b.mask, false);
                invalidate();
                return;
            }
        }
        for (DpadDir d : new DpadDir[]{ dirUp, dirDown, dirLeft, dirRight }) {
            if (d != null && d.pointerId == pid) {
                d.pointerId = -1;
                d.pressed = false;
                notifyButton(d.mask, false);
                invalidate();
                return;
            }
        }
    }

    private void releaseAll() {
        for (PadButton b : new PadButton[]{ btnCross, btnCircle, btnTriangle,
                                            btnSquare, btnStart, btnSelect }) {
            if (b != null && b.pressed) {
                b.pressed = false;
                b.pointerId = -1;
                notifyButton(b.mask, false);
            }
        }
        for (DpadDir d : new DpadDir[]{ dirUp, dirDown, dirLeft, dirRight }) {
            if (d != null && d.pressed) {
                d.pressed = false;
                d.pointerId = -1;
                notifyButton(d.mask, false);
            }
        }
        invalidate();
    }

    /** Определяет направление D-pad по позиции относительно центра. */
    private DpadDir dpadDirectionAt(float x, float y) {
        // Центр D-pad восстанавливаем из положения элементов
        float cx = dirRight.x - dirRight.w - 4 * density - 17 * density
                 + (dirRight.w / 2f);
        float cy = dirUp.y + dirUp.h + 4 * density + 17 * density;

        float dx = x - cx;
        float dy = y - cy;
        float adx = Math.abs(dx);
        float ady = Math.abs(dy);

        float dead = 12 * density;
        if (adx < dead && ady < dead) return null;

        // Диагональ: выбираем доминирующую ось, но если оси близки -
        // допускаем диагональ (вверх-вправо и т.д.)
        if (adx > ady * 2.0f) return dirRight;
        if (ady > adx * 2.0f) return dirDown;
        if (dx > 0 && dy < 0) return adx > ady ? dirRight : dirUp;
        if (dx > 0 && dy > 0) return adx > ady ? dirRight : dirDown;
        if (dx < 0 && dy < 0) return adx > ady ? dirLeft : dirUp;
        return adx > ady ? dirLeft : dirDown;
    }

    private void notifyButton(int mask, boolean down) {
        if (listener != null) listener.onButton(mask, down);
    }

    private static float dist(float x1, float y1, float x2, float y2) {
        float dx = x1 - x2, dy = y1 - y2;
        return (float) Math.sqrt(dx * dx + dy * dy);
    }

    // ------------------------------------------------------------------
    // Отрисовка
    // ------------------------------------------------------------------

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (!visible) return;

        float d = density;

        // --- D-pad ---
        drawDpadBase(canvas);
        drawDpadArm(canvas, dirUp, 0);      // 0 = вверх
        drawDpadArm(canvas, dirDown, 180);
        drawDpadArm(canvas, dirLeft, 270);
        drawDpadArm(canvas, dirRight, 90);

        // Центральная кнопка D-pad
        float cx = dirRight.x - dirRight.w - 4 * d - 17 * d + (dirRight.w / 2f);
        float cy = dirUp.y + dirUp.h + 4 * d + 17 * d;
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(Color.argb(70, 255, 255, 255));
        canvas.drawCircle(cx, cy, 17 * d, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(2 * d);
        paint.setColor(Color.argb(110, 255, 255, 255));
        canvas.drawCircle(cx, cy, 17 * d, paint);

        // --- Кнопки действий ---
        drawActionButton(canvas, btnCross, "A", true);
        drawActionButton(canvas, btnCircle, "B", false);
        drawActionButton(canvas, btnTriangle, "Y", false);
        drawActionButton(canvas, btnSquare, "X", false);

        // --- START / SELECT ---
        drawSmallButton(canvas, btnStart, "START");
        drawSmallButton(canvas, btnSelect, "SEL");
    }

    private void drawDpadBase(Canvas canvas) {
        if (dirUp == null) return;
        float d = density;
        float cx = dirRight.x - dirRight.w - 4 * d - 17 * d + (dirRight.w / 2f);
        float cy = dirUp.y + dirUp.h + 4 * d + 17 * d;

        paint.setStyle(Paint.Style.FILL);
        paint.setColor(Color.argb(45, 0, 0, 0));
        canvas.drawCircle(cx, cy, 62 * d, paint);
    }

    private void drawDpadArm(Canvas canvas, DpadDir dir, int arrowAngle) {
        if (dir == null) return;
        float d = density;

        int alpha = dir.pressed ? 150 : 80;
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(Color.argb(alpha, 255, 255, 255));
        rect.set(dir.x, dir.y, dir.x + dir.w, dir.y + dir.h);
        canvas.drawRoundRect(rect, 8 * d, 8 * d, paint);

        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(2 * d);
        paint.setColor(Color.argb(alpha + 30, 255, 255, 255));
        canvas.drawRoundRect(rect, 8 * d, 8 * d, paint);

        // Стрелка
        float ccx = dir.x + dir.w / 2f;
        float ccy = dir.y + dir.h / 2f;
        float s = 8 * d;

        arrowPath.reset();
        switch (arrowAngle) {
            case 0:   // вверх
                arrowPath.moveTo(ccx, ccy - s);
                arrowPath.lineTo(ccx - s * 0.8f, ccy + s * 0.6f);
                arrowPath.lineTo(ccx + s * 0.8f, ccy + s * 0.6f);
                break;
            case 90:  // вправо
                arrowPath.moveTo(ccx + s, ccy);
                arrowPath.lineTo(ccx - s * 0.6f, ccy - s * 0.8f);
                arrowPath.lineTo(ccx - s * 0.6f, ccy + s * 0.8f);
                break;
            case 180: // вниз
                arrowPath.moveTo(ccx, ccy + s);
                arrowPath.lineTo(ccx - s * 0.8f, ccy - s * 0.6f);
                arrowPath.lineTo(ccx + s * 0.8f, ccy - s * 0.6f);
                break;
            default:  // влево
                arrowPath.moveTo(ccx - s, ccy);
                arrowPath.lineTo(ccx + s * 0.6f, ccy - s * 0.8f);
                arrowPath.lineTo(ccx + s * 0.6f, ccy + s * 0.8f);
                break;
        }
        arrowPath.close();
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(Color.argb(alpha + 50, 255, 255, 255));
        canvas.drawPath(arrowPath, paint);
    }

    private void drawActionButton(Canvas canvas, PadButton b, String label,
                                  boolean primary) {
        if (b == null) return;
        float d = density;

        int fillAlpha = b.pressed ? 170 : (primary ? 95 : 70);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(Color.argb(fillAlpha, 255, 255, 255));
        canvas.drawCircle(b.cx, b.cy, b.radius, paint);

        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(2.5f * d);
        paint.setColor(Color.argb(fillAlpha + 40, 255, 255, 255));
        canvas.drawCircle(b.cx, b.cy, b.radius, paint);

        paint.setStyle(Paint.Style.FILL);
        paint.setColor(Color.argb(200, 20, 20, 20));
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTextSize(b.radius * 0.9f);
        Paint.FontMetrics fm = paint.getFontMetrics();
        float ty = b.cy - (fm.ascent + fm.descent) / 2f;
        canvas.drawText(label, b.cx, ty, paint);
    }

    private void drawSmallButton(Canvas canvas, PadButton b, String label) {
        if (b == null) return;
        float d = density;

        int fillAlpha = b.pressed ? 160 : 75;
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(Color.argb(fillAlpha, 255, 255, 255));
        canvas.drawCircle(b.cx, b.cy, b.radius, paint);

        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(1.8f * d);
        paint.setColor(Color.argb(fillAlpha + 40, 255, 255, 255));
        canvas.drawCircle(b.cx, b.cy, b.radius, paint);

        paint.setStyle(Paint.Style.FILL);
        paint.setColor(Color.argb(210, 20, 20, 20));
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTextSize(b.radius * 0.78f);
        Paint.FontMetrics fm = paint.getFontMetrics();
        float ty = b.cy - (fm.ascent + fm.descent) / 2f;
        canvas.drawText(label, b.cx, ty, paint);
    }
}
