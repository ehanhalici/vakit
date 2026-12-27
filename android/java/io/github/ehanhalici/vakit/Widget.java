package io.github.ehanhalici.vakit;

import android.app.AlarmManager;
import android.app.PendingIntent;
import android.appwidget.AppWidgetManager;
import android.appwidget.AppWidgetProvider;
import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.res.AssetManager;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.os.Build;
import android.os.SystemClock;
import android.text.SpannableString;
import android.text.style.ForegroundColorSpan;
import android.view.View;
import android.widget.RemoteViews;

/**
 * Ana ekran widget'ları. Bütün hesap C++'tadır (src/widget.cpp); burada yalnız görünümler doldurulur.
 *
 * <p>Sürekli çalışan bir şey yoktur: görünüş değişeceği an için tek bir alarm kurulur (günde on kadar), geri
 * sayımı Android'in kendi sayacı işletir. Alarm uyuyan telefonu uyandırmaz, ekran açılınca gelir.
 */
public abstract class Widget extends AppWidgetProvider {
    // Widget listesindeki her seçenek ayrı bir alıcı ister.
    public static final class Clock extends Widget {}
    public static final class Countdown extends Widget {}
    public static final class Strip extends Widget {}
    public static final class Day extends Widget {}
    public static final class Agenda extends Widget {}
    public static final class Colors extends Widget {}
    public static final class Row extends Widget {}

    private static final Class<?>[] KINDS = {
        Clock.class, Countdown.class, Strip.class, Day.class, Agenda.class, Colors.class, Row.class};
    private static final int[] LAYOUTS = {
        R.layout.widget_clock, R.layout.widget_countdown, R.layout.widget_strip, R.layout.widget_day,
        R.layout.widget_agenda, R.layout.widget_colors, R.layout.widget_row};

    /** Alarm, saatin değişmesi ve uygulamanın güncellenmesi. */
    public static final class Refresh extends BroadcastReceiver {
        @Override
        public void onReceive(Context context, Intent intent) {
            long time = intent.getLongExtra(TIME, 0);
            if (System.currentTimeMillis() < time) schedule(context, time);  // sistem erken çalıştırdı; değişen bir şey yok
            else refresh(context);
        }
    }

    @Override
    public void onUpdate(Context context, AppWidgetManager manager, int[] ids) {
        refresh(context);
    }

    @Override
    public void onDisabled(Context context) {
        refresh(context);  // sonuncusu da kaldırıldıysa alarm durur
    }

    /** Ana ekrandaki bütün widget'ları yeniler ve bir sonraki yenilemeyi kurar. */
    static synchronized void refresh(Context context) {
        AppWidgetManager manager = AppWidgetManager.getInstance(context);
        State state = null;
        boolean any = false;
        for (int i = 0; i < KINDS.length; i++) {
            ComponentName kind = new ComponentName(context, KINDS[i]);
            if (manager.getAppWidgetIds(kind).length == 0) continue;
            if (!any) state = State.read(context);
            any = true;
            manager.updateAppWidget(kind, draw(context, LAYOUTS[i], state));
        }
        schedule(context, state == null ? 0 : (long) Math.ceil(state.refresh * 1000));
    }

    private static final String TIME = "time";

    /** Tek alarmı `time` anına kurar; 0 ise kaldırır. */
    private static void schedule(Context context, long time) {
        AlarmManager alarms = context.getSystemService(AlarmManager.class);
        PendingIntent alarm = PendingIntent.getBroadcast(context, 0, new Intent(context, Refresh.class).putExtra(TIME, time),
                PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        if (time == 0) {
            alarms.cancel(alarm);
        } else if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
            alarms.setExact(AlarmManager.RTC, time, alarm);
        } else {
            // Tam zamanlısı izin ister. İzinsiz alarma en az 10 dakikalık (yakınsa kalan sürenin 3/4'ü kadar) bir
            // aralık verilir ve sistem çoğunlukla sonunu bekler; aralık vakitte bitirilir ki geri sayım eksiye düşmesin.
            long end = time + 500, left = Math.max(0, end - System.currentTimeMillis());
            long window = Math.min(10 * 60 * 1000, left * 3 / 7);
            alarms.setWindow(AlarmManager.RTC, end - window, window, alarm);
        }
    }

    private static native String[] calculate(AssetManager assets, String folder, double time, double[] numbers);

