package io.github.ehanhalici.vakit;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import java.util.Arrays;

/** Güneş'in doğuşundan batışına yüksekliği. Ölçüler 225 dp'lik ekrana göredir; resim ekranda ortalıdır, altı ufuktur. */
final class SunPath {
    static final float WIDTH = 176, HEIGHT = 76, TOP = 32;
    private static final float STROKE = 5, LEFT = (225 - WIDTH) / 2;
    private static final int POINTS = 65;

    final double rise, set;
    private final State state;
    private final double shift;
    private final double[] heights;  // 0 ufuk, 1 günün en yükseği

    private SunPath(Context context, State state, double shift) {
        this.state = state;
        this.shift = shift;
        rise = state.times[1] + shift;
        set = state.times[4] + shift;
        heights = State.sunAltitudes(context, rise, set, POINTS);
        double first = heights[0], last = heights[POINTS - 1], most = 0;
        for (int i = 0; i < POINTS; i++) {  // iki ucu tam ufukta
            heights[i] -= first + (last - first) * i / (POINTS - 1);
            most = Math.max(most, heights[i]);
        }
        for (int i = 0; i < POINTS; i++) heights[i] = most > 0 ? Math.max(0, heights[i] / most) : 0;
    }

    /** `at` anındaki veya sıradaki günün yolu; Güneş'in doğmadığı gün null. */
    static SunPath of(Context context, State state, double at) {
        // Yüksek enlemde akşam gece yarısını aşar; günün başında dünün güneşi daha batmamıştır.
        double shift = at < state.times[4] - 86400 ? -86400 : 0;
        if (!(state.times[4] > state.times[1])) return null;
        String key = state.place + shift + Arrays.toString(state.times);
        if (!key.equals(lastKey)) {
            last = new SunPath(context, state, shift);
            lastKey = key;
        }
        return last;
    }

    // Aynı günün yolu bir kutucukta yüz kez sorulur. Yalnız kutucukların tek iş parçacığı kullanır.
    private static SunPath last;
    private static String lastKey;

    boolean up(double at) {
        return at >= rise && at < set;
    }

    /** Resmin adı; gündüzünki parlak, gecesininki sönüktür. */
    String id(double at) {
        return (up(at) ? "gunduz" : "gece") + Math.round(rise);
    }

    float x(double at) {
        return LEFT + STROKE / 2 + (float) ((at - rise) / (set - rise)) * (WIDTH - STROKE);
    }

    float y(double at) {
        double place = Math.max(0, Math.min(1, (at - rise) / (set - rise))) * (POINTS - 1);
        int i = Math.min(POINTS - 2, (int) place);
        return TOP + HEIGHT - (float) (heights[i] + (heights[i + 1] - heights[i]) * (place - i)) * (HEIGHT - STROKE / 2);
    }

    /** `scale`: 225 dp'lik ekranın bir dp'si kaç piksel. */
    Bitmap draw(Context context, float scale, boolean day) {
        Bitmap bitmap = Bitmap.createBitmap(Math.round(WIDTH * scale), Math.round(HEIGHT * scale), Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(bitmap);
        canvas.scale(scale, scale);
        canvas.translate(-LEFT, -TOP);
        Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(STROKE);
        paint.setStrokeJoin(Paint.Join.ROUND);
        int[] colors = day ? new int[] {R.color.kusluk, R.color.ogle, R.color.ikindi, R.color.kerahat_sabah}
                : new int[] {R.color.night_kusluk, R.color.night_ogle, R.color.night_ikindi, R.color.night_kerahat};
        for (int i = 1; i < 4; i++) part(canvas, paint, state.times[i], state.times[i + 1], context.getColor(colors[i - 1]));
        for (int i = 0; i < 3; i++) part(canvas, paint, state.kerahatStart(i), state.kerahatEnd(i), context.getColor(colors[3]));
        return bitmap;
    }

    private void part(Canvas canvas, Paint paint, double from, double to, int color) {
        double start = Math.max(rise, from + shift), end = Math.min(set, to + shift);
        if (!(end > start)) return;
        Path path = new Path();
        path.moveTo(x(start), y(start));
        int steps = Math.max(1, (int) Math.ceil((end - start) / (set - rise) * 2 * POINTS));
        for (int i = 1; i <= steps; i++) {
            double at = start + (end - start) * i / steps;
            path.lineTo(x(at), y(at));
        }
        paint.setColor(color);
        canvas.drawPath(path, paint);
    }
}
