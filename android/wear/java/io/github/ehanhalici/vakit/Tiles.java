package io.github.ehanhalici.vakit;

import static androidx.wear.protolayout.DimensionBuilders.dp;
import static androidx.wear.protolayout.DimensionBuilders.expand;
import static androidx.wear.protolayout.DimensionBuilders.sp;

import android.content.Context;
import android.graphics.Bitmap;
import androidx.concurrent.futures.CallbackToFutureAdapter;
import androidx.wear.protolayout.ActionBuilders;
import androidx.wear.protolayout.ColorBuilders;
import androidx.wear.protolayout.DeviceParametersBuilders.DeviceParameters;
import androidx.wear.protolayout.DimensionBuilders.AngularLayoutConstraint;
import androidx.wear.protolayout.DimensionBuilders.DegreesProp;
import androidx.wear.protolayout.LayoutElementBuilders;
import androidx.wear.protolayout.LayoutElementBuilders.Arc;
import androidx.wear.protolayout.LayoutElementBuilders.ArcAdapter;
import androidx.wear.protolayout.LayoutElementBuilders.ArcLine;
import androidx.wear.protolayout.LayoutElementBuilders.Box;
import androidx.wear.protolayout.LayoutElementBuilders.Column;
import androidx.wear.protolayout.LayoutElementBuilders.LayoutElement;
import androidx.wear.protolayout.LayoutElementBuilders.Row;
import androidx.wear.protolayout.LayoutElementBuilders.Text;
import androidx.wear.protolayout.ModifiersBuilders;
import androidx.wear.protolayout.ModifiersBuilders.Modifiers;
import androidx.wear.protolayout.ResourceBuilders;
import androidx.wear.protolayout.ResourceBuilders.Resources;
import androidx.wear.protolayout.TimelineBuilders.TimeInterval;
import androidx.wear.protolayout.TimelineBuilders.Timeline;
import androidx.wear.protolayout.TimelineBuilders.TimelineEntry;
import androidx.wear.protolayout.TypeBuilders.StringLayoutConstraint;
import androidx.wear.protolayout.TypeBuilders.StringProp;
import androidx.wear.protolayout.expression.DynamicBuilders.DynamicFloat;
import androidx.wear.protolayout.expression.DynamicBuilders.DynamicInstant;
import androidx.wear.protolayout.expression.DynamicBuilders.DynamicInt32;
import androidx.wear.protolayout.expression.DynamicBuilders.DynamicString;
import androidx.wear.tiles.RequestBuilders.ResourcesRequest;
import androidx.wear.tiles.RequestBuilders.TileRequest;
import androidx.wear.tiles.TileBuilders.Tile;
import androidx.wear.tiles.TileService;
import com.google.common.util.concurrent.ListenableFuture;
import java.io.ByteArrayOutputStream;
import java.time.Instant;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.TreeSet;
import java.util.concurrent.Callable;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Akıllı saatin kutucukları. Önümüzdeki 30 saatin bütün görünüşleri bir kez verilir: hangisinin ne zaman geçerli
 * olduğunu saat bilir, kalan süreyi ve halkaları da kendisi işletir. Uygulama arada hiç çalışmaz.
 */
public abstract class Tiles extends TileService {
    /** Kalan süre büyük; halka, süren vakit ilerledikçe dolar. */
    public static final class Countdown extends Tiles {
        @Override
        double[] changes(State s) {
            return hourChanges(s);
        }

        @Override
        LayoutElement draw(Brush b, State s, double from) {
            Box.Builder screen = b.screen();
            if (!Double.isNaN(s.nextTime)) ring(b, s, from, screen);
            Column.Builder lines = new Column.Builder();
            lines.addContent(b.text(b.targets[s.next], 18, R.color.dim, 400));
            lines.addContent(b.large(s, from, 48));
            lines.addContent(b.text(s.nextClock, 25, R.color.accent, 400));
            screen.addContent(lines.build());
            if (s.inKerahat) screen.addContent(b.below("kerahat", 14, 178));
            return screen.build();
        }

