package io.github.ehanhalici.vakit.benchmark;

import android.os.SystemClock;
import android.view.InputDevice;
import android.view.InputEvent;
import android.view.MotionEvent;
import java.lang.reflect.Method;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Gerçek parmak gibi, saniyede 60 dokunuş olayı. (`input swipe` her harekette yeni süreç açar ve işlemciyi
 * doldurur.) Ölçüler dp, y durum çubuğunun altından başlar.
 */
final class Touch {
    final float width;
    private final float density, top;
    private final Object manager;
    private final Method inject;

    Touch() throws Exception {
        Matcher size = Pattern.compile("([0-9]+)x([0-9]+)\\s*$").matcher(Shell.run("wm size").trim());
        Matcher dpi = Pattern.compile("([0-9]+)\\s*$").matcher(Shell.run("wm density").trim());
        if (!size.find() || !dpi.find()) throw new IllegalStateException("ekran ölçüsü okunamadı");
        density = Integer.parseInt(dpi.group(1)) / 160f;
        width = Integer.parseInt(size.group(1)) / density;
        Matcher bar = Pattern.compile("mStable=\\[[0-9]+,([0-9]+)\\]").matcher(Shell.run("dumpsys window"));
        top = bar.find() ? Integer.parseInt(bar.group(1)) : 24 * density;
        Class<?> type;
        try {
            type = Class.forName("android.hardware.input.InputManagerGlobal");
        } catch (ClassNotFoundException old) {
            type = Class.forName("android.hardware.input.InputManager");
        }
        manager = type.getMethod("getInstance").invoke(null);
        inject = type.getMethod("injectInputEvent", InputEvent.class, int.class);
    }

    void tap(float x, float y) throws Exception {
        long down = SystemClock.uptimeMillis();
        send(down, MotionEvent.ACTION_DOWN, x, y);
        Thread.sleep(60);
        send(down, MotionEvent.ACTION_UP, x, y);
    }

    /** Tek parmakla, kaldırmadan, `end`e kadar sekiz çizer. */
    void pan(float y, float across, float along, long end) throws Exception {
        final float x = width / 2;
        final long start = System.nanoTime(), down = SystemClock.uptimeMillis();
        send(down, MotionEvent.ACTION_DOWN, x, y);
        for (int i = 1; System.nanoTime() < end; i++) {
            double t = i / 60.0;
            send(down, MotionEvent.ACTION_MOVE, x + across * (float) Math.sin(2 * Math.PI * t / 2.4), y + along * (float) Math.sin(2 * Math.PI * t / 1.7));
            sleepUntil(start + i * 1_000_000_000L / 60);
        }
        send(down, MotionEvent.ACTION_UP, x + 20, y);
    }

    /** İki parmağın arası `from`dan `to`ya açılır veya kapanır. */
    void pinch(float y, float from, float to, int milliseconds) throws Exception {
        final float x = width / 2;
        final long start = System.nanoTime(), down = SystemClock.uptimeMillis();
        final int steps = milliseconds * 60 / 1000;
        send(down, MotionEvent.ACTION_DOWN, x - from / 2, y);
        send(down, MotionEvent.ACTION_POINTER_DOWN | 1 << MotionEvent.ACTION_POINTER_INDEX_SHIFT, x - from / 2, y, x + from / 2, y);
        float half = from / 2;
        for (int i = 1; i <= steps; i++) {
            half = from / 2 * (float) Math.pow(to / from, (double) i / steps);
            send(down, MotionEvent.ACTION_MOVE, x - half, y, x + half, y);
            sleepUntil(start + i * 1_000_000_000L / 60);
        }
        send(down, MotionEvent.ACTION_POINTER_UP | 1 << MotionEvent.ACTION_POINTER_INDEX_SHIFT, x - half, y, x + half, y);
        send(down, MotionEvent.ACTION_UP, x - half, y);
    }

    private void send(long down, int action, float... points) throws Exception {
        int count = points.length / 2;
        MotionEvent.PointerProperties[] ids = new MotionEvent.PointerProperties[count];
        MotionEvent.PointerCoords[] places = new MotionEvent.PointerCoords[count];
        for (int i = 0; i < count; i++) {
            ids[i] = new MotionEvent.PointerProperties();
            ids[i].id = i;
            ids[i].toolType = MotionEvent.TOOL_TYPE_FINGER;
            places[i] = new MotionEvent.PointerCoords();
            places[i].x = points[2 * i] * density;
            places[i].y = top + points[2 * i + 1] * density;
            places[i].pressure = places[i].size = 1;
        }
        MotionEvent event = MotionEvent.obtain(down, SystemClock.uptimeMillis(), action, count, ids, places, 0, 0, 1, 1, 0, 0, InputDevice.SOURCE_TOUCHSCREEN, 0);
        inject.invoke(manager, event, 0);
        event.recycle();
    }

    private static void sleepUntil(long time) throws InterruptedException {
        long left = time - System.nanoTime();
        if (left > 0) Thread.sleep(left / 1_000_000, (int) (left % 1_000_000));
    }
}
