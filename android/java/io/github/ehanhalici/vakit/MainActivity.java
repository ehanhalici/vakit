package io.github.ehanhalici.vakit;

import android.Manifest;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.Configuration;
import android.os.Bundle;
import android.view.View;
import androidx.annotation.Keep;
import androidx.core.graphics.Insets;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowCompat;
import androidx.core.view.WindowInsetsCompat;
import androidx.core.view.WindowInsetsControllerCompat;
import com.google.androidgamesdk.GameActivity;

/** Arayüzün tamamı C++'tadır (android/main.cpp); burada yalnız çizim alanının sınırları belirlenir. */
public final class MainActivity extends GameActivity {
    static {
        System.loadLibrary("vakit");
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        mSurfaceView.setDefaultFocusHighlightEnabled(false);  // dokunmadan açılınca ekran beyazlaşmasın
        // Sistem çubukları, çentik ve klavye çizim alanının dışında kalır; oraları temanın zemini doldurur.
        WindowCompat.setDecorFitsSystemWindows(getWindow(), false);
        View content = findViewById(android.R.id.content);
        ViewCompat.setOnApplyWindowInsetsListener(content, (view, insets) -> {
            Insets edge = insets.getInsets(WindowInsetsCompat.Type.systemBars()
                    | WindowInsetsCompat.Type.displayCutout() | WindowInsetsCompat.Type.ime());
            view.setPadding(edge.left, edge.top, edge.right, edge.bottom);
            return insets;
        });
        showStatusBar(getResources().getConfiguration());
    }

    private static native void setAlarmObstacle(int obstacle);

    /** Uygulama arkadayken izin değişmiş, bir alarm kaçmış olabilir. */
    @Override
    protected void onResume() {
        super.onResume();
        Context context = getApplicationContext();
        new Thread(() -> {
            Alarm.check(context);
            setAlarmObstacle(Alarm.obstacle(context));
        }).start();
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        setAlarmObstacle(Alarm.obstacle(this));
    }

    /** Alarmlar veya onları değiştiren yer kaydedildi; android/main.cpp kendi iş parçacığından çağırır. */
    @Keep
    void alarmsChanged(boolean any) {
        Alarm.update(getApplicationContext(), true);
        SharedPreferences saved = getSharedPreferences("alarm", MODE_PRIVATE);
        if (!any || Alarm.permitted(this) || saved.getBoolean("asked", false)) return;
        saved.edit().putBoolean("asked", true).apply();
        runOnUiThread(() -> requestPermissions(new String[] {Manifest.permission.POST_NOTIFICATIONS}, 1));
    }

    /** Yer veya ayar değişmiş olabilir. */
    @Override
    protected void onStop() {
        super.onStop();
        Context context = getApplicationContext();
        new Thread(() -> Widget.refresh(context)).start();
    }

    @Override
    public void onConfigurationChanged(Configuration configuration) {
        super.onConfigurationChanged(configuration);
        showStatusBar(configuration);
    }

    /** Telefon yan tutulunca yükseklik azdır; durum çubuğu gizlenir, kenardan kaydırınca görünür. */
    private void showStatusBar(Configuration configuration) {
        WindowInsetsControllerCompat bars = WindowCompat.getInsetsController(getWindow(), getWindow().getDecorView());
        bars.setSystemBarsBehavior(WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        if (configuration.screenHeightDp < 480) {
            bars.hide(WindowInsetsCompat.Type.statusBars());
        } else {
            bars.show(WindowInsetsCompat.Type.statusBars());
        }
    }
}