        /** Süren vakit baştan sona bir turdur; kerahat olan kısmı kırmızı, geçmemiş kısmı sönüktür. */
        private static void ring(Brush b, State s, double from, Box.Builder screen) {
            double start = s.current < 0 ? from : s.times[s.current], end = s.nextTime;
            while (start > from) start -= 86400;  // dünden süren vakit
            double turn = 360 / (end - start);
            List<double[]> pieces = new ArrayList<>();  // baş, son, kerahat mi
            double at = start;
            for (int k = 0; k < 3; k++) {
                for (int day = -1; day <= 1; day++) {
                    double a = s.kerahatStart(k) + day * 86400, z = s.kerahatEnd(k) + day * 86400;
                    if (!(z > a && a >= at - 1 && z <= end + 1)) continue;
                    if (a > at + 1) pieces.add(new double[] {at, a, 0});
                    pieces.add(new double[] {a, z, 1});
                    at = z;
                }
            }
            if (end > at + 1) pieces.add(new double[] {at, end, 0});
            float thick = 9;
            for (double[] p : pieces) {
                screen.addContent(b.arc((p[0] - start) * turn, (p[1] - p[0]) * turn, thick, 4, p[2] != 0 ? R.color.ring_kerahat : R.color.ring));
            }
            for (double[] p : pieces) {
                int color = p[2] != 0 ? R.color.kerahat : R.color.accent;
                if (p[1] <= from + 1) {
                    screen.addContent(b.arc((p[0] - start) * turn, (p[1] - p[0]) * turn, thick, 4, color));
                } else if (p[0] <= from + 1) {
                    screen.addContent(b.growing((p[0] - start) * turn, p[0], p[1], turn, from, thick, 4, color));
                }
            }
        }
    }

    /** 24 saat vakitlerin renkleriyle; öğle üstte, gece yarısı altta. Beyaz nokta şu andır. */
    public static final class Day extends Tiles {
        @Override
        LayoutElement draw(Brush b, State s, double from) {
            Box.Builder screen = b.screen();
            double turn = 360 / (s.dayEnd - s.dayStart);
            screen.addContent(b.arc(0, 360, 13, 3, R.color.night));
            for (State.Part part : s.dayParts()) {
                screen.addContent(b.arc(180 + (part.from - s.dayStart) * turn, (part.to - part.from) * turn, 13, 3, part.color));
            }
            screen.addContent(b.marker(s.dayStart, turn, from));
            boolean known = !Double.isNaN(s.nextTime);
            Column.Builder lines = new Column.Builder();
            lines.addContent(b.text(known ? b.names[s.next] : "", 18, R.color.dim, 400));
            lines.addContent(b.text(s.nextClock, 56, R.color.text, 400));
            if (known) lines.addContent(b.left(s, from, " kaldı", 17));
            screen.addContent(lines.build());
            if (s.inKerahat) screen.addContent(b.below("kerahat", 14, 178));
            return screen.build();
        }
    }

    /** Altı vakit alt alta; sıradaki vurgulu, geçenler sönük, kerahatteki kırmızı. */
    public static final class Agenda extends Tiles {
        @Override
        LayoutElement draw(Brush b, State s, double from) {
            Column.Builder lines = new Column.Builder();
            for (int i = 0; i < 6; i++) {
                boolean next = i == s.next, kerahat = s.inKerahat && i == s.current, past = !next && s.times[i] <= from;
                int name = kerahat ? R.color.kerahat : next ? R.color.accent : past ? R.color.dim : R.color.text;
                int time = kerahat ? R.color.kerahat : past ? R.color.dim : R.color.text;
                Row row = new Row.Builder().setVerticalAlignment(LayoutElementBuilders.VERTICAL_ALIGN_CENTER)
                        .addContent(b.side(b.text(b.names[i], 17, name, 400), 86, LayoutElementBuilders.HORIZONTAL_ALIGN_START))
                        .addContent(b.side(b.text(s.clocks[i], 19, time, next ? 500 : 400), 67, LayoutElementBuilders.HORIZONTAL_ALIGN_END))
                        .build();
                lines.addContent(b.line(row, next));
            }
            return b.screen().addContent(lines.build()).build();
        }
    }

