package io.github.ehanhalici.vakit.benchmark;

import android.os.SystemClock;
import java.io.File;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;
import org.json.JSONArray;
import org.json.JSONObject;

/**
 * İki an arasında olanı sayar; hesap yapmaz, ham sayıları verir (yorum tools/benchmark.py'de).
 *
 * <p>Süreçlerin CPU süresi çekirdeğin nanosaniyelik sayacındandır. Bütün telefonun CPU süresi saniyede on kez
 * okunup o anki frekansına yazılır; enerji buradan çıkar. Kare zamanlarını ve GPU'nun kareyi bitirdiği anı
 * SurfaceFlinger tutar.
 */
final class Meter {
    private static final String[][] PROCESSES = {
        {"app", Agent.APP}, {"screen", Agent.SELF}, {"surfaceflinger", "/system/bin/surfaceflinger"},
        {"composer", "android.hardware.graphics.composer"}, {"system", "system_server"}};

    private final String layer;
    private final long begin = System.nanoTime(), awake = SystemClock.uptimeMillis(), real = SystemClock.elapsedRealtime();
    private final Map<Integer, Task> tasks = new HashMap<>();
    private final Map<Integer, Integer> strangers = new HashMap<>();  // ilgilenilmeyen süreçler ve kaç kez bakıldıkları
    private final Map<Integer, Long> cores = new HashMap<>();
    private final Map<String, Double> busy = new TreeMap<>();
    private final TreeMap<Long, long[]> frames = new TreeMap<>();  // kuyruğa girdiği an -> {göründüğü, GPU'da bittiği}
    private final List<double[]> battery = new ArrayList<>();
    private boolean plugged;
    private long refresh;
    private volatile boolean running = true;
    private volatile Exception failure;
    private final Thread sampler = new Thread(this::sample);

    Meter(String layer) throws Exception {
        this.layer = layer == null ? null : findLayer(layer);
        readTasks(true);
        readCores();
        sampler.start();
    }

    JSONObject stop(String name) throws Exception {
        running = false;
        sampler.join();
        if (failure != null) throw failure;
        long end = System.nanoTime();
        readTasks(false);
        readCores();
        readFrames();
        JSONObject result = new JSONObject().put("name", name).put("ms", (end - begin) / 1e6);
        result.put("suspended_ms", SystemClock.elapsedRealtime() - real - (SystemClock.uptimeMillis() - awake));
        JSONObject cpu = new JSONObject();
        for (Task task : tasks.values()) cpu.put(task.name, cpu.optDouble(task.name, 0) + task.milliseconds());
        long wakes = 0;
        for (Task task : tasks.values()) if (task.name.equals("app")) wakes += task.wakes();
        result.put("cpu_ms", cpu).put("app_wakes", wakes).put("cores_ms", new JSONObject(busy));
        if (layer != null) result.put("frames", frameTimes(end)).put("refresh_ms", refresh / 1e6);
        JSONArray samples = new JSONArray();
        for (double[] s : battery) samples.put(new JSONArray(s));
        return result.put("battery", samples).put("plugged", plugged);
    }

    private void sample() {
        try {
            for (int i = 1; running; i++) {
                Thread.sleep(100);
                readCores();
                if (i % 10 != 0) continue;
                readTasks(false);
                readFrames();
                Battery b = Battery.read();
                plugged |= b.plugged;
                battery.add(new double[] {b.current, b.voltage, b.temperature, b.level});
            }
        } catch (Exception error) {
            failure = error;
        }
    }

    // --- Süreçler ---

    /** Bir sürecin iş parçacıkları. Biten parçacığın son görülen değeri kalır. */
    private static final class Task {
        final String name;
        final Map<Integer, long[]> threads = new HashMap<>();  // {ilk ns, son ns, ilk uyanma, son uyanma}
        double firstTotal, lastTotal;  // sürecin kendi sayacı; 10 ms adımlı ama biten parçacıkları da içerir

        Task(String name) { this.name = name; }

        double milliseconds() {
            double exact = 0, total = lastTotal - firstTotal;
            for (long[] t : threads.values()) exact += (t[1] - t[0]) / 1e6;
            return Math.abs(total - exact) <= 30 ? exact : total;
        }

        long wakes() {
            long sum = 0;
            for (long[] t : threads.values()) sum += t[3] - t[2];
            return sum;
        }
    }

