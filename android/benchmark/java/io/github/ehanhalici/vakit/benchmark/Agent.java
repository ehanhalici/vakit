package io.github.ehanhalici.vakit.benchmark;

import java.io.File;
import java.io.FileWriter;
import java.util.Locale;
import org.json.JSONObject;

/**
 * Senaryoları koşturur. Uygulama olarak değil, adb kabuğunun yetkisiyle (app_process) çalışır: dokunuş
 * gönderebilir, başka süreçlerin sayaçlarını okuyabilir ve kablo çekilince de sürer.
 *
 * <p>Sonuçlar satır satır yazılır; ölçüm yarıda kalırsa bitenler durur. Değiştirdiği her ayarın aslını önce
 * diske koyar, sonunda (ya da bir sonraki açılışta) geri yükler.
 */
public final class Agent {
    static final String APP = "io.github.ehanhalici.vakit", SELF = APP + ".benchmark";
    private static final File FOLDER = new File("/data/local/tmp/vakit-benchmark"), BACKUP = new File(FOLDER, "backup");
    private static final String[] FILES = {"vakit.conf", "yer.conf"};
    private static final String[] SETTINGS = {"screen_off_timeout", "screen_brightness_mode", "screen_brightness"};
    // Yer ve ayarlar sabittir ki ölçümler karşılaştırılabilsin.
    private static final String PLACE = "enlem = 41.013800\nboylam = 28.949700\nikindi = sonraki\nyuksek-enlem = diyanet\n";

    private static FileWriter output;
    private static Touch touch;
    private static int round, seconds;
    private static boolean battery, profile;

    public static void main(String[] arguments) throws Exception {
        String mode = arguments[0];
        restore();
        if (mode.equals("restore")) return;
        int rounds = Integer.parseInt(arguments[1]);
        seconds = Integer.parseInt(arguments[2]);
        battery = mode.equals("battery");
        profile = mode.equals("profile");
        output = new FileWriter(new File(FOLDER, "results.jsonl"));
        Thread hook = new Thread(Agent::restore);
        Runtime.getRuntime().addShutdownHook(hook);
        JSONObject last = new JSONObject().put("name", "done");
        try {
            if (battery && !waitForUnplug()) throw new IllegalStateException("kablo çekilmedi");
            backup();
            touch = new Touch();
            for (round = 0; round < rounds; round++) run();
        } catch (Throwable error) {
            error.printStackTrace();
            last = new JSONObject().put("name", "error").put("message", String.valueOf(error));
        }
        restore();
        write(last);
        System.exit(0);
    }

    // --- Senaryolar ---

    private static void run() throws Exception {
        wake();
        Shell.run("am force-stop " + APP);
        screen("clear");
        settle();
        measure("baseline", null, null);  // turun başında ve sonunda; ikisinin ortalaması kullanılır

        start();
        pause(5);
        String layer = "SurfaceView - " + APP + "/" + APP + ".MainActivity";
        measure("idle", layer, null);
        if (!battery) memory("open");
        picture("idle");
        touch.tap(80, 108 + touch.width / 2 - 27);  // "Vakitler görünümü" düğmesi (ui/app.cpp arrange)
        pause(2);
        picture("periods");
        measure("periods", layer, null);
        touch.tap(80, 108 + touch.width / 2 - 27);
        pause(1);
        final float middle = 108 + touch.width / 4 - 5;
        measure("pan", layer, end -> touch.pan(middle, 100, 25, end));

        touch.tap(60, 108 + touch.width / 2 + 30);  // yerin adı: yer seçimi açılır
        pause(3);
        measure("zoom", layer, end -> {
            do {
                for (int i = 0; i < 2; i++) touch.pinch(270, 70, 300, 900);
                for (int i = 0; i < 2; i++) touch.pinch(270, 300, 70, 900);
            } while (System.nanoTime() < end);
        });
        pause(2);
        picture("select");
        measure("select", layer, end -> touch.pan(270, 110, 90, end));
        if (!battery) memory("used");
        if (profile) return;

        screen("clear");
        pause(3);
        measure("background", null, null);
        if (!battery) memory("background");

        String display = SELF + "/" + SELF + ".Screen";
        screen("widget");
        pause(3);
        measure("widget", display, null);
        kill();
        screen("widgets");
        pause(4);
        picture("widgets");
        measure("widgets", display, null);
        if (!battery) {
            memory("widgets");
            final int warm = 8, cold = 3;
            Meter meter = new Meter(null);
            screen("refresh --ei every 700 --ei count " + warm);
            pause(1 + warm * 0.7 + 1);
            write(meter.stop("refresh").put("count", warm));
            meter = new Meter(null);
            for (int i = 0; i < cold; i++) {
                kill();
                screen("refresh");
                pause(3);
            }
            write(meter.stop("refresh_cold").put("count", cold));
            Shell.run("input keyevent KEYCODE_SLEEP");
            pause(3);
            measure("asleep", null, null);
            wake();
        }
        screen("clear");
        pause(3);
        measure("baseline", null, null);
    }