    /** Güneş'in gün içindeki yüksekliği, vakitlerin renkleriyle; altta sıradaki vakit ve kalan süre. Gece Güneş görünmez. */
    public static final class Horizon extends Tiles {
        private static final int STEPS = 60;  // Güneş yolu bu kadar adımda alır; bir adım 3 dp

        @Override
        LayoutElement draw(Brush b, State s, double from) {
            SunPath path = SunPath.of(b.context, s, from);
            Box.Builder screen = b.screen();
            if (path != null) screen.addContent(b.top(b.picture(path.id(from), SunPath.WIDTH, SunPath.HEIGHT), SunPath.TOP));
            screen.addContent(b.top(b.rule(197), SunPath.TOP + SunPath.HEIGHT));
            if (path != null && path.up(from)) {
                screen.addContent(b.sun(path.x(from), path.y(from)));
            }
            Row name = new Row.Builder().addContent(b.text(b.names[s.next] + " ", 17, R.color.dim, 400)).addContent(b.text(s.nextClock, 17, R.color.accent, 400)).build();
            return screen.addContent(b.top(name, 121)).addContent(b.top(b.large(s, from, 40), 141))
                    .addContent(b.top(b.text(s.inKerahat ? "kerahat" : "kaldı", 14, s.inKerahat ? R.color.kerahat : R.color.dim, 400), 186)).build();
        }

        @Override
        double[] changes(State s) {
            TreeSet<Double> changes = new TreeSet<>();
            for (double change : hourChanges(s)) changes.add(change);
            SunPath path = SunPath.of(this, s, s.now);
            if (path != null && path.up(s.now)) {
                double step = (path.set - path.rise) / STEPS;
                for (double at = path.rise + Math.ceil((s.now - path.rise) / step) * step; at < s.refresh; at += step) changes.add(at);
            }
            return changes.stream().mapToDouble(Double::doubleValue).toArray();
        }

        /** Resimler yalnız günler, yer veya yöntem değişince yeniden istenir. */
        @Override
        String version(List<State> states) {
            StringBuilder days = new StringBuilder();
            for (State s : states) days.append(s.place).append(Arrays.toString(s.times));
            return Integer.toHexString(days.toString().hashCode());
        }

        @Override
        void resources(Resources.Builder resources, DeviceParameters device) {
            Set<String> added = new HashSet<>();
            for (State s : State.read(this, SPAN)) {
                SunPath path = SunPath.of(this, s, s.now);
                if (path == null || !added.add(path.id(s.now))) continue;
                float scale = Math.min(device.getScreenWidthDp(), device.getScreenHeightDp()) / 225f * device.getScreenDensity();
                Bitmap bitmap = path.draw(this, scale, path.up(s.now));
                ByteArrayOutputStream png = new ByteArrayOutputStream();
                bitmap.compress(Bitmap.CompressFormat.PNG, 100, png);
                resources.addIdToImageMapping(path.id(s.now), new ResourceBuilders.ImageResource.Builder().setInlineResource(
                        new ResourceBuilders.InlineImageResource.Builder().setData(png.toByteArray())
                                .setWidthPx(bitmap.getWidth()).setHeightPx(bitmap.getHeight()).setFormat(ResourceBuilders.IMAGE_FORMAT_UNDEFINED).build()).build());
            }
        }
    }

    /** Durumların belirlediği resimlerin sürümü */
    String version(List<State> states) {
        return "0";
    }

    void resources(Resources.Builder resources, DeviceParameters device) {}

