package io.github.ehanhalici.vakit;

import android.Manifest;
import android.app.AlarmManager;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.os.Build;
import android.os.SystemClock;

/**
 * Vakit alarmları. Bütün hesap C++'tadır (src/alarm.cpp).
 *
 * <p>Sürekli çalışan bir şey yoktur: yalnız sıradaki alarm kurulur, çalınca bir sonraki. Telefon açılınca, saati
 * değişince ve uygulama güncellenince yeniden kurulur.
 */
public final class Alarm extends BroadcastReceiver {
    static {
        System.loadLibrary("vakit");
    }

    private static final String CHANNEL = "alarm";       // sessizdir, sesi Ringer çalar
    private static final String OLD_CHANNEL = "vakit";   // 1.6 ve öncesi: telefonun bildirim sesi
    private static final String DISMISS = "kapat";
    // Son çalan ve kurulu alarmın anı, saniye; kurulu olan telefon açıkken çalmadan geçti
    private static final String LAST = "last", NEXT = "next", BLOCKED = "blocked";
    private static final long LATE = 600;  // bundan geç kalan alarm çalmaz (src/alarm.hpp, kLateRing)

    private static native String[] next(AssetManager assets, String folder, double after);

    @Override
    public void onReceive(Context context, Intent intent) {
        if (DISMISS.equals(intent.getAction())) {
            Ringer.dismiss(context);
            return;
        }
        if (intent.getAction() == null) saved(context).edit().putBoolean(BLOCKED, false).apply();  // alarmın kendisi
        update(context, false);
        if (intent.getAction() == null) Widget.refresh(context);  // vakti gelmiş olabilir (Widget.schedule)
    }

    private static SharedPreferences saved(Context context) {
        return context.getSharedPreferences("alarm", Context.MODE_PRIVATE);
    }

    /**
     * Uygulama açıldı. Bazı üreticiler (ASUS, Xiaomi, Huawei...) kapalı uygulamanın alarmını, "otomatik başlatma" izni
     * verilmedikçe atar; Android bunu bildirmez. Telefon açıkken çalmadan geçen alarmdan anlaşılır.
     */
    static void check(Context context) {
        long next = saved(context).getLong(NEXT, 0), now = System.currentTimeMillis();
        long started = now - SystemClock.elapsedRealtime();
        if (next > 0 && next * 1000 > started && now > next * 1000 + 60_000) saved(context).edit().putBoolean(BLOCKED, true).apply();
        update(context, false);
    }

    /** Vakti gelen alarmı çalar, sıradakini kurar. `fresh`: alarmlar az önce değişti, geçmiş olan çalmaz. */
    static synchronized void update(Context context, boolean fresh) {
        SharedPreferences saved = saved(context);
        long now = System.currentTimeMillis() / 1000, last = saved.getLong(LAST, 0);
        long after = fresh || last == 0 || last > now ? now : Math.max(last, now - LATE);
        String[] due = null, ring;
        while ((ring = next(context.getAssets(), context.getFilesDir().getPath(), after)) != null && Long.parseLong(ring[0]) <= now) {
            due = ring;
            after = Long.parseLong(ring[0]);
        }
        saved.edit().putLong(LAST, after).putLong(NEXT, ring == null ? 0 : Long.parseLong(ring[0])).apply();
        if (due != null) show(context, due);

        AlarmManager alarms = context.getSystemService(AlarmManager.class);
        PendingIntent alarm = PendingIntent.getBroadcast(context, 0, new Intent(context, Alarm.class), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        if (ring == null) alarms.cancel(alarm);
        else if (exact(context)) alarms.setExactAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, Long.parseLong(ring[0]) * 1000, alarm);
        else alarms.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, Long.parseLong(ring[0]) * 1000, alarm);
    }

    /** Kesin zamanlı alarm kurulabilir mi */
    static boolean exact(Context context) {
        return Build.VERSION.SDK_INT < Build.VERSION_CODES.S || context.getSystemService(AlarmManager.class).canScheduleExactAlarms();
    }

    /** Kurulu alarm `time` anında ya da ondan sonraki `span` içinde mi çalacak; milisaniye. */
    static boolean within(Context context, long time, long span) {
        long next = saved(context).getLong(NEXT, 0) * 1000;
        return next >= time / 1000 * 1000 && next < time + span;
    }

    static boolean permitted(Context context) {
        return Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU
                || context.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED;
    }

    /** Alarmın haber vermesine engel; android/main.cpp'deki yazının sırası, engel yoksa 0. */
    static int obstacle(Context context) {
        NotificationManager manager = context.getSystemService(NotificationManager.class);
        NotificationChannel channel = manager.getNotificationChannel(CHANNEL);
        if (!manager.areNotificationsEnabled() || (channel != null && channel.getImportance() == NotificationManager.IMPORTANCE_NONE)) return 1;
        return !exact(context) ? 2 : saved(context).getBoolean(BLOCKED, false) ? 3 : 0;
    }

    private static void show(Context context, String[] ring) {
        NotificationManager manager = context.getSystemService(NotificationManager.class);
        NotificationChannel channel = new NotificationChannel(CHANNEL, context.getString(R.string.alarms), NotificationManager.IMPORTANCE_HIGH);
        channel.enableVibration(true);
        channel.setSound(null, null);
        manager.createNotificationChannel(channel);
        manager.deleteNotificationChannel(OLD_CHANNEL);
        if (obstacle(context) == 1) return;  // bildirimi kapalı: susturulamayacak bir ses başlamasın
        boolean endless = ring[4].equals("1");
        PendingIntent dismiss = PendingIntent.getBroadcast(context, 1, new Intent(context, Alarm.class).setAction(DISMISS), PendingIntent.FLAG_IMMUTABLE);
        Intent open = new Intent(context, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        Notification.Builder notice = new Notification.Builder(context, CHANNEL)
                .setSmallIcon(R.drawable.lale)
                .setColor(context.getColor(R.color.accent))
                .setContentTitle(ring[1])
                .setContentText(ring[2])
                .setWhen(Long.parseLong(ring[0]) * 1000)
                .setShowWhen(true)
                .setCategory(endless ? Notification.CATEGORY_ALARM : Notification.CATEGORY_REMINDER)
                .setDeleteIntent(dismiss)
                .setAutoCancel(true)
                .setContentIntent(PendingIntent.getActivity(context, 0, open, PendingIntent.FLAG_IMMUTABLE));
        if (endless) notice.addAction(new Notification.Action.Builder(null, context.getString(R.string.dismiss), dismiss).build());
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) notice.setForegroundServiceBehavior(Notification.FOREGROUND_SERVICE_IMMEDIATE);
        Ringer.ring(context, ring[3], endless, notice.build());
    }
}