    /** android/widget.cpp'nin doldurduğu değerler; anlamları src/widget.hpp'dedir. */
    private static final class State {
        final double[] numbers = new double[20];
        final double now = System.currentTimeMillis() / 1000.0;
        String place, hijri, weekday, kerahat, nextClock;
        final String[] clocks = new String[6];
        final double[] times = new double[7];
        double dayStart, dayEnd, nextTime, refresh;
        int current, next;
        boolean inKerahat;

        static State read(Context context) {
            System.loadLibrary("vakit");
            State s = new State();
            String[] texts = calculate(context.getAssets(), context.getFilesDir().getPath(), s.now, s.numbers);
            if (texts == null) return null;
            s.place = texts[0];
            s.hijri = texts[1];
            s.weekday = texts[2];
            s.kerahat = texts[3];
            s.nextClock = texts[4];
            System.arraycopy(texts, 5, s.clocks, 0, 6);
            s.dayStart = s.numbers[0];
            s.dayEnd = s.numbers[1];
            System.arraycopy(s.numbers, 2, s.times, 0, 7);
            s.current = (int) s.numbers[15];
            s.next = (int) s.numbers[16];
            s.nextTime = s.numbers[17];
            s.refresh = s.numbers[18];
            s.inKerahat = s.numbers[19] != 0;
            return s;
        }

        double kerahatStart(int i) {
            return numbers[9 + 2 * i];
        }

        double kerahatEnd(int i) {
            return numbers[10 + 2 * i];
        }
    }

    // --- Görünüm ---