    /** Görünüşü `from` anında başlayan ekran. */
    abstract LayoutElement draw(Brush brush, State state, double from);

    /** Durum değişmeden de görünüşün değiştiği anlar. */
    double[] changes(State state) {
        return new double[0];
    }

    /** Büyük yazılan kalan süre için: saat düşerken ve son on dakikada yerleşim değişir ("sa" kalkar, tek hane ortalanır). */
    static double[] hourChanges(State s) {
        List<Double> changes = new ArrayList<>();
        for (int hours = (int) ((s.nextTime - s.now) / 3600) + 1; hours > 0; hours--) changes.add(s.nextTime - hours * 3600 + 60);
        changes.add(s.nextTime - 9 * 60);
        return changes.stream().mapToDouble(Double::doubleValue).toArray();
    }

    private static final double SPAN = 30 * 3600;
    private static final long FRESH = 12 * 3600 * 1000L;
    private static final ExecutorService WORKER = Executors.newSingleThreadExecutor();

    @Override
    protected ListenableFuture<Tile> onTileRequest(TileRequest request) {
        return later(() -> tile(request.getDeviceConfiguration()));
    }

    @Override
    protected ListenableFuture<Resources> onTileResourcesRequest(ResourcesRequest request) {
        return later(() -> {
            Resources.Builder resources = new Resources.Builder().setVersion(request.getVersion());
            resources(resources, request.getDeviceConfiguration());
            return resources.build();
        });
    }

    private static <T> ListenableFuture<T> later(Callable<T> work) {
        return CallbackToFutureAdapter.getFuture(completer -> {
            WORKER.execute(() -> {
                try {
                    completer.set(work.call());
                } catch (Exception error) {
                    completer.setException(error);
                }
            });
            return "kutucuk";
        });
    }

    private Tile tile(DeviceParameters device) {
        Brush brush = new Brush(this, device);
        List<State> states = State.read(this, SPAN);
        Timeline.Builder timeline = new Timeline.Builder();
        if (states.isEmpty()) timeline.addTimelineEntry(TimelineEntry.fromLayoutElement(brush.choosePlace()));
        for (State s : states) {
            double from = s.now;
            double[] changes = Double.isNaN(s.nextTime) ? new double[0] : changes(s);
            for (int i = 0; i <= changes.length; i++) {
                double to = i < changes.length ? changes[i] : s.refresh;
                if (to <= from || to > s.refresh) continue;
                timeline.addTimelineEntry(new TimelineEntry.Builder()
                        .setLayout(LayoutElementBuilders.Layout.fromLayoutElement(Double.isNaN(s.nextTime) ? brush.unknown(s) : draw(brush, s, from)))
                        .setValidity(new TimeInterval.Builder().setStartMillis((long) (from * 1000)).setEndMillis((long) (to * 1000)).build())
                        .build());
                from = to;
            }
        }
        return new Tile.Builder().setResourcesVersion(version(states)).setFreshnessIntervalMillis(FRESH).setTileTimeline(timeline.build()).build();
    }

    // --- Kalan süre: uygulamadaki gibi, süren dakika da sayılır ---

    static int minutesLeft(State s, double at) {
        return (int) Math.max(1, Math.ceil((s.nextTime - at) / 60 - 1e-6));
    }

    static DynamicInt32 dynamicMinutes(State s) {
        DynamicInt32 minutes = DynamicInstant.platformTimeWithSecondsPrecision()
                .durationUntil(DynamicInstant.withSecondsPrecision(Instant.ofEpochSecond(Math.round(s.nextTime))))
                .toIntSeconds().plus(59).div(60);
        // Saat, açık duran kutucuğu dakikada en çok bir kez değiştirir; vakit o arada girdiyse 0'da bekler.
        return DynamicInt32.onCondition(minutes.gt(0)).use(minutes).elseUse(0);
    }

