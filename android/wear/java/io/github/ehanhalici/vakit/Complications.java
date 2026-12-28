package io.github.ehanhalici.vakit;

import android.app.PendingIntent;
import android.content.Intent;
import androidx.wear.watchface.complications.data.ComplicationData;
import androidx.wear.watchface.complications.data.ComplicationText;
import androidx.wear.watchface.complications.data.ComplicationType;
import androidx.wear.watchface.complications.data.CountDownTimeReference;
import androidx.wear.watchface.complications.data.LongTextComplicationData;
import androidx.wear.watchface.complications.data.PlainComplicationText;
import androidx.wear.watchface.complications.data.RangedValueComplicationData;
import androidx.wear.watchface.complications.data.ShortTextComplicationData;
import androidx.wear.watchface.complications.data.TimeDifferenceComplicationText;
import androidx.wear.watchface.complications.data.TimeDifferenceStyle;
import androidx.wear.watchface.complications.datasource.ComplicationDataSourceService;
import androidx.wear.watchface.complications.datasource.ComplicationDataTimeline;
import androidx.wear.watchface.complications.datasource.ComplicationRequest;
import androidx.wear.watchface.complications.datasource.TimeInterval;
import androidx.wear.watchface.complications.datasource.TimelineEntry;
import java.time.Instant;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.TimeUnit;

/**
 * Kullanılan kadranın küçük alanları. Kadranın verdiği yere göre üç biçimi vardır: süren vaktin ne kadarının geçtiğini
 * gösteren halka, kısa yazı, uzun yazı. Kutucuklar gibi önümüzdeki saatler bir kez verilir.
 */
public abstract class Complications extends ComplicationDataSourceService {
    /** Sıradaki vaktin saati */
    public static final class Next extends Complications {
        @Override
        ComplicationText text(String clock, double time, String pattern) {
            return plain(pattern.replace("^1", clock));
        }
    }

    /** Sıradaki vakte kalan süre, "1:24" */
    public static final class Left extends Complications {
        @Override
        ComplicationText text(String clock, double time, String pattern) {
            return new TimeDifferenceComplicationText.Builder(TimeDifferenceStyle.STOPWATCH, new CountDownTimeReference(Instant.ofEpochMilli((long) (time * 1000))))
                    .setMinimumTimeUnit(TimeUnit.MINUTES).setText(pattern).build();
        }
    }

    /** Alanın gösterdiği; `pattern` içindeki ^1 yerine geçer. */
    abstract ComplicationText text(String clock, double time, String pattern);

    private static final double SPAN = 30 * 3600;
    private static final double STEP = 15 * 60;  // halkanın ilerleme aralığı

    static ComplicationText plain(String value) {
        return new PlainComplicationText.Builder(value).build();
    }

    @Override
    public void onComplicationRequest(ComplicationRequest request, ComplicationRequestListener listener) {
        ComplicationType type = request.getComplicationType();
        try {
            List<State> states = State.read(this, SPAN);
            if (states.isEmpty()) {
                ComplicationText choose = plain(getString(R.string.choose_place));
                listener.onComplicationData(build(type, choose, null, choose, choose, 0));
                return;
            }
            ComplicationData first = null;
            List<TimelineEntry> entries = new ArrayList<>();
            for (State s : states) {
                for (double from = s.now, to; from < s.refresh; from = to) {
                    to = type == ComplicationType.RANGED_VALUE ? Math.min(from + STEP, s.refresh) : s.refresh;
                    ComplicationData data = data(type, s, from);
                    if (first == null) first = data(type, s, from);  // listedekinden ayrı nesne olmalı, yoksa kitaplık kendi içinde döner
                    Instant start = Instant.ofEpochSecond((long) from), end = Instant.ofEpochSecond((long) to);
                    if (start.isBefore(end)) entries.add(new TimelineEntry(new TimeInterval(start, end), data));
                }
            }
            listener.onComplicationDataTimeline(first == null ? null : new ComplicationDataTimeline(first, entries));
        } catch (android.os.RemoteException error) {
            android.util.Log.w("vakit", "kadran alanı", error);
        }
    }

    /** Kadranın alan seçerken gösterdiği örnek */
    @Override
    public ComplicationData getPreviewData(ComplicationType type) {
        String name = getResources().getStringArray(R.array.vakitler)[3];
        ComplicationText shown = plain(this instanceof Left ? "1:24" : "16:06");
        return build(type, shown, plain(name), plain(name + " " + (this instanceof Left ? "1:24" : "16:06")), plain(name), 52);
    }

    private ComplicationData data(ComplicationType type, State s, double at) {
        if (Double.isNaN(s.nextTime)) return build(type, plain("--:--"), null, plain("--:--"), plain(s.place), 0);
        String name = getResources().getStringArray(R.array.vakitler)[s.next];
        double start = s.current < 0 ? at : s.times[s.current];
        while (start > at) start -= 86400;  // dünden süren vakit
        double passed = (at - start) / (s.nextTime - start) * 100;
        return build(type, text(s.nextClock, s.nextTime, "^1"), plain(name), text(s.nextClock, s.nextTime, name + " ^1"),
                text(s.nextClock, s.nextTime, name + " ^1"), (float) Math.max(0, Math.min(100, passed)));
    }

    private ComplicationData build(ComplicationType type, ComplicationText text, ComplicationText title, ComplicationText line, ComplicationText description, float passed) {
        PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class), PendingIntent.FLAG_IMMUTABLE);
        if (type == ComplicationType.RANGED_VALUE) {
            return new RangedValueComplicationData.Builder(passed, 0, 100, description).setText(text).setTitle(title).setTapAction(open).build();
        }
        if (type == ComplicationType.LONG_TEXT) return new LongTextComplicationData.Builder(line, description).setTapAction(open).build();
        if (type == ComplicationType.SHORT_TEXT) return new ShortTextComplicationData.Builder(text, description).setTitle(title).setTapAction(open).build();
        return null;
    }
}