    /** Bütün düzenler aynı kimlikleri kullanır; düzende bulunmayanı RemoteViews atlar. */
    private static RemoteViews draw(Context context, int layout, State state) {
        String app = context.getPackageName();
        RemoteViews views = new RemoteViews(app, state == null ? R.layout.widget_empty : layout);
        Intent open = new Intent(context, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        views.setOnClickPendingIntent(android.R.id.background, PendingIntent.getActivity(context, 0, open, PendingIntent.FLAG_IMMUTABLE));
        if (state == null) return views;

        String[] names = context.getResources().getStringArray(R.array.vakitler);
        String[] targets = context.getResources().getStringArray(R.array.vakitlere);
        boolean known = state.next >= 0 && !Double.isNaN(state.nextTime);
        views.setTextViewText(R.id.place, state.place);
        views.setTextViewText(R.id.hijri, state.hijri);
        views.setTextViewText(R.id.day, state.weekday + " · " + state.place);
        views.setTextViewText(R.id.next_name, known ? names[state.next] : "");
        views.setTextViewText(R.id.next_target, known ? targets[state.next] : "");
        views.setTextViewText(R.id.next_time, known ? state.nextClock : "--:--");
        views.setViewVisibility(R.id.countdown, known ? View.VISIBLE : View.INVISIBLE);
        long left = (long) (state.nextTime * 1000) - System.currentTimeMillis();
        views.setChronometerCountDown(R.id.countdown, true);
        views.setChronometer(R.id.countdown, SystemClock.elapsedRealtime() + left, null, known);

        if (layout == R.layout.widget_countdown) {
            boolean shown = !state.kerahat.isEmpty();
            views.setViewVisibility(R.id.kerahat, shown ? View.VISIBLE : View.GONE);
            views.setTextViewText(R.id.kerahat, context.getString(state.inKerahat ? R.string.kerahatte : R.string.kerahat, state.kerahat));
            // Kerahati olan vaktin çubuğu: süren, yoksa sıradaki
            int owner = state.current == 1 || state.current == 3 ? state.current : state.next;
            views.setViewVisibility(R.id.bar, shown ? View.VISIBLE : View.GONE);
            if (shown) views.setImageViewBitmap(R.id.bar, bar(context, state, owner, true));
        }
        if (layout == R.layout.widget_colors) views.setImageViewBitmap(R.id.colors, dayColors(context, state));
        int cell = layout == R.layout.widget_agenda ? R.layout.widget_line : R.layout.widget_cell;
        if (layout == R.layout.widget_agenda || layout == R.layout.widget_day || layout == R.layout.widget_colors || layout == R.layout.widget_row) {
            views.removeAllViews(R.id.cells);
            for (int i = 0; i < 6; i++) views.addView(R.id.cells, cell(context, cell, state, i, names[i], layout == R.layout.widget_colors));
        }
        return views;
    }

    private static RemoteViews cell(Context context, int layout, State state, int i, String name, boolean colored) {
        RemoteViews views = new RemoteViews(context.getPackageName(), layout);
        boolean current = i == state.current, next = i == state.next;
        boolean past = !current && !next && state.times[i] <= state.now;
        views.setInt(R.id.cell, "setBackgroundResource", current ? R.drawable.widget_current : 0);
        views.setTextColor(R.id.name, context.getColor(next ? R.color.accent : current ? R.color.text : R.color.dim));
        views.setTextColor(R.id.time, context.getColor(past ? R.color.dim : R.color.text));
        views.setTextViewText(R.id.time, state.clocks[i]);
        if (colored) {
            SpannableString text = new SpannableString("● " + name);
            text.setSpan(new ForegroundColorSpan(context.getColor(COLORS[i])), 0, 1, 0);
            views.setTextViewText(R.id.name, text);
            views.setViewVisibility(R.id.bar, View.GONE);
        } else {
            views.setTextViewText(R.id.name, name);
            views.setImageViewBitmap(R.id.bar, bar(context, state, i, current || next));
        }
        return views;
    }

    // İmsaktan yatsıya, haritadaki renkler (ui/map.cpp)
    private static final int[] COLORS = {R.color.sabah, R.color.kusluk, R.color.ogle, R.color.ikindi, R.color.aksam, R.color.yatsi};

    /** Vaktin çubuğu; kerahat olan kısmı kırmızı. Tek piksel yüksekliktedir, görünüm uzatır. */
    private static Bitmap bar(Context context, State state, int i, boolean bright) {
        final int width = 240;
        Bitmap bitmap = Bitmap.createBitmap(width, 1, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(bitmap);
        canvas.drawColor(context.getColor(bright ? R.color.accent : R.color.bar));
        double start = state.times[i], length = state.times[i + 1] - start;
        Paint paint = new Paint();
        paint.setColor(context.getColor(bright ? R.color.kerahat : R.color.kerahat_dim));
        for (int k = 0; k < 3; k++) {
            double from = state.kerahatStart(k), to = state.kerahatEnd(k);
            if (!(from >= start && to <= start + length && to > from)) continue;
            float right = (float) ((to - start) / length * width);
            // Öğleden önceki on dakika uzun kuşlukta kaybolmasın.
            float left = (float) Math.min((from - start) / length * width, right - 0.05f * width);
            canvas.drawRect(Math.max(0, left), 0, right, 1, paint);
        }
        return bitmap;
    }

    /** Yerel günün 24 saati, Vakitler görünümünün renkleriyle. */
    private static Bitmap dayColors(Context context, State state) {
        final int width = 900, height = 30;
        Bitmap bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(bitmap);
        Path rounded = new Path();
        rounded.addRoundRect(0, 0, width, height, height / 2f, height / 2f, Path.Direction.CW);
        canvas.clipPath(rounded);
        canvas.drawColor(context.getColor(R.color.night));
        double[] t = state.times;
        if (Double.isNaN(t[0])) return bitmap;
        // Yüksek enlemde akşam ve yatsı gece yarısını aşar, günün başı dünün vaktidir; yarının imsakı da bu gece girebilir.
        double yesterdayAksam = t[4] - 86400, yesterdayYatsi = t[5] - 86400;
        double[][] parts = {
            {state.dayStart, yesterdayYatsi}, {state.dayStart, yesterdayAksam}, {state.kerahatStart(2) - 86400, yesterdayAksam},
            {t[0], t[1]}, {t[1], t[2]}, {t[2], t[3]}, {t[3], t[4]}, {t[4], t[5]}, {t[6], state.dayEnd},
            {state.kerahatStart(0), state.kerahatEnd(0)}, {state.kerahatStart(1), state.kerahatEnd(1)}, {state.kerahatStart(2), state.kerahatEnd(2)}};
        int[] colors = {R.color.aksam, R.color.ikindi, R.color.kerahat_ikindi,
            R.color.sabah, R.color.kusluk, R.color.ogle, R.color.ikindi, R.color.aksam, R.color.sabah,
            R.color.kerahat_sabah, R.color.kerahat_sabah, R.color.kerahat_ikindi};
        Paint paint = new Paint();
        for (int i = 0; i < parts.length; i++) {
            if (!(parts[i][1] > parts[i][0])) continue;
            paint.setColor(context.getColor(colors[i]));
            double day = state.dayEnd - state.dayStart;
            canvas.drawRect((float) ((parts[i][0] - state.dayStart) / day * width), 0, (float) ((parts[i][1] - state.dayStart) / day * width), height, paint);
        }
        return bitmap;
    }
}