    /** Uygulamayı baştan açar; "hazır" günlüğe düşene kadar geçen zamanı ve harcanan CPU'yu yazar. */
    private static void start() throws Exception {
        Shell.run("logcat -c");
        Meter meter = new Meter(null);
        long begin = System.nanoTime();
        Process log = new ProcessBuilder("logcat", "-s", "vakit:I").start();
        String started = Shell.run("am start -W -n " + APP + "/.MainActivity");
        java.io.BufferedReader lines = new java.io.BufferedReader(new java.io.InputStreamReader(log.getInputStream()));
        Thread guard = new Thread(() -> { try { Thread.sleep(20000); log.destroy(); } catch (InterruptedException e) { } });
        guard.start();
        String line;
        do line = lines.readLine(); while (line != null && !line.contains("hazır"));
        guard.interrupt();
        log.destroy();
        if (line == null) throw new IllegalStateException("uygulama açılmadı");
        JSONObject result = meter.stop("start");
        result.put("ready_ms", Double.parseDouble(line.replaceAll(".*hazır: ([0-9.]+) s.*", "$1")) * 1000);
        result.put("window_ms", Integer.parseInt(started.replaceAll("(?s).*TotalTime: ([0-9]+).*", "$1")));
        write(result);
    }

    interface Load { void until(long end) throws Exception; }

    private static void measure(String name, String layer, Load load) throws Exception {
        Process sampler = profile && layer != null ? sample(name) : null;
        Meter meter = new Meter(layer);
        long end = System.nanoTime() + seconds * 1_000_000_000L;
        if (load != null) load.until(end);
        else pause(seconds);
        write(meter.stop(name));
        if (sampler != null) sampler.waitFor();
    }

    /** İşlemci zamanının hangi işlevde geçtiğini örnekler; `simpleperf`i ve ayarını tools/benchmark.py hazırlar. */
    private static Process sample(String name) throws Exception {
        String command = "run-as " + APP + " ./simpleperf record -p $(pidof " + APP + ") -e cpu-clock -f 1000 --call-graph fp --duration " + seconds
            + " -o " + name + ".data > " + FOLDER + "/" + name + ".log 2>&1";
        return new ProcessBuilder("sh", "-c", command).start();
    }

    /** Bellek, sistemin kendi hesabıyla (PSS); `peak` sürecin açıldığından beri en yüksek değeri. */
    private static void memory(String name) throws Exception {
        String pid = Shell.run("pidof " + APP).trim();
        if (pid.isEmpty()) {
            write(new JSONObject().put("name", "memory").put("when", name));
            return;
        }
        JSONObject result = new JSONObject().put("name", "memory").put("when", name);
        String[][] parts = {{"java", "Java Heap:"}, {"native", "Native Heap:"}, {"code", "Code:"}, {"graphics", "Graphics:"},
            {"total", "TOTAL:"}, {"total", "TOTAL PSS:"}};
        String text = Shell.run("dumpsys meminfo " + APP);
        text = text.substring(text.indexOf("App Summary"));
        for (String[] part : parts) {
            java.util.regex.Matcher m = java.util.regex.Pattern.compile("\\b" + part[1] + "\\s+([0-9]+)").matcher(text);
            if (m.find()) result.put(part[0], Integer.parseInt(m.group(1)));
        }
        java.util.regex.Matcher peak = java.util.regex.Pattern.compile("VmHWM:\\s+([0-9]+)").matcher(Shell.read("/proc/" + pid + "/status"));
        if (peak.find()) result.put("peak", Integer.parseInt(peak.group(1)));
        write(result);
    }

    // --- Yardımcılar ---

