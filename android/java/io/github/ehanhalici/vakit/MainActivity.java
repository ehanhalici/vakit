package io.github.ehanhalici.vakit;

import android.Manifest;
import android.content.ActivityNotFoundException;
import android.content.ContentUris;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.database.Cursor;
import android.media.MediaExtractor;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.MediaStore;
import android.provider.OpenableColumns;
import android.util.Log;
import android.view.View;
import androidx.annotation.Keep;
import androidx.core.graphics.Insets;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowCompat;
import androidx.core.view.WindowInsetsCompat;
import androidx.core.view.WindowInsetsControllerCompat;
import com.google.androidgamesdk.GameActivity;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.text.Collator;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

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

    /** Uygulama arkadayken izin değişmiş, bir alarm kaçmış olabilir. Uygulamayı açmak çalan alarmı susturur. */
    @Override
    protected void onResume() {
        super.onResume();
        Ringer.stop();
        Context context = getApplicationContext();
        new Thread(() -> {
            Alarm.check(context);
            setAlarmObstacle(Alarm.obstacle(context));
        }).start();
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request == LIST_SOUNDS) {
            if (results.length == 0) soundPicked("", "", "");  // soru yanıtlanmadan kapandı
            else if (results[0] == PackageManager.PERMISSION_GRANTED) new Thread(this::querySounds).start();
            else openPicker();
            return;
        }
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

    private static final int PICK_SOUND = 2, LIST_SOUNDS = 3;
    private static final long LARGEST = 50 << 20;  // eklenen ses kopyalanır; film gibi bir dosya telefonu doldurmasın

    private static native void setSoundState(int state);  // ui/host.hpp, SoundState

    private static native void soundPicked(String file, String title, String error);

    private static native void soundsListed(String[] titles, String[] addresses);

    private static int previews = 0;  // dinletilen kaçıncı ses

    /** Sesi dinletir; `file` null ise susturur. */
    @Keep
    void playSound(String file) {
        synchronized (MainActivity.class) {
            int preview = ++previews;
            Ringer.stop();
            if (file == null) return;
            setSoundState(1);
            if (!Ringer.preview(getApplicationContext(), file, () -> previewEnded(preview))) setSoundState(2);
        }
    }

    /** Haber ana iş parçacığından, gecikerek gelir; o sırada başka ses başladıysa onu bitmiş göstermemeli. */
    private static synchronized void previewEnded(int preview) {
        if (preview == previews) setSoundState(0);
    }

    /** Telefondaki sesleri listeler; izin yoksa ister, verilmezse sistemin dosya seçicisini açar. */
    @Keep
    void listSounds() {
        String permission = Build.VERSION.SDK_INT >= 33 ? Manifest.permission.READ_MEDIA_AUDIO : Manifest.permission.READ_EXTERNAL_STORAGE;
        if (checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED) new Thread(this::querySounds).start();
        else runOnUiThread(() -> requestPermissions(new String[] {permission}, LIST_SOUNDS));
    }

    private void querySounds() {
        Uri all = MediaStore.Audio.Media.EXTERNAL_CONTENT_URI;
        List<String[]> sounds = new ArrayList<>();
        try (Cursor cursor = getContentResolver().query(all, new String[] {MediaStore.Audio.Media._ID, MediaStore.Audio.Media.DISPLAY_NAME}, null, null, null)) {
            while (cursor != null && cursor.moveToNext()) {
                if (cursor.getString(1) != null) sounds.add(new String[] {cursor.getString(1), ContentUris.withAppendedId(all, cursor.getLong(0)).toString()});
            }
        } catch (RuntimeException error) {
            Log.w("vakit", "sesler listelenemedi", error);
            openPicker();
            return;
        }
        Collator order = Collator.getInstance(new Locale("tr"));
        sounds.sort((a, b) -> order.compare(a[0], b[0]));
        soundsListed(sounds.stream().map(sound -> sound[0]).toArray(String[]::new), sounds.stream().map(sound -> sound[1]).toArray(String[]::new));
    }

    /** Listedeki sesi alır; adres boşsa sistemin dosya seçicisini açar. */
    @Keep
    void pickSound(String address) {
        if (address.isEmpty()) openPicker();
        else new Thread(() -> copySound(Uri.parse(address))).start();
    }

    private void openPicker() {
        runOnUiThread(() -> {
            try {
                startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("audio/*"), PICK_SOUND);
            } catch (ActivityNotFoundException missing) {
                soundPicked("", "", "Telefonda dosya seçici yok");
            }
        });
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK_SOUND) return;
        Uri uri = result == RESULT_OK && data != null ? data.getData() : null;
        if (uri == null) soundPicked("", "", "");
        else new Thread(() -> copySound(uri)).start();
    }

    /** Seçilen dosya başka bir uygulamanın olabilir; önce buraya kopyalanır, C++ onu ayar klasörüne alır. */
    private void copySound(Uri uri) {
        String title = "ses";
        try (Cursor cursor = getContentResolver().query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (cursor != null && cursor.moveToFirst() && cursor.getString(0) != null) title = cursor.getString(0);
        } catch (RuntimeException unknown) {
            Log.w("vakit", "dosyanın adı okunamadı", unknown);
        }
        File copy = new File(getCacheDir(), "ses");
        try (InputStream from = getContentResolver().openInputStream(uri); OutputStream to = Files.newOutputStream(copy.toPath())) {
            if (from == null) throw new IOException("açılamadı");
            byte[] part = new byte[1 << 16];
            long size = 0;
            for (int read; (read = from.read(part)) > 0; to.write(part, 0, read)) {
                if ((size += read) > LARGEST) {
                    soundPicked("", "", "Dosya çok büyük");
                    return;
                }
            }
        } catch (IOException | RuntimeException error) {
            Log.w("vakit", "ses kopyalanamadı", error);
            soundPicked("", "", "Dosya okunamadı");
            return;
        }
        if (audible(copy)) soundPicked(copy.getPath(), title, "");
        else soundPicked("", "", "Bu dosya çalınamıyor");
    }

    private static boolean audible(File file) {
        MediaExtractor extractor = new MediaExtractor();
        try {
            extractor.setDataSource(file.getPath());
            for (int i = 0; i < extractor.getTrackCount(); ++i) {
                String kind = extractor.getTrackFormat(i).getString("mime");
                if (kind != null && kind.startsWith("audio/")) return true;
            }
            return false;
        } catch (IOException | RuntimeException unknown) {
            return false;
        } finally {
            extractor.release();
        }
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