    /** Ekrana göre ölçekli çizim parçaları. Ölçüler 225 dp'lik ekran içindir. */
    static final class Brush {
        final Context context;
        final String[] names, targets;
        private final float scale, textScale;

        Brush(Context context, DeviceParameters device) {
            this.context = context;
            names = context.getResources().getStringArray(R.array.vakitler);
            targets = context.getResources().getStringArray(R.array.vakitlere);
            scale = Math.min(device.getScreenWidthDp(), device.getScreenHeightDp()) / 225f;
            // Yerleşim yuvarlağa göre ölçülüdür; saatin yazı ayarı ancak biraz büyütebilir.
            float font = device.getFontScale() > 0 ? device.getFontScale() : 1;
            textScale = scale * Math.min(font, 1.06f) / font;
        }

        private ColorBuilders.ColorProp color(int id) {
            return ColorBuilders.argb(context.getColor(id));
        }

        /** Bütün ekran; dokununca uygulama açılır. */
        Box.Builder screen() {
            ActionBuilders.LaunchAction open = new ActionBuilders.LaunchAction.Builder().setAndroidActivity(new ActionBuilders.AndroidActivity.Builder()
                    .setPackageName(context.getPackageName()).setClassName(MainActivity.class.getName()).build()).build();
            return new Box.Builder().setWidth(expand()).setHeight(expand())
                    .setModifiers(new Modifiers.Builder().setClickable(new ModifiersBuilders.Clickable.Builder().setId("ac").setOnClick(open).build()).build());
        }

        private Text.Builder styled(float size, int color, int weight) {
            return new Text.Builder().setMaxLines(1).setFontStyle(new LayoutElementBuilders.FontStyle.Builder()
                    .setSize(sp(size * textScale)).setColor(color(color)).setWeight(weight).build());
        }

        Text text(String value, float size, int color, int weight) {
            return styled(size, color, weight).setText(value).build();
        }

        /** Kendi kendine değişen yazı; `widest` kadar yer tutar. Çok eski saatte `value` görünür. */
        private Text dynamic(String value, DynamicString changing, String widest, float size, int color, int align) {
            return styled(size, color, 400).setText(new StringProp.Builder(value).setDynamicValue(changing).build())
                    .setLayoutConstraintsForDynamicText(new StringLayoutConstraint.Builder(widest).setAlignment(align).build()).build();
        }

        private Text number(String value, DynamicString changing, String widest, float size) {
            return dynamic(value, changing, widest, size, R.color.text, LayoutElementBuilders.TEXT_ALIGN_END);
        }

        /** "1 sa 24 dk", sayılar büyük. */
        LayoutElement large(State s, double from, float size) {
            int minutes = minutesLeft(s, from);
            DynamicInt32 left = dynamicMinutes(s);
            Row.Builder row = new Row.Builder().setVerticalAlignment(LayoutElementBuilders.VERTICAL_ALIGN_BOTTOM);
            if (minutes >= 60) {
                row.addContent(text(String.valueOf(minutes / 60), size, R.color.text, 400));
                row.addContent(unit(" sa ", size));
            }
            boolean single = minutes < 10;
            row.addContent(number(String.valueOf(minutes % 60), left.rem(60).format(), single ? "0" : "00", size));
            row.addContent(unit(" dk", size));
            return row.build();
        }

        /** Büyük sayının yanındaki birim; alt çizgileri tutsun diye altta boşluk bırakılır. */
        private LayoutElement unit(String value, float size) {
            return new Box.Builder().addContent(text(value, size * 0.52f, R.color.dim, 400))
                    .setModifiers(new Modifiers.Builder().setPadding(new ModifiersBuilders.Padding.Builder().setBottom(dp(size * 0.13f * scale)).build()).build()).build();
        }