    private void readTasks(boolean first) {
        int own = android.os.Process.myPid();
        for (String entry : new File("/proc").list()) {
            if (entry.charAt(0) < '0' || entry.charAt(0) > '9') continue;
            int pid = Integer.parseInt(entry);
            Task task = tasks.get(pid);
            if (task == null) {
                // Yeni sürecin adı ilk anda henüz konmamış olabilir; birkaç kez bakılır.
                if (strangers.getOrDefault(pid, 0) >= 3) continue;
                String name = pid == own ? "agent" : name(Shell.read("/proc/" + pid + "/cmdline"));
                if (name == null) {
                    strangers.merge(pid, first ? 3 : 1, Integer::sum);
                    continue;
                }
                tasks.put(pid, task = new Task(name));
            }
            String[] threads = new File("/proc/" + pid + "/task").list();
            String stat = Shell.read("/proc/" + pid + "/stat");
            if (threads == null || stat.isEmpty()) continue;
            String[] fields = stat.substring(stat.lastIndexOf(')') + 2).split(" ");
            task.lastTotal = (Long.parseLong(fields[11]) + Long.parseLong(fields[12])) * 10.0;
            if (first) task.firstTotal = task.lastTotal;
            for (String thread : threads) {
                String[] now = Shell.read("/proc/" + pid + "/task/" + thread + "/schedstat").trim().split(" ");
                if (now.length < 3) continue;
                long time = Long.parseLong(now[0]), wakes = Long.parseLong(now[2]);
                long[] t = task.threads.computeIfAbsent(Integer.parseInt(thread), k -> first ? new long[] {time, time, wakes, wakes} : new long[4]);
                t[1] = time;
                t[3] = wakes;
            }
        }
    }

    private static String name(String command) {
        int end = command.indexOf('\0');
        if (end >= 0) command = command.substring(0, end);
        for (String[] p : PROCESSES) if (command.equals(p[1]) || p[0].equals("composer") && command.contains(p[1])) return p[0];
        return null;
    }

    // --- CPU ---

    /** Çekirdeklerin son okumadan beri çalıştığı süreyi "çekirdek:kHz" altında toplar. Kapanan çekirdeğin satırı kaybolur. */
    private void readCores() {
        for (String line : Shell.read("/proc/schedstat").split("\n")) {
            if (!line.startsWith("cpu")) continue;
            String[] fields = line.split(" ");
            int core = Integer.parseInt(fields[0].substring(3));
            long time = Long.parseLong(fields[7]);
            Long last = cores.put(core, time);
            if (last == null || time <= last) continue;
            String frequency = Shell.read("/sys/devices/system/cpu/cpu" + core + "/cpufreq/scaling_cur_freq").trim();
            busy.merge(core + ":" + (frequency.isEmpty() ? "0" : frequency), (time - last) / 1e6, Double::sum);
        }
    }

    /** Bütün çekirdeklerin toplam çalışma süresi, ns. */
    static long busy() {
        long sum = 0;
        for (String line : Shell.read("/proc/schedstat").split("\n")) if (line.startsWith("cpu")) sum += Long.parseLong(line.split(" ")[7]);
        return sum;
    }

    // --- Kareler ---

    private static String findLayer(String prefix) throws Exception {
        String found = null;
        for (String line : Shell.dump("SurfaceFlinger", "--list").split("\n")) if (line.startsWith(prefix)) found = line.trim();
        if (found == null) throw new IllegalStateException("ekranda yok: " + prefix);
        return found;
    }

    /** SurfaceFlinger son 128 kareyi tutar; saniyede bir okununca hiçbiri kaçmaz. */
    private void readFrames() throws Exception {
        if (layer == null) return;
        String[] lines = Shell.dump("SurfaceFlinger", "--latency", layer).split("\n");
        refresh = Long.parseLong(lines[0].trim());
        for (int i = 1; i < lines.length; i++) {
            String[] f = lines[i].trim().split("\\s+");
            if (f.length < 3) continue;
            long queued = Long.parseLong(f[0]), shown = Long.parseLong(f[1]), ready = Long.parseLong(f[2]);
            if (queued <= 0 || shown <= 0 || shown == Long.MAX_VALUE || ready == Long.MAX_VALUE) continue;
            if (queued >= begin) frames.put(queued, new long[] {shown, ready});
        }
    }

    private JSONObject frameTimes(long end) throws Exception {
        List<Double> gaps = new ArrayList<>();
        long previous = 0;
        for (long[] frame : frames.values()) {
            if (previous > 0 && frame[0] > previous) gaps.add((frame[0] - previous) / 1e6);
            previous = frame[0];
        }
        Collections.sort(gaps);
        int late = 0;
        for (double gap : gaps) if (gap > 1.5 * refresh / 1e6) late++;
        JSONObject result = new JSONObject().put("count", frames.size()).put("late", late);
        if (gaps.isEmpty()) return result;
        for (int p : new int[] {50, 95, 99}) result.put("p" + p, gaps.get(Math.min(gaps.size() - 1, gaps.size() * p / 100)));
        return result.put("longest", gaps.get(gaps.size() - 1));
    }
}
