package io.github.ehanhalici.vakit;

import android.app.Notification;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.content.res.AssetFileDescriptor;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.media.MediaPlayer;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.util.Log;
import java.io.IOException;

/**
 * Alarmın sesi. Dosyayı çalan burasıdır; hizmet, uygulama kapalıyken Android süreci durdurmasın diye ses bitene kadar
 * açık kalır.
 */
public final class Ringer extends Service {
    static final int NOTICE = 1;  // alarmın bildirimi; yenisi eskisinin yerini alır
    private static final String USUAL = "alarm.wav";  // src/sounds.hpp, ilk hazır ses
    private static final long ONCE = 30_000, ENDLESS = 600_000;  // src/sounds.hpp

    private static final Handler main = new Handler(Looper.getMainLooper());
    private static final Runnable late = Ringer::stop;
    private static MediaPlayer player;
    private static AudioFocusRequest focus;
    private static Context home;
    private static Runnable ended;
    private static Ringer service;

    /** `file`: eklenen sesin tam yolu veya paketteki hazır ses. Çalınamıyorsa false. */
    private static synchronized boolean play(Context context, String file, int usage, boolean endless, Runnable whenEnded) {
        stop();
        AudioAttributes attributes = new AudioAttributes.Builder().setUsage(usage)
                .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build();
        MediaPlayer next = new MediaPlayer();
        try {
            next.setAudioAttributes(attributes);
            next.setWakeMode(context, PowerManager.PARTIAL_WAKE_LOCK);
            if (file.startsWith("/")) {
                next.setDataSource(file);
            } else {
                try (AssetFileDescriptor asset = context.getAssets().openFd(file)) {
                    next.setDataSource(asset);
                }
            }
            next.setLooping(endless);
            next.prepare();
        } catch (IOException | RuntimeException error) {
            Log.e("vakit", "ses çalınamadı: " + file, error);
            next.release();
            return false;
        }
        next.setOnCompletionListener(done -> stop());
        next.setOnErrorListener((failed, what, extra) -> {
            stop();
            return true;
        });
        home = context;
        focus = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT).setAudioAttributes(attributes).build();
        context.getSystemService(AudioManager.class).requestAudioFocus(focus);  // çalan müzik dursun
        player = next;
        ended = whenEnded;
        next.start();
        main.postDelayed(late, endless ? ENDLESS : ONCE);
        return true;
    }

    /** Çalanı susturur; alarmın bildirimi ekranda kalır. */
    static synchronized void stop() {
        if (player == null) return;
        main.removeCallbacks(late);
        player.release();
        player = null;
        home.getSystemService(AudioManager.class).abandonAudioFocusRequest(focus);
        Runnable then = ended;
        ended = null;
        if (then != null) main.post(then);
    }

    /** Uygulamada dinletir. `whenEnded` ses bitince veya susturulunca çalışır. */
    static boolean preview(Context context, String file, Runnable whenEnded) {
        return play(context, file, AudioAttributes.USAGE_MEDIA, false, whenEnded);
    }

    /**
     * Alarmı çalar ve bildirimi gösterir. Bir kez çalan alarm bildirim sesidir, telefon sessizdeyse duyulmaz; kapatana
     * kadar çalan alarm saat gibi alarm sesidir.
     */
    static void ring(Context context, String file, boolean endless, Notification notice) {
        int usage = endless ? AudioAttributes.USAGE_ALARM : AudioAttributes.USAGE_NOTIFICATION;
        context.getSystemService(NotificationManager.class).cancel(NOTICE);
        boolean playing = play(context, file, usage, endless, Ringer::finish) || play(context, USUAL, usage, endless, Ringer::finish);
        if (playing) {
            try {
                context.startForegroundService(new Intent(context, Ringer.class).putExtra("notice", notice));
                return;
            } catch (RuntimeException refused) {  // Android 12: arka plandan başlatılamayabilir; ses yine de çalar
                Log.w("vakit", "hizmet başlatılamadı", refused);
            }
        }
        context.getSystemService(NotificationManager.class).notify(NOTICE, notice);
    }

    /** Kullanıcı bildirimi kapattı. */
    static void dismiss(Context context) {
        stop();
        finish(STOP_FOREGROUND_REMOVE);
        context.getSystemService(NotificationManager.class).cancel(NOTICE);
    }

    /** Ses kendiliğinden bitti veya uygulama açıldı; bildirim kalır. */
    private static void finish() {
        finish(STOP_FOREGROUND_DETACH);
    }

    private static synchronized void finish(int notice) {
        if (service == null || player != null) return;
        service.stopForeground(notice);
        service.stopSelf();
        service = null;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int id) {
        Notification notice = intent.getParcelableExtra("notice");
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            startForeground(NOTICE, notice, ServiceInfo.FOREGROUND_SERVICE_TYPE_SYSTEM_EXEMPTED);
        } else {
            startForeground(NOTICE, notice);
        }
        synchronized (Ringer.class) {
            service = this;
        }
        finish();  // ses bu arada bitmiş olabilir
        return START_NOT_STICKY;
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
