package io.github.ehanhalici.vakit;

import android.content.Context;
import android.content.res.Configuration;
import android.os.Bundle;
import android.view.View;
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
