#!/usr/bin/env python3
"""Uygulamanın telefondaki yükünü ölçer: CPU, güç, bellek, kare süreleri ve widget'lar.

    make benchmark                      tam ölçüm (3 tur, ~10 dk); sonuç benchmark/ altına yazılır
    make benchmark ARGS=--quick         tek kısa tur, ~3 dk; geliştirirken bakmak için
    make benchmark ARGS=--battery       gerçek pil akımı (~18 dk); başlayınca kablo çekilir
    make profile                        işlemci zamanının hangi işe gittiğini ölçer, ~2 dk
    make benchmark ARGS="--show A B"    ölçmeden, kayıtlı A'yı (varsa B ile karşılaştırarak) gösterir

Her ölçüm, aynı telefonda ve aynı kipte yapılmış bir öncekiyle karşılaştırılır.

Kablo takılıyken telefonu USB besler, pil akımı bir şey söylemez. O yüzden güç hesaplanır: çekirdeklerin her
frekansta çalıştığı süre x üreticinin çekirdekteki güç tablosu (/proc/ppm, MediaTek) CPU'nun o andaki ortalama
gücünü verir; bu, uygulamanın ve karelerini ekrana basan sistem süreçlerinin CPU süresiyle çarpılır. Tabloları
olmayan telefonda güç yazılmaz, süreler yine karşılaştırılır.
GPU'nun payı bu hesapta yoktur: yükü root'suz okunamaz. Karenin kuyruğa girmesinden bitmesine geçen süre ona
benzer ama değildir; boş bir ekran çizilirken de %99 çıkar. GPU ve ekran dahil gerçek değer --battery ile ölçülür.
"""
import argparse
import datetime
import json
import os
import pathlib
import re
import signal
import statistics
import subprocess
import sys
import time

import stacks

ROOT = pathlib.Path(__file__).resolve().parent.parent
RESULTS = ROOT / "benchmark"
APP = "io.github.ehanhalici.vakit"
SELF = APP + ".benchmark"
REMOTE = "/data/local/tmp/vakit-benchmark"
APK = ROOT / "build/android/gradle/outputs/apk/debug/vakit-debug.apk"
AGENT = ROOT / "build/android/benchmark/outputs/apk/debug/benchmark-debug.apk"

SCENARIOS = {
    "idle": "Harita, dokunulmuyor",
    "periods": "Vakitler görünümü, dokunulmuyor",
    "pan": "Dünya haritasını kaydırma",
    "zoom": "İki parmakla yakınlaştırma",
    "select": "Yer seçiminde kaydırma",
    "background": "Arka planda",
    "widget": "Bir widget ekranda (geri sayım)",
    "widgets": "7 widget ekranda",
    "asleep": "Ekran kapalı, 7 widget kurulu",
}
MEMORY = {"open": "Açık, dokunulmadı", "used": "Haritada gezildikten sonra", "background": "Arka planda", "widgets": "Yalnız widget'lar"}


def adb(*arguments, check=True):
    result = subprocess.run(["adb", *arguments], capture_output=True, text=True)
    if check and result.returncode:
        sys.exit(f"adb {' '.join(arguments)}: {result.stderr.strip() or result.stdout.strip()}")
    return result.stdout


def install(package):
    """Kurar. `adb install` arada bir hiç dönmeyebiliyor; yeniden denemek düzeltir. Google'ın kurulum denetimi
    yanıt vermezse Android bir dakikadan uzun bekleyip kurulumu sürdürür."""
    for _ in range(3):
        try:
            result = subprocess.run(["adb", "install", "-r", str(package)], capture_output=True, text=True, timeout=180)
        except subprocess.TimeoutExpired:
            print("kurulum yanıt vermedi, yeniden deneniyor", flush=True)
            continue
        if result.returncode:
            sys.exit(f"{package.name} kurulamadı: {result.stderr.strip() or result.stdout.strip()}")
        return
    sys.exit(f"{package.name} kurulamadı: telefon yanıt vermiyor; kabloyu çıkarıp takın")