        /** "1 sa 24 dk" ve ardından `end`. */
        Text left(State s, double from, String end, float size) {
            int minutes = minutesLeft(s, from);
            DynamicInt32 left = dynamicMinutes(s);
            DynamicString text = DynamicString.onCondition(left.gte(60))
                    .use(left.div(60).format().concat(DynamicString.constant(" sa ")).concat(left.rem(60).format()).concat(DynamicString.constant(" dk" + end)))
                    .elseUse(left.format().concat(DynamicString.constant(" dk" + end)));
            String now = (minutes >= 60 ? minutes / 60 + " sa " : "") + minutes % 60 + " dk" + end;
            return dynamic(now, text, "00 sa 00 dk" + end, size, R.color.accent, LayoutElementBuilders.TEXT_ALIGN_CENTER);
        }

        /** Yatayda ortada, `y` yüksekliğinde kırmızı yazı. */
        LayoutElement below(String value, float size, float y) {
            return new Box.Builder().setWidth(expand()).setHeight(expand()).setVerticalAlignment(LayoutElementBuilders.VERTICAL_ALIGN_TOP)
                    .addContent(text(value, size, R.color.kerahat, 400))
                    .setModifiers(new Modifiers.Builder().setPadding(new ModifiersBuilders.Padding.Builder().setTop(dp((y - size * 0.6f) * scale)).build()).build())
                    .build();
        }

        LayoutElement side(LayoutElement content, float width, int align) {
            return new Box.Builder().setWidth(dp(width * scale)).setHorizontalAlignment(align).addContent(content).build();
        }

        LayoutElement line(LayoutElement content, boolean marked) {
            Box.Builder box = new Box.Builder().setWidth(dp(179 * scale)).setHeight(dp(26.5f * scale)).addContent(content);
            if (marked) {
                box.setModifiers(new Modifiers.Builder().setBackground(new ModifiersBuilders.Background.Builder().setColor(color(R.color.marked))
                        .setCorner(new ModifiersBuilders.Corner.Builder().setRadius(dp(13.25f * scale)).build()).build()).build());
            }
            return box.build();
        }

        private LayoutElement inset(LayoutElement content, float margin) {
            return new Box.Builder().setWidth(expand()).setHeight(expand()).addContent(content)
                    .setModifiers(new Modifiers.Builder().setPadding(new ModifiersBuilders.Padding.Builder().setAll(dp(margin * scale)).build()).build()).build();
        }

        private ArcLine.Builder stroke(float thick, int color) {
            return new ArcLine.Builder().setThickness(dp(thick * scale)).setColor(color(color)).setStrokeCap(LayoutElementBuilders.STROKE_CAP_BUTT);
        }

        private LayoutElement anchored(double angle, ArcLine line, float margin) {
            return inset(new Arc.Builder().setAnchorAngle(degrees(angle)).setAnchorType(LayoutElementBuilders.ARC_ANCHOR_START).addContent(line).build(), margin);
        }

        private static DegreesProp degrees(double angle) {
            return new DegreesProp.Builder((float) angle).build();
        }

        /** `angle`dan başlayan yay; 0 üsttedir, saat yönünde. */
        LayoutElement arc(double angle, double length, float thick, float margin, int color) {
            return anchored(angle, stroke(thick, color).setLength(degrees(length)).build(), margin);
        }

        private static DynamicFloat secondsSince(double start) {
            return DynamicInstant.withSecondsPrecision(Instant.ofEpochSecond(Math.round(start)))
                    .durationUntil(DynamicInstant.platformTimeWithSecondsPrecision()).toIntSeconds().asFloat();
        }

        /** `start`tan şu ana uzanan yay; saniyede `turn` derece büyür, `end`de durur. */
        LayoutElement growing(double angle, double start, double end, double turn, double from, float thick, float margin, int color) {
            float most = (float) ((end - start) * turn);
            DegreesProp length = new DegreesProp.Builder((float) Math.min(most, (from - start) * turn)).setDynamicValue(secondsSince(start).times((float) turn)).build();
            return anchored(angle, stroke(thick, color).setLength(length).setLayoutConstraintsForDynamicLength(
                    new AngularLayoutConstraint.Builder(most).setAngularAlignment(LayoutElementBuilders.ANGULAR_ALIGNMENT_START).build()).build(), margin);
        }

