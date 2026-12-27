package io.github.ehanhalici.vakit.benchmark;

import android.app.Activity;
import android.appwidget.AppWidgetHost;
import android.appwidget.AppWidgetManager;
import android.content.ComponentName;
import android.content.Intent;
import android.graphics.Color;
import android.os.Bundle;
import android.os.Handler;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;

/**
 * Karşılaştırmanın değişmeyen zemini: boş ya da yedi widget'ın durduğu bir ekran. Kullanıcının ana ekranına
 * dokunmadan, widget'lar sistemin gerçek yolundan (AppWidgetHost) çalışır.
 */
public final class Screen extends Activity {
    // Satırlar ve yükseklik payları; hepsi ekrana sığar.
    private static final String[][] ROWS = {{"Clock", "Countdown"}, {"Strip"}, {"Row"}, {"Day"}, {"Agenda"}, {"Colors"}};
    private static final int[] WEIGHTS = {13, 6, 7, 11, 12, 12};

    private final Handler handler = new Handler();
    private AppWidgetHost host;
    private AppWidgetManager manager;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        host = new AppWidgetHost(this, 1);
        manager = AppWidgetManager.getInstance(this);
        onNewIntent(getIntent());
    }

    @Override
    protected void onDestroy() {
        host.stopListening();
        super.onDestroy();
    }

    @Override
    protected void onNewIntent(Intent intent) {
        String action = intent.getStringExtra("do");
        if ("widgets".equals(action)) showWidgets(ROWS, WEIGHTS);
        else if ("widget".equals(action)) showWidgets(new String[][] {{"Countdown"}}, new int[] {1});
        else if ("refresh".equals(action)) refresh(intent.getIntExtra("count", 1), intent.getIntExtra("every", 1000));
        else if (!"stay".equals(action)) clear();
    }

    private LinearLayout clear() {
        host.deleteHost();  // dinleyeni de siler
        host.startListening();
        LinearLayout all = new LinearLayout(this);
        all.setOrientation(LinearLayout.VERTICAL);
        all.setBackgroundColor(Color.rgb(24, 30, 44));
        setContentView(all);
        return all;
    }

    private void showWidgets(String[][] rows, int[] weights) {
        LinearLayout all = clear();
        int gap = Math.round(5 * getResources().getDisplayMetrics().density);
        for (int i = 0; i < rows.length; i++) {
            LinearLayout row = new LinearLayout(this);
            all.addView(row, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, weights[i]));
            for (String kind : rows[i]) {
                FrameLayout cell = new FrameLayout(this);
                cell.setPadding(gap, gap, gap, gap);
                row.addView(cell, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1));
                int id = bind(kind);
                cell.addView(host.createView(this, id, manager.getAppWidgetInfo(id)));
            }
        }
    }

    private int bind(String kind) {
        int id = host.allocateAppWidgetId();
        ComponentName provider = new ComponentName("io.github.ehanhalici.vakit", "io.github.ehanhalici.vakit.Widget$" + kind);
        if (!manager.bindAppWidgetIdIfAllowed(id, provider)) throw new IllegalStateException("widget eklenemedi: " + kind);
        return id;
    }

    /** Fazladan bir widget eklemek, sistemin uygulamadan bütün widget'ları bir kez yeniletmesine yeter. */
    private void refresh(int count, int every) {
        if (count == 0) return;
        int id = bind("Clock");
        handler.postDelayed(() -> {
            host.deleteAppWidgetId(id);
            refresh(count - 1, every);
        }, every);
    }
}
