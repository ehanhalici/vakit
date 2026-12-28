package io.github.ehanhalici.vakit;

import android.content.Context;
import android.content.res.AssetManager;
import java.util.ArrayList;
import java.util.List;

/** Bir an için gösterilecek her şey; telefonun widget'ları ve akıllı saat kullanır. Hesap C++'tadır (src/widget.hpp). */
final class State {
    static {
        System.loadLibrary("vakit");
    }

    // android/widget.cpp'nin yazdığı sıra
    private static final int NUMBERS = 21, TEXTS = 11;

    final double now, refresh;  // [now, refresh) aralığında görünüş değişmez
    final double dayStart, dayEnd, nextTime;
    final int current, next;
    final boolean inKerahat;
    final double[] times = new double[7];
    final double[] kerahats = new double[6];
    final String place, hijri, weekday, kerahat, nextClock;
    final String[] clocks = new String[6];

    private State(double[] numbers, String[] texts, int index) {
        int n = index * NUMBERS, t = index * TEXTS;
        now = numbers[n];
        refresh = numbers[n + 1];
        dayStart = numbers[n + 2];
        dayEnd = numbers[n + 3];
        nextTime = numbers[n + 4];
        current = (int) numbers[n + 5];
        next = (int) numbers[n + 6];
        inKerahat = numbers[n + 7] != 0;
        System.arraycopy(numbers, n + 8, times, 0, 7);
        System.arraycopy(numbers, n + 15, kerahats, 0, 6);
        place = texts[t];
        hijri = texts[t + 1];
        weekday = texts[t + 2];
        kerahat = texts[t + 3];
        nextClock = texts[t + 4];
        System.arraycopy(texts, t + 5, clocks, 0, 6);
    }

    private static native Object[] calculate(AssetManager assets, String folder, double from, double to);

    private static native double[] altitudes(String folder, double from, double to, int count);

    /** Güneşin [from, to] aralığında eşit aralıklı `count` andaki yüksekliği, derece. */
    static double[] sunAltitudes(Context context, double from, double to, int count) {
        return altitudes(context.getFilesDir().getPath(), from, to, count);
    }

    /** Şimdiden `seconds` sonrasına kadar art arda durumlar. Yer henüz seçilmediyse boştur. */
    static List<State> read(Context context, double seconds) {
        double now = System.currentTimeMillis() / 1000.0;
        Object[] result = calculate(context.getAssets(), context.getFilesDir().getPath(), now, now + seconds);
        List<State> states = new ArrayList<>();
        if (result == null) return states;
        double[] numbers = (double[]) result[0];
        for (int i = 0; i < numbers.length / NUMBERS; i++) states.add(new State(numbers, (String[]) result[1], i));
        return states;
    }

    /** Şu anki durum; yer henüz seçilmediyse null. */
    static State read(Context context) {
        List<State> states = read(context, 1e-3);
        return states.isEmpty() ? null : states.get(0);
    }

    double kerahatStart(int i) {
        return kerahats[2 * i];
    }

    double kerahatEnd(int i) {
        return kerahats[2 * i + 1];
    }

    // İmsaktan yatsıya, haritadaki renkler (ui/map.cpp)
    static final int[] COLORS = {R.color.sabah, R.color.kusluk, R.color.ogle, R.color.ikindi, R.color.aksam, R.color.yatsi};

    /** Günün bir rengi; `color` kaynak kimliğidir. */
    static final class Part {
        final double from, to;
        final int color;

        Part(double from, double to, int color) {
            this.from = from;
            this.to = to;
            this.color = color;
        }
    }

    /** Yerel günün 24 saati, Vakitler görünümünün renkleriyle. Sonraki parça öncekinin üstüne çizilir; kalan yer gecedir. */
    List<Part> dayParts() {
        List<Part> parts = new ArrayList<>();
        double[] t = times;
        if (Double.isNaN(t[0])) return parts;
        // Yüksek enlemde akşam ve yatsı gece yarısını aşar, günün başı dünün vaktidir; yarının imsakı da bu gece girebilir.
        double yesterdayAksam = t[4] - 86400, yesterdayYatsi = t[5] - 86400;
        double[][] ranges = {
            {dayStart, yesterdayYatsi}, {dayStart, yesterdayAksam}, {kerahatStart(2) - 86400, yesterdayAksam},
            {t[0], t[1]}, {t[1], t[2]}, {t[2], t[3]}, {t[3], t[4]}, {t[4], t[5]}, {t[6], dayEnd},
            {kerahatStart(0), kerahatEnd(0)}, {kerahatStart(1), kerahatEnd(1)}, {kerahatStart(2), kerahatEnd(2)}};
        int[] colors = {R.color.aksam, R.color.ikindi, R.color.kerahat_ikindi,
            R.color.sabah, R.color.kusluk, R.color.ogle, R.color.ikindi, R.color.aksam, R.color.sabah,
            R.color.kerahat_sabah, R.color.kerahat_sabah, R.color.kerahat_ikindi};
        for (int i = 0; i < ranges.length; i++) {
            double from = Math.max(dayStart, ranges[i][0]), to = Math.min(dayEnd, ranges[i][1]);
            if (to > from) parts.add(new Part(from, to, colors[i]));
        }
        return parts;
    }
}