        /** Günün halkasında şu anı gösteren beyaz nokta. */
        LayoutElement marker(double dayStart, double turn, double from) {
            DegreesProp angle = new DegreesProp.Builder((float) (180 + (from - dayStart) * turn))
                    .setDynamicValue(secondsSince(dayStart).times((float) turn).plus(180f)).build();
            LayoutElement dot = disc(19, android.R.color.black, disc(14, android.R.color.white, null));
            return new Arc.Builder().setAnchorAngle(angle).setAnchorType(LayoutElementBuilders.ARC_ANCHOR_CENTER)
                    .addContent(new ArcAdapter.Builder().setContent(dot).build()).build();
        }

        /** Merkezi (x, y)'de olan güneş ve çevresindeki ışık */
        LayoutElement sun(float x, float y) {
            float glow = 44;
            LayoutElement light = disc(glow, R.color.glow_far, disc(glow * 0.73f, R.color.glow_near, disc(23, android.R.color.black, disc(19, R.color.sun, null))));
            return new Box.Builder().setWidth(expand()).setHeight(expand()).setVerticalAlignment(LayoutElementBuilders.VERTICAL_ALIGN_TOP)
                    .setHorizontalAlignment(LayoutElementBuilders.HORIZONTAL_ALIGN_START).addContent(light)
                    .setModifiers(new Modifiers.Builder().setPadding(new ModifiersBuilders.Padding.Builder()
                            .setStart(dp((x - glow / 2) * scale)).setTop(dp((y - glow / 2) * scale)).build()).build()).build();
        }

        LayoutElement picture(String id, float width, float height) {
            return new LayoutElementBuilders.Image.Builder().setResourceId(id).setWidth(dp(width * scale)).setHeight(dp(height * scale))
                    .setContentScaleMode(LayoutElementBuilders.CONTENT_SCALE_MODE_FILL_BOUNDS).build();
        }

        /** Yatayda ortalı, üstü `y`de */
        LayoutElement top(LayoutElement content, float y) {
            return new Box.Builder().setWidth(expand()).setHeight(expand()).setVerticalAlignment(LayoutElementBuilders.VERTICAL_ALIGN_TOP).addContent(content)
                    .setModifiers(new Modifiers.Builder().setPadding(new ModifiersBuilders.Padding.Builder().setTop(dp(y * scale)).build()).build()).build();
        }

        LayoutElement rule(float width) {
            return new Box.Builder().setWidth(dp(width * scale)).setHeight(dp(1)).setModifiers(new Modifiers.Builder()
                    .setBackground(new ModifiersBuilders.Background.Builder().setColor(color(R.color.horizon)).build()).build()).build();
        }

        private LayoutElement disc(float size, int color, LayoutElement content) {
            Box.Builder box = new Box.Builder().setWidth(dp(size * scale)).setHeight(dp(size * scale))
                    .setModifiers(new Modifiers.Builder().setBackground(new ModifiersBuilders.Background.Builder().setColor(color(color))
                            .setCorner(new ModifiersBuilders.Corner.Builder().setRadius(dp(size / 2 * scale)).build()).build()).build());
            if (content != null) box.addContent(content);
            return box.build();
        }

        LayoutElement choosePlace() {
            return screen().addContent(text(context.getString(R.string.choose_place), 24, R.color.accent, 500)).build();
        }

        /** Kutupta vaktin tanımsız olduğu gün. */
        LayoutElement unknown(State s) {
            return screen().addContent(new Column.Builder().addContent(text(s.place, 18, R.color.dim, 400))
                    .addContent(text("--:--", 48, R.color.text, 400)).build()).build();
        }
    }
}