def shell(command, check=True):
    return adb("shell", command, check=check)


# --- Ölçüm ---


def agent(*arguments, runner=""):
    path = shell(f"pm path {SELF}").strip().removeprefix("package:")
    return f"CLASSPATH={path} {runner} app_process /system/bin {SELF}.Agent {' '.join(map(str, arguments))}"


def device():
    get = lambda name: shell(f"getprop {name}").strip()
    cpu = shell("cat /proc/ppm/dump_power_table 2>/dev/null; true")
    steps = shell("cat /proc/cpufreq/MT_CPU_DVFS_*/cpufreq_oppidx 2>/dev/null; true")
    capacity = re.search(r"Capacity: (\d+)", shell("dumpsys batterystats | grep -m1 Capacity:", check=False))
    return {
        "model": get("ro.product.model"), "android": get("ro.build.version.release"), "chip": get("ro.board.platform"),
        "capacity_mah": int(capacity[1]) if capacity else None,
        "cpu_mw": cpu_power(cpu, steps),
    }


def cpu_power(table, steps):
    """{"çekirdek:kHz": mW}: bir çekirdeğin o frekansta tam yükte eklediği güç.

    Tablo satırı: [n] = 1. kümenin adımı, çekirdek sayısı, 2. kümenin adımı, çekirdek sayısı, başarım, mW.
    Yalnız bir kümenin çekirdek sayısında bir ayrılan satırların farkı o çekirdeğin gücüdür.
    """
    rows = {}
    for values in re.findall(r"\]\s*=\s*(-?\d+),\s*(\d+),\s*(-?\d+),\s*(\d+),\s*\d+,\s*(\d+)", table):
        a, n, b, m, power = map(int, values)
        rows[max(a, b), n, m] = power
    result = {}
    for cluster in re.split(r"(?=\[MT_CPU_DVFS)", steps)[1:]:
        first = int(re.match(r"\[\w+/(\d+)\]", cluster)[1])
        for step, frequency in enumerate(re.findall(r"OP\((\d+),", cluster)):
            gaps = []
            for (i, n, m), power in rows.items():
                fewer = (i, n - 1, m) if first == 0 else (i, n, m - 1)
                if i == step and fewer in rows:
                    gaps.append(power - rows[fewer])
            if gaps:
                for core in range(first, first + 4):
                    result[f"{core}:{frequency}"] = statistics.mean(gaps)
    return result


HARDEN = "security.perf_harden"  # Android, örnekleyicilere kapıyı bununla kapatır


def prepare_sampler():
    """NDK'nin simpleperf'ini uygulamanın klasörüne koyar. Bitince remove_sampler() çağrılmalı."""
    kind = shell("getprop ro.product.cpu.abi").strip()
    folder = {"arm64-v8a": "arm64", "armeabi-v7a": "arm", "x86_64": "x86_64"}[kind]
    library = max((ROOT / "build/android/gradle/intermediates/cxx/RelWithDebInfo").glob(f"*/obj/{kind}/libvakit.so"), key=lambda p: p.stat().st_mtime)
    shell(f"mkdir -p {REMOTE}/symbols")
    adb("push", f"{os.environ['ANDROID_NDK_ROOT']}/simpleperf/bin/android/{folder}/simpleperf", f"{REMOTE}/simpleperf")
    adb("push", str(library), f"{REMOTE}/symbols/libvakit.so")
    shell(f"chmod 755 {REMOTE}/simpleperf; run-as {APP} cp {REMOTE}/simpleperf .; setprop {HARDEN} 0")


def remove_sampler(harden):
    shell(f"setprop {HARDEN} {harden or 1}; run-as {APP} sh -c 'rm -f simpleperf {' '.join(f'{s}.data' for s in SCENARIOS)}'", check=False)