    private static void write(JSONObject line) throws Exception {
        output.write(line.put("round", round) + "\n");
        output.flush();
        if (line.has("ms")) System.out.println(String.format(Locale.ROOT, "%d. tur %s", round + 1, line.getString("name")));
    }

    private static void screen(String action) throws Exception {
        Shell.run("am start -n " + SELF + "/.Screen --es do " + action);
    }

    /** Yanlış yere dokunulduysa resimden anlaşılır. */
    private static void picture(String name) throws Exception {
        if (round == 0) Shell.run("screencap -p " + FOLDER + "/" + name + ".png");
    }

    /** Sistemin bellek açmak için yaptığı gibi; `am force-stop`tan farkı, kurulu alarmların kalmasıdır. */
    private static void kill() throws Exception {
        Shell.run("run-as " + APP + " kill -9 $(pidof " + APP + ")");
        if (!Shell.run("pidof " + APP).trim().isEmpty()) pause(1);
    }

    /** Az önceki işlerin (kurulum, açılış, bildirimler) kuyruğu ölçüme karışmasın: telefon durulana dek, en çok 20 sn. */
    private static void settle() throws Exception {
        for (int i = 0; i < 10; i++) {
            long before = Meter.busy();
            pause(2);
            if (Meter.busy() - before < 0.10 * 2e9) return;
        }
    }

    private static void wake() throws Exception {
        Shell.run("input keyevent KEYCODE_WAKEUP; wm dismiss-keyguard; sleep 1");
    }

    static void pause(double time) throws InterruptedException {
        Thread.sleep((long) (time * 1000));
    }

    private static boolean waitForUnplug() throws Exception {
        for (int i = 0; i < 600; i++) {
            if (!Battery.read().plugged) {
                pause(20);  // akım göstergesi ancak birkaç saniyede bir yenilenir
                return true;
            }
            pause(1);
        }
        return false;
    }

    private static void backup() throws Exception {
        File partial = new File(FOLDER, "backup.new");
        Shell.run("rm -rf " + partial + "; mkdir -p " + partial);
        for (String file : FILES) Shell.run("run-as " + APP + " cat files/" + file + " > " + partial + "/" + file + " 2>/dev/null || rm -f " + partial + "/" + file);
        for (String key : SETTINGS) Shell.run("settings get system " + key + " > " + partial + "/" + key);
        if (!partial.renameTo(BACKUP)) throw new IllegalStateException("ayarlar yedeklenemedi");
        Shell.run("am force-stop " + APP);
        Shell.run("echo '" + PLACE + "' | run-as " + APP + " sh -c 'mkdir -p files; cat > files/vakit.conf'");
        if (!Shell.run("run-as " + APP + " cat files/vakit.conf").trim().equals(PLACE.trim())) throw new IllegalStateException("deneme yeri yazılamadı");
        Shell.run("settings put system screen_off_timeout 1800000; settings put system screen_brightness_mode 0; settings put system screen_brightness 100");
    }

    /** Yedek varsa geri yükler. Durdurulan uygulamanın alarmı da silindiği için uygulamayı bir kez açıp kapatır. */
    private static synchronized void restore() {
        if (!BACKUP.exists()) return;
        try {
            screen("clear");
            pause(1);
            Shell.run("am force-stop " + APP);
            for (String key : SETTINGS) {
                String value = Shell.read(BACKUP + "/" + key).trim();
                Shell.run(value.equals("null") ? "settings delete system " + key : "settings put system " + key + " " + value);
            }
            putFiles();
            Shell.run("am start -W -n " + APP + "/.MainActivity");
            pause(3);
            Shell.run("input keyevent KEYCODE_HOME");
            pause(2);
            kill();
            putFiles();  // açılınca yer.conf yeniden yazılır; bayt bayt aynı kalsın
            // Tek adımda kalkar: yarım silinmiş bir yedek, ayarı hiç yokmuş gibi gösterirdi.
            Shell.run("cd " + FOLDER + " && rm -rf backup.old && mv backup backup.old && rm -rf backup.old");
        } catch (Exception error) {
            error.printStackTrace();
        }
    }

    private static void putFiles() throws Exception {
        for (String file : FILES) {
            if (new File(BACKUP, file).exists()) Shell.run("run-as " + APP + " sh -c 'cat > files/" + file + "' < " + BACKUP + "/" + file);
            else Shell.run("run-as " + APP + " rm -f files/" + file);
        }
    }
}