def samples(name):
    """Telefondaki kaydın çağrı yığınları."""
    text = shell(f"run-as {APP} cat {name}.data > {REMOTE}/{name}.data && {REMOTE}/simpleperf report-sample --show-callchain "
                 f"--symdir {REMOTE}/symbols -i {REMOTE}/{name}.data 2>/dev/null")
    result = []
    for sample in re.split(r"^sample:\n", text, flags=re.M)[1:]:
        # Başkasının kitaplığında işlevin adı değil, kitaplığınki anlamlıdır.
        result.append([symbol if file.endswith("libvakit.so") else pathlib.PurePosixPath(file).name for file, symbol in re.findall(r"^\s+file: (.*)\n\s+symbol: (.*)$", sample, re.M)])
    return [s for s in result if s]


def refreshes_per_day():
    """Widget'ların günde kaç kez yenilendiği; hesabı motorun kendisi yapar."""
    build = ROOT / "build/pc"
    program = build / "test_widget"
    if not program.exists():
        return None
    found = re.search(r"İstanbul'da günde ([\d.]+) yenileme", subprocess.run([program], cwd=ROOT, capture_output=True, text=True).stdout)
    return float(found[1]) if found else None


def measure(mode, rounds, seconds, apk):
    if len([l for l in adb("devices").splitlines() if l.endswith("\tdevice")]) != 1 and "ANDROID_SERIAL" not in os.environ:
        sys.exit("Tek bir telefon bağlı olmalı; birden çoksa ANDROID_SERIAL ile seçilir.")
    for package in (apk, AGENT):
        install(package)
    shell(f"mkdir -p {REMOTE}; rm -f {REMOTE}/*.png {REMOTE}/results.jsonl; appwidget grantbind --package {SELF} --user 0")
    git = lambda *a: subprocess.run(["git", *a], cwd=ROOT, capture_output=True, text=True).stdout.strip()
    result = {
        "date": datetime.datetime.now().isoformat(timespec="seconds"), "mode": mode, "rounds": rounds, "seconds": seconds,
        "commit": git("rev-parse", "--short", "HEAD"), "changed": bool(git("status", "--porcelain", "--untracked-files=no")),
        "version": re.search(r"versionName=(\S+)", shell(f"dumpsys package {APP}"))[1],
        "device": device(), "refreshes_per_day": refreshes_per_day(),
    }
    harden = shell(f"getprop {HARDEN}").strip()
    try:
        if mode == "profile":
            prepare_sampler()
        if mode == "battery":
            # Kablo çekilince adb kapanır; ölçüm ondan bağımsız sürer.
            shell(f"{agent(mode, rounds, seconds, runner='setsid nohup')} >{REMOTE}/log.txt 2>&1 </dev/null & true")
            print("Telefon hazır. USB kablosunu çekin; ekran kendi kendine çalışacak, telefona dokunmayın.\n"
                  f"Yaklaşık {rounds * (10 * (seconds + 4) + 25) // 60 + 1} dakika sonra ana ekrana dönünce kabloyu takın.", flush=True)
            while not re.search(r'"name":"(done|error)"', adb("shell", f"cat {REMOTE}/results.jsonl 2>/dev/null", check=False)):
                time.sleep(5)
        else:
            process = subprocess.Popen(["adb", "shell", agent(mode, rounds, seconds)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            for line in process.stdout:
                print(line.rstrip(), flush=True)
        time.sleep(1)
        lines = [json.loads(line) for line in shell(f"cat {REMOTE}/results.jsonl").splitlines()]
        for m in lines if mode == "profile" else []:
            if m["name"] in ("idle", "periods", "pan", "zoom", "select"):
                taken = samples(m["name"])
                m.update(samples=len(taken), parts=stacks.split(taken), functions=stacks.functions(taken, r"MapView|App::|vakit::|Canvas|Im[A-Z]|anonymous"))
        pictures = ROOT / "build/benchmark"
        pictures.mkdir(parents=True, exist_ok=True)
        for name in shell(f"ls {REMOTE}").split():
            if name.endswith(".png"):
                adb("pull", f"{REMOTE}/{name}", str(pictures / name))
    finally:
        # Yarıda kesildiyse ölçümü durdurup telefonun ayarlarını yedekten geri yükler; bittiyse yapacak bir şey bulmaz.
        shell("pkill -9 -f 'benchmark[.]Agent'; sleep 1", check=False)
        shell(agent("restore"), check=False)
        if mode == "profile":
            remove_sampler(harden)
        adb("uninstall", SELF, check=False)
        shell(f"ls {REMOTE}/backup >/dev/null 2>&1 || rm -r {REMOTE}", check=False)
    if lines[-1]["name"] != "done":
        sys.exit(f"Ölçüm yarıda kaldı: {lines[-1].get('message', '')}")
    result["measurements"] = lines[:-1]
    return result


# --- Hesap ---


# Bundan küçük farklar telefonun o anki işinden gelir.
NOISE = {"cpu": 1, "display": 3, "wakes": 5, "fps": 1, "p95": 1, "late": 2, "longest": 17, "cpu_mw": 5, "model_mw": 5,
         "ma": 5, "mw": 20, "added_ma": 5, "total": 4, "graphics": 2, "native": 2, "java": 2, "code": 2, "peak": 8}
DISPLAY = ("surfaceflinger", "composer", "screen")  # kareleri ekrana basanlar; "screen" widget'ların durduğu ekran


def cpu_mw(m, device):
    """Ölçüm sırasında çalışan bir çekirdeğin ortalama gücü."""
    known = {}
    for key, value in device["cpu_mw"].items():
        known.setdefault(key.split(":")[0], []).append(value)
    cores = m["cores_ms"]
    return sum(ms * device["cpu_mw"].get(key, statistics.mean(known[key.split(":")[0]])) for key, ms in cores.items()) / sum(cores.values())


def number(value, digits=1):
    return f"{value:.{digits}f}".replace(".", ",").replace("-", "−")


def summarize(result):
    """{ad: (ortanca, en az, en çok)}; ad "senaryo.ölçü" biçimindedir."""
    values = {}
    add = lambda name, value: value is not None and values.setdefault(name, []).append(value)
    now = lambda scenario, part: values[f"{scenario}.{part}"][-1]
    device, battery = result["device"], result["mode"] == "battery"
    for number in range(result["rounds"]):
        lines = [m for m in result["measurements"] if m["round"] == number]
        bases = [m for m in lines if m["name"] == "baseline"]
        base = lambda f: statistics.mean(f(m) for m in bases)
        display = lambda m: sum(m["cpu_ms"].get(p, 0) for p in DISPLAY) / m["ms"] * 100
        # Akım göstergesi yavaştır; senaryonun ilk 12 saniyesi bir öncekinindir.
        current = lambda m: statistics.mean(s[0] for s in m["battery"][12:])
        for m in lines:
            name = m["name"]
            if name == "memory":
                for part in ("total", "graphics", "native", "java", "code", "peak"):
                    if part in m:
                        add(f"memory.{m['when']}.{part}", m[part] / 1024)
                continue
            if name == "start":
                add("start.ready", m["ready_ms"]), add("start.window", m["window_ms"]), add("start.cpu", m["cpu_ms"]["app"])
                continue
            if name.startswith("refresh"):
                cpu = m["cpu_ms"]["app"] / m["count"]
                add(f"{name}.cpu", cpu)
                if device["cpu_mw"]:
                    add(f"{name}.mj", cpu * cpu_mw(m, device) / 1000)
                continue
            if battery:
                if m["plugged"]:
                    sys.exit("Ölçüm sürerken kablo takılmış; sonuç geçersiz.")
                add(f"{name}.ma", current(m)), add(f"{name}.mw", statistics.mean(s[0] * s[1] for s in m["battery"][12:]))
                if name != "baseline":
                    add(f"{name}.added_ma", current(m) - base(current))
            if name == "baseline":
                continue
            add(f"{name}.cpu", m["cpu_ms"].get("app", 0) / m["ms"] * 100)
            add(f"{name}.display", max(0, display(m) - base(display)))
            add(f"{name}.wakes", m["app_wakes"] / m["ms"] * 1000)
            if frames := m.get("frames"):
                add(f"{name}.fps", frames["count"] / m["ms"] * 1000)
                if m["name"] in ("pan", "zoom", "select"):
                    add(f"{name}.late", 100 * frames["late"] / max(1, frames["count"])), add(f"{name}.longest", frames.get("longest"))
                    add(f"{name}.p95", frames.get("p95"))
            if device["cpu_mw"]:
                add(f"{name}.model_mw", (now(name, "cpu") + now(name, "display")) / 100 * cpu_mw(m, device))
    return {name: (statistics.median(v), min(v), max(v)) for name, v in values.items()}


# --- Rapor ---


def table(title, head, rows):
    print(f"\n{title}")
    widths = [max(len(str(r[i])) for r in [head, *rows]) for i in range(len(head))]
    for row in [head, ["-" * w for w in widths], *rows]:
        print("  " + "  ".join(str(c).ljust(w) if i == 0 else str(c).rjust(w) for i, (c, w) in enumerate(zip(row, widths))))


def report(result, before=None):
    now, old = summarize(result), summarize(before) if before else {}
    device = result["device"]
    label = lambda r: f"{r['version']} ({r['commit']}{' + değişiklik' if r['changed'] else ''}, {r['date'][:16].replace('T', ' ')})"
    print(f"\nVakit {label(result)} · {device['model']}, Android {device['android']} · {result['rounds']} tur x {result['seconds']} sn")
    if before:
        print(f"Karşılaştırılan: {label(before)}")

    def cell(name, digits=1, unit=""):
        if name not in now:
            return "–"
        text = number(now[name][0], digits) + unit
        if name in old:
            # Yalnız turların kendi oynaklığından büyük farklar yazılır; tek turda oynaklık bilinmez, pay geniştir.
            a, b = old[name], now[name]
            noise = max(a[2] - a[1], b[2] - b[1], (0.15 if result["mode"] == "quick" else 0.05) * abs(a[0]), NOISE.get(name.split(".")[-1], 0))
            if abs(b[0] - a[0]) > noise:
                text += f" ({'+' if b[0] > a[0] else ''}{number(b[0] - a[0], digits)})"
        return text

    if result["mode"] == "profile":
        parts = {m["name"]: m for m in result["measurements"] if "parts" in m}
        titles = {s: SCENARIOS[s] for s in parts}
        table("İşlemci neye gidiyor (% tek çekirdek)", *stacks.rows({s: m["parts"] for s, m in parts.items()}, {s: now[f"{s}.cpu"][0] for s in parts}, titles, number))
        for s in ("pan", "zoom", "select"):
            table(f"{SCENARIOS[s]}: işlevler, çağırdıklarıyla (%)", ["", ""], [[name[:90], number(share)] for name, share in parts[s]["functions"]])
        return
    per_hour = lambda name: "%" + number(now[name][0] / (device["capacity_mah"] * 3.85) * 100, 2) if name in now and device["capacity_mah"] else "–"
    shown = [s for s in SCENARIOS if f"{s}.cpu" in now]
    if result["mode"] == "battery":
        table("Pil (gerçek akım, ekran dahil)", ["", "akım mA", "güç mW", "uygulamanın eklediği mA", "hesapla mW"],
              [["Boş ekran", cell("baseline.ma", 0), cell("baseline.mw", 0), "", ""]] +
              [[SCENARIOS[s], cell(f"{s}.ma", 0), cell(f"{s}.mw", 0), cell(f"{s}.added_ma", 0), cell(f"{s}.model_mw", 0)] for s in shown])
    powered = "idle.model_mw" in now
    table("CPU (% tek çekirdek; görüntüleme = kareleri ekrana basan sistem süreçleri; güç hesapla, GPU ve ekran hariç)",
          ["", "uygulama", "görüntüleme", "uyanma/sn", "kare/sn"] + ["CPU mW", "saatte pil"] * powered,
          [[SCENARIOS[s], cell(f"{s}.cpu"), cell(f"{s}.display"), cell(f"{s}.wakes", 0), cell(f"{s}.fps")] +
           [cell(f"{s}.model_mw"), per_hour(f"{s}.model_mw")] * powered for s in shown])
    table("Akıcılık", ["", "kare/sn", "kare %95 ms", "geciken %", "en uzun ms"],
          [[SCENARIOS[s], cell(f"{s}.fps"), cell(f"{s}.p95"), cell(f"{s}.late"), cell(f"{s}.longest", 0)] for s in ("pan", "zoom", "select")])
    if "memory.open.total" in now:
        table("Bellek (MB, PSS)", ["", "toplam", "grafik", "C++", "Java", "kod", "tepe (RSS)"],
              [[title] + [cell(f"memory.{when}.{part}", 0) for part in ("total", "graphics", "native", "java", "code", "peak")] for when, title in MEMORY.items()])
    rows = [["Açılış, hazır olana dek", cell("start.ready", 0, " ms"), cell("start.cpu", 0, " ms"), ""]]
    for name, title in (("refresh", "Widget yenilemesi"), ("refresh_cold", "Widget yenilemesi, süreç kapalıyken")):
        if f"{name}.cpu" in now:
            rows.append([title, "", cell(f"{name}.cpu", 0, " ms"), cell(f"{name}.mj", 0, " mJ")])
    table("Tek seferlik işler", ["", "süre", "CPU", "enerji"], rows)
    if (count := result["refreshes_per_day"]) and "refresh_cold.mj" in now and device["capacity_mah"]:
        joules = count * now["refresh_cold.mj"][0] / 1000
        percent = joules / (device["capacity_mah"] * 3.85 * 3.6) * 100
        print(f"\n  Widget'lar günde {number(count, 0)} yenilemeyle en çok {number(joules)} J harcar; pilin yüzde {number(percent, 4)}'i.")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--quick", action="store_true", help="tek kısa tur")
    parser.add_argument("--battery", action="store_true", help="kablo çekili, gerçek pil akımı")
    parser.add_argument("--profile", action="store_true", help="işlemci zamanını işlevlere böler")
    parser.add_argument("--apk", type=pathlib.Path, default=APK, help="ölçülecek paket (yalnız deneme sürümü)")
    parser.add_argument("--show", nargs="+", type=pathlib.Path, metavar="JSON", help="kayıtlı sonuç; ikincisi verilirse onunla karşılaştırır")
    options = parser.parse_args()
    if options.show:
        report(*[json.loads(path.read_text()) for path in options.show[:2]])
        return
    signal.signal(signal.SIGTERM, lambda *_: sys.exit("durduruldu"))
    mode = "profile" if options.profile else "battery" if options.battery else "quick" if options.quick else "full"
    result = measure(mode, *{"profile": (1, 10), "battery": (2, 60), "quick": (1, 6), "full": (3, 12)}[mode], options.apk)
    RESULTS.mkdir(exist_ok=True)
    same = lambda r: r["mode"] == mode and r["device"]["model"] == result["device"]["model"]
    earlier = [r for path in sorted(RESULTS.glob("*.json")) if same(r := json.loads(path.read_text()))]
    path = RESULTS / f"{result['date'][:16].replace(':', '')}-{result['commit']}-{mode}.json"
    path.write_text(json.dumps(result, ensure_ascii=False, indent=None, separators=(",", ":")).replace('{"name"', '\n{"name"') + "\n")
    report(result, earlier[-1] if earlier else None)
    print(f"\nKayıt: {path.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
