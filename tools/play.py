#!/usr/bin/env python3
"""Masaüstü programıyla uzun süre, rastgele oynar: donmayı yakalar, CPU, bellek ve yanıt süresini ölçer.

    make benchmark-pc                       4 kopya görünmeyen ekranlarda, 5 dakika
    make benchmark-pc ARGS="--minutes 60"   daha uzun
    make benchmark-pc ARGS=--screen         kendi ekranında, gerçek ekran kartıyla; pencere görünür kalmalı
    make benchmark-pc ARGS="--seed 7"       7 numaralı oyunu baştan oynar (hatayı yinelemek için)
    make profile-pc                         oynamadan, işlemci zamanının hangi işe gittiğini ölçer

Olaylar doğrudan Vakit'in penceresine gönderilir; fare imleci oynamaz, başka pencerelere dokunulmaz. Ayarlar
geçici bir klasördedir. Her birkaç hareketten sonra programın yanıt verip vermediğine, haritanın sürüklenince
kayıp kaymadığına ve dokunulmayınca dinlenip dinlenmediğine bakılır. Donarsa son hareketler, ekran görüntüsü ve
çağrı yığını build/play/ altına yazılır.
"""
import argparse
import collections
import ctypes
import datetime
import json
import os
import pathlib
import random
import re
import resource
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

import numpy
from Xlib import XK, X, display, protocol

import stacks
from benchmark import RESULTS, ROOT, number, table

OUTPUT = ROOT / "build/play"
SIZE = (1360, 860)
# Bu boyda programdaki yerler (ui/app.cpp arrange_broad)
MAP_LEFT, MAP_TOP, MAP_RIGHT, MAP_BOTTOM = 481, 32, 1340, 462  # yer seçilirken aşağıya uzar
CENTER = (MAP_LEFT + MAP_RIGHT) / 2, (MAP_TOP + MAP_BOTTOM) / 2
PERIODS, PLACE, METHOD, DATE, TIMELINE = (580, 435), (100, 750), (100, 815), (118, 91), 549
CHECKED = "--checked" in sys.argv  # tools/analyze.py: program denetim bayraklarıyla derlenmiş, yavaştır
PATIENCE = 12 if CHECKED else 3  # saniye; bundan uzun yanıtsızlık donmadır
SCENARIOS = {"idle": "Harita, dokunulmuyor", "periods": "Vakitler görünümü, dokunulmuyor", "pan": "Dünya haritasını kaydırma",
             "zoom": "Tekerlekle yakınlaştırma", "select": "Yer seçiminde kaydırma", "hidden": "Pencere gizli"}


class Frozen(Exception):
    pass


def allow_debugger():
    """Donarsa yığınına bakılabilsin (Linux, kardeş süreçlere bunu kapatır) ve bilgisayarın belleğini tüketemesin."""
    ctypes.CDLL(None).prctl(0x59616D61, ctypes.c_ulong(-1), 0, 0, 0)  # PR_SET_PTRACER, herkes
    if not CHECKED:  # denetim derlemesi terabaytlarca adres ayırır, çoğuna dokunmaz
        resource.setrlimit(resource.RLIMIT_DATA, (6 << 30, 6 << 30))


class Window:
    """Programın bir kopyası ve penceresi."""

    def __init__(self, program, screen, name, profiled=False, first=False):
        self.name, self.history = name, collections.deque(maxlen=40)
        self.folder = tempfile.mkdtemp(prefix="vakit-play-")
        settings = pathlib.Path(self.folder, "vakit/vakit.conf")  # ayar yoksa program yer seçimiyle açılır
        if not first and not settings.exists():
            settings.parent.mkdir(exist_ok=True)
            settings.write_text("enlem = 38.72868\nboylam = 34.38236\n")
        environment = dict(os.environ, DISPLAY=screen, XDG_CONFIG_HOME=self.folder, LP_NUM_THREADS="4")  # yazılımsal çizim bütün çekirdekleri tutmasın
        if profiled:
            environment.update(LD_PRELOAD=os.environ["VAKIT_PROFILER"], CPUPROFILE=self.folder + "/cpu", CPUPROFILESIGNAL="12", CPUPROFILE_FREQUENCY="1000")
        begin = time.time()
        self.process = subprocess.Popen([program], env=environment, stderr=open(OUTPUT / f"{name}.txt", "w"), preexec_fn=allow_debugger)
        self.display = display.Display(screen)
        self.window = None
        while self.window is None:
            if time.time() - begin > 60 or self.process.poll() is not None:
                raise Frozen("pencere açılmadı")
            time.sleep(0.02)
            self.window = self.find(self.display.screen().root)
        while len(numpy.unique(self.pixels(0, 0, 200, 200))) < 20 and time.time() - begin < 60:
            time.sleep(0.02)
        self.ready = time.time() - begin
        self.mouse = (5, 5)
        self.send(protocol.event.EnterNotify, detail=0, mode=0, flags=3)
        time.sleep(0.5)

    def close(self):
        """Kullanıcı gibi kapatır; sızıntı ancak program kendi biterse görülür."""
        if self.process.poll() is None and self.window:
            atom = self.display.intern_atom
            message = protocol.event.ClientMessage(window=self.window, client_type=atom("WM_PROTOCOLS"), data=(32, [atom("WM_DELETE_WINDOW"), 0, 0, 0, 0]))
            self.window.send_event(message, event_mask=0, propagate=False)
            self.display.sync()
        try:
            self.process.wait(PATIENCE * 2)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()
        self.stop_watcher()
        shutil.rmtree(self.folder)

    def stop_watcher(self):
        """Oyun alarm kurduysa arkada bekçi kalmıştır (desktop/alarm.cpp); ayar klasöründen tanınır."""
        for process in pathlib.Path("/proc").glob("[0-9]*"):
            try:
                ours = b"--bekci" in (process / "cmdline").read_bytes().split(b"\0") and f"XDG_CONFIG_HOME={self.folder}".encode() in (process / "environ").read_bytes().split(b"\0")
                if ours:
                    os.kill(int(process.name), signal.SIGTERM)
            except OSError:
                pass  # süreç bitti veya başkasının

    def findings(self):
        """Denetim derlemesinin yazdıkları (tools/analyze.py)."""
        text = (OUTPUT / f"{self.name}.txt").read_text(errors="replace")
        return sorted(set(re.findall(r"^.*runtime error: .*$|^SUMMARY: \w+Sanitizer: .*$", text, re.M)))

    def find(self, parent):
        try:
            for child in parent.query_tree().children:
                pid = child.get_full_property(self.display.intern_atom("_NET_WM_PID"), X.AnyPropertyType)
                if pid and pid.value[0] == self.process.pid and child.get_attributes().map_state == X.IsViewable:
                    return child
                if found := self.find(child):
                    return found
        except Exception:  # pencere o sırada kapanmış olabilir
            pass
        return None

    @property
    def size(self):
        g = self.window.get_geometry()
        return g.width, g.height

    # --- Girdi ---

    def send(self, kind, **fields):
        x, y = self.mouse
        self.window.send_event(kind(time=X.CurrentTime, root=self.display.screen().root, window=self.window, child=X.NONE, same_screen=1,
                                    root_x=x, root_y=y, event_x=x, event_y=y, state=0, **fields), event_mask=0, propagate=False)
        self.display.sync()

    def move(self, x, y):
        self.mouse = int(x), int(y)
        self.send(protocol.event.MotionNotify, detail=0)

    def button(self, down, which=1):
        self.send(protocol.event.ButtonPress if down else protocol.event.ButtonRelease, detail=which)

    def click(self, x, y, hold=0.05):
        self.move(x, y)
        self.button(True)
        time.sleep(hold)
        self.button(False)

    def type(self, text):
        for letter in text:
            code = self.display.keysym_to_keycode(XK.string_to_keysym(letter))
            for kind in (protocol.event.KeyPress, protocol.event.KeyRelease):
                self.send(kind, detail=code)
            time.sleep(0.05)

    def escape(self):
        for kind in (protocol.event.KeyPress, protocol.event.KeyRelease):
            self.send(kind, detail=9)

    def drag(self, x, y, dx, dy, steps, pause):
        self.move(x, y)
        time.sleep(0.03)
        self.button(True)
        for i in range(1, steps + 1):
            time.sleep(pause)
            self.move(x + dx * i / steps, y + dy * i / steps)
        self.button(False)

    def whole_world(self):
        for _ in range(3 if CHECKED else 1):  # yavaş derlemede iki tık çift sayılmayabilir
            for _ in range(2):
                self.click(*CENTER, 0.03)
                time.sleep(0.04)
            time.sleep(1)

    # --- Gözlem ---

    def pixels(self, x, y, width, height):
        image = self.window.get_image(int(x), int(y), int(width), int(height), X.ZPixmap, 0xFFFFFFFF)
        return numpy.frombuffer(image.data, numpy.uint8).reshape(int(height), int(width), 4)[:, :, :3].astype(int)

    def until_change(self, area, before, what, least=0.003):
        """Alan değişene kadar geçen süre."""
        begin = time.time()
        while time.time() - begin < PATIENCE:
            if self.process.poll() is not None:
                raise Frozen(f"program kapandı ({self.process.returncode})")
            if (numpy.abs(self.pixels(*area) - before) > 8).mean() > least:
                return time.time() - begin
            time.sleep(0.002)
        raise Frozen(what)

    def cpu(self):
        fields = pathlib.Path(f"/proc/{self.process.pid}/stat").read_text().rsplit(")", 1)[1].split()
        return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")

    def memory(self):
        return int(re.search(r"VmRSS:\s+(\d+)", pathlib.Path(f"/proc/{self.process.pid}/status").read_text())[1]) / 1024

    # --- Denetim ---

    def check(self, idle=False):
        """Açık ne varsa kapatır; sonra program yanıt vermeli, harita kaymalıdır."""
        for _ in range(2):
            self.escape()
            time.sleep(0.12)
        middle = (CENTER[0] - 350, CENTER[1] - 120, 700, 240)
        self.move(*CENTER)
        time.sleep(0.15)
        button = (PERIODS[0] - 85, PERIODS[1] - 17, 170, 34)
        before = self.pixels(*button)
        self.click(*PERIODS)
        self.until_change(button, before, "düğme yanıt vermiyor")
        # Bütün dünya görünürken tekerlek, 1.1.0'da programı sonsuz döngüye sokuyordu.
        self.whole_world()
        before = self.pixels(*middle)
        self.button(True, 4), self.button(False, 4)
        self.until_change(middle, before, "tekerlek yanıt vermiyor")
        self.whole_world()  # yakınken deniz tek renktir, kaydığı görünmez
        before = self.pixels(*middle)
        self.drag(CENTER[0] + 60, CENTER[1], -170, 0, 6, 0.012)
        delay = self.until_change(middle, before, "harita sürüklenince kaymıyor")
        self.click(*PERIODS)
        if idle:
            for _ in range(4):  # yakın harita gibi arka plan işleri bitsin
                time.sleep(1)
                begin = self.cpu()
                time.sleep(1.5)
                if (self.cpu() - begin) / 1.5 < 0.35:
                    return delay
            raise Frozen("dokunulmadığı hâlde sürekli çiziyor")
        return delay

    def check_search(self):
        """Yer seçimi her açılışta boş bir arama kutusuyla başlamalı ve yazılanı almalıdır."""
        box, first = (MAP_LEFT + 52, MAP_TOP + 24, 330, 40), None
        for _ in range(3):
            self.click(*PLACE)
            time.sleep(1.5 if CHECKED else 0.8)
            empty = self.pixels(*box)
            first = empty if first is None else first
            if (numpy.abs(empty - first) > 40).mean() > 0.015:  # yanıp sönen imleç bunun beşte biridir
                raise Frozen("arama kutusunda önceki yazı kalıyor")
            self.type("rize")
            self.until_change(box, empty, "arama kutusu yazılanı almıyor", 0.015)
            time.sleep(1.5 if CHECKED else 0.5)
            for _ in range(2):
                self.escape()
                time.sleep(0.3)
            time.sleep(0.6)

    def report(self, reason):
        """Donmanın izini saklar: hareketler, görüntü, çağrı yığını."""
        lines = [f"{self.name}: {reason}", "Son hareketler:", *self.history]
        try:
            w, h = self.size
            image = self.pixels(0, 0, w, h)[:, :, ::-1].astype(numpy.uint8)
            (OUTPUT / f"{self.name}.ppm").write_bytes(b"P6 %d %d 255\n" % (w, h) + image.tobytes())
        except Exception as error:
            lines.append(f"görüntü alınamadı: {error}")
        if self.process.poll() is None:
            lines += ["Durum: " + pathlib.Path(f"/proc/{self.process.pid}/stat").read_text(), f"CPU: {self.cpu():.2f} sn"]
            stack = subprocess.run(["gdb", "-batch", "-p", str(self.process.pid), "-ex", "thread 1", "-ex", "bt 16", "-ex", "info threads"], capture_output=True, text=True).stdout
            lines += [line for line in stack.splitlines() if line.startswith("#") or "Thread 0x" in line]
        (OUTPUT / f"{self.name}-donma.txt").write_text("\n".join(lines) + "\n")
        print(f"*** {reason}\n    İz: {(OUTPUT / f'{self.name}-donma.txt').relative_to(ROOT)}", flush=True)


def play(window, seed, end, resize):
    """`end`e kadar rastgele oynar; (denetim sayısı, yanıt süreleri) döner."""
    chance = random.Random(seed)
    pick, between = chance.choice, chance.uniform
    delays, first = [], window.memory()

    def periods():
        for _ in range(pick([1, 2, 2, 2, 3, 5])):
            window.click(*PERIODS, pick([0, 0.004, 0.02, 0.08]))
            time.sleep(pick([0, 0, 0.01, 0.03, 0.06, 0.1, 0.25, 0.7]))

    def drag():
        window.drag(between(MAP_LEFT + 200, MAP_RIGHT - 200), between(MAP_TOP + 100, MAP_BOTTOM - 80), between(-280, 280), between(-90, 90), pick([1, 3, 10, 30]), pick([0, 0.004, 0.016]))

    def wheel():
        window.move(between(MAP_LEFT + 20, MAP_RIGHT - 20), between(MAP_TOP + 60, MAP_BOTTOM - 60))
        which = pick([4, 4, 5])
        for _ in range(pick([1, 4, 12, 25])):
            window.button(True, which), window.button(False, which)
            time.sleep(pick([0, 0.01, 0.05]))

    def double():
        for _ in range(2):
            window.click(between(MAP_LEFT + 20, MAP_RIGHT - 20), between(MAP_TOP + 60, MAP_BOTTOM - 80), 0.02)

    def place():  # yer seçimi: aç, haritadan seç, kapat
        window.click(*PLACE)
        time.sleep(between(0, 0.8))
        for _ in range(pick([0, 1, 3])):
            window.click(between(MAP_LEFT + 20, MAP_RIGHT - 20), between(MAP_TOP + 80, SIZE[1] - 60))
            time.sleep(between(0, 0.2))
        if pick([True, False]):
            wheel(), drag()
        window.escape()

    def timeline():  # günün başka bir anı; bazen "Şimdi"ye dönülmez
        window.drag(between(MAP_LEFT + 20, MAP_RIGHT - 20), TIMELINE, between(-300, 300), 0, 12, 0.008)

    def days():
        for _ in range(pick([1, 3, 8])):
            window.click(DATE[0] + pick([-72, 72]), DATE[1])
            time.sleep(pick([0, 0.05]))

    def calendar():
        window.click(*DATE)
        time.sleep(between(0, 0.3))
        window.click(between(50, 340), between(150, 400))

    def settings():
        window.click(*METHOD)
        time.sleep(between(0.05, 0.3))
        window.click(between(50, 390), between(400, 780))

    def alarm():  # bir vaktin satırını açar, işaretlere basar ve sürükler
        window.click(between(45, 425), between(250, 680))
        for _ in range(pick([1, 3, 6])):
            time.sleep(between(0, 0.2))
            window.click(pick([between(30, 435), 41, 426]), between(250, 700))
        window.drag(between(45, 425), between(250, 700), between(-150, 150), 0, 8, 0.01)

    def shape():
        for _ in range(pick([1, 4])):
            window.window.configure(width=pick([390, 500, 700, 844, 1000, 1200, 1360, 1920]), height=pick([390, 640, 844, 860, 1040]))
            window.display.sync()
            time.sleep(between(0, 0.3))
        broad()

    def broad():  # imsakiyesi solda duran pencerenin öbür boyları
        width, height = pick([(1200, 700), (1300, 1040), (1500, 820), (1920, 1040)])
        window.window.configure(width=width, height=height)
        window.display.sync()
        time.sleep(0.2)
        for _ in range(pick([2, 6])):
            window.click(between(0, width), between(0, height))
            time.sleep(between(0, 0.2))
        window.drag(between(width / 2, width - 60), between(80, height / 2), between(-280, 280), between(-90, 90), 10, 0.004)
        window.window.configure(width=SIZE[0], height=SIZE[1])
        window.display.sync()
        time.sleep(0.2)

    def hide():
        window.window.unmap(), window.display.sync()
        time.sleep(between(0, 1.5))
        window.window.map(), window.display.sync()
        time.sleep(1.1)

    def tour():
        """Arka planda iş yapan her şeyi, çizim sürerken bir kez çalıştırır; denetim araçları ancak çalışan kodu görür."""
        middle = CENTER
        window.whole_world()
        window.move(*middle)
        for which in [4] * 16 + [5] * 6:  # gök görünürken yakın harita yüklenir
            window.button(True, which), window.button(False, which)
            time.sleep(0.03)
        window.click(*PERIODS)  # yüklenirken vakitler boyanır, gün ve yöntem değişir
        days(), settings(), calendar(), alarm()
        window.escape()
        window.drag(*middle, -250, 60, 20, 0.016)
        time.sleep(3)
        window.click(*PERIODS)
        place(), timeline(), shape(), hide()
        window.escape()

    actions = [periods] * 6 + [drag] * 4 + [wheel] * 3 + [double, place, place, timeline, days, calendar, settings, alarm] + ([shape, hide] if resize else [])
    count = 0
    window.check_search()
    if CHECKED:
        tour()
    while time.time() < end:
        for _ in range(chance.randint(1, 6)):
            action = pick(actions)
            window.history.append(f"{time.strftime('%H:%M:%S')} {action.__name__}")
            action()
            time.sleep(pick([0, 0, 0.05, 0.4]))
        count += 1
        delays.append(window.check(idle=count % 5 == 0))
    return {"checks": count, "delays": delays, "memory_before": first, "memory_after": window.memory()}


def measure(window, hide, sampled=False):
    """Telefondaki senaryoların masaüstündeki karşılığı (tools/benchmark.py)."""
    across, middle = CENTER
    result = {}

    def scenario(name, load=None, pause=0.2, seconds=5):
        """Önce el gibi kesintisiz hareketle CPU, sonra her harekette ekranın değişmesi beklenerek yanıt süresi."""
        if sampled:
            window.process.send_signal(signal.SIGUSR2)  # örneklemeyi başlatır; ikincisi bitirir
        begin, cpu, step = time.time(), window.cpu(), 0
        while time.time() - begin < seconds:
            if load:
                load(step)
                step += 1
            time.sleep(pause)
        result[name] = {"cpu": (window.cpu() - cpu) / (time.time() - begin) * 100, "memory": window.memory()}
        if sampled:
            window.process.send_signal(signal.SIGUSR2)
            time.sleep(0.5)
            taken = stacks.read(f"{window.folder}/cpu.{len(result) - 1}")
            result[name].update(parts=stacks.split(taken), functions=stacks.functions(taken, r"^(MapView|App|vakit|Canvas|Im)|^\(anonymous|^render|^show_|^draw_"))
            return
        if load:
            time.sleep(0.5)
            area, delays, begin = (across - 300, middle - 60, 600, 120), [], time.time()
            while time.time() - begin < 3:
                before = window.pixels(*area)
                load(step + len(delays))
                started = time.time()
                while time.time() - started < PATIENCE and (numpy.abs(window.pixels(*area) - before) > 4).mean() < 0.005:
                    time.sleep(0.001)
                delays.append((time.time() - started) * 1000)
                time.sleep(0.016)
            delays.sort()
            result[name].update(p50=delays[len(delays) // 2], p95=delays[len(delays) * 95 // 100], longest=delays[-1])

    def pan(name):
        window.move(across, middle)
        window.button(True)
        scenario(name, lambda i: window.move(across + 12 * abs((i + 1) % 60 - 30), middle), 0.016)
        window.button(False)

    time.sleep(2)
    scenario("idle")
    window.click(*PERIODS)
    time.sleep(1)
    scenario("periods")
    window.click(*PERIODS)
    pan("pan")

    def wheel(i):  # on beş tık içeri, on beş tık dışarı
        which = 4 if i % 30 < 15 else 5
        window.button(True, which), window.button(False, which)
    window.whole_world()  # hep aynı yerden başlasın; açık denizde yakınlaşınca görüntü değişmez
    scenario("zoom", wheel, 0.04)
    window.click(*PLACE)
    time.sleep(1.5)
    pan("select")
    window.escape()
    if hide:
        window.window.unmap(), window.display.sync()
        time.sleep(1)
        scenario("hidden")
        window.window.map(), window.display.sync()
        time.sleep(1.2)
    return result


def report(result, before=None):
    old = before["scenarios"] if before else {}

    def cell(name, part, digits=0, least=5.0):
        if part not in result["scenarios"].get(name, {}):
            return "–"
        now = result["scenarios"][name][part]
        text, past = number(now, digits), old.get(name, {}).get(part)
        if past is not None and abs(now - past) > max(least, 0.25 * past):
            text += f" ({'+' if now > past else ''}{number(now - past, digits)})"
        return text

    print(f"\nVakit masaüstü ({result['commit']}{' + değişiklik' if result['changed'] else ''}) · {result['device']['model']}")
    if before:
        print(f"Karşılaştırılan: {before['commit']}, {before['date'][:16].replace('T', ' ')}")
    table("Senaryolar (CPU: % tek çekirdek; yanıt: hareketten ekranın değişmesine, ms)", ["", "CPU", "yanıt ortanca", "yanıt %95", "en uzun", "bellek MB"],
          [[title, cell(s, "cpu", 1, 3.0), cell(s, "p50"), cell(s, "p95", 0, 15), cell(s, "longest", 0, 40), cell(s, "memory", 0, 20)]
           for s, title in SCENARIOS.items() if s in result["scenarios"]])
    if result["mode"] == "pc-profile":
        table("İşlemci neye gidiyor (% tek çekirdek)", *stacks.rows({s: v["parts"] for s, v in result["scenarios"].items()},
                                                                      {s: v["cpu"] for s, v in result["scenarios"].items()}, SCENARIOS, number))
        for s in ("pan", "zoom", "select"):
            table(f"{SCENARIOS[s]}: işlevler, çağırdıklarıyla (%)", ["", ""], [[name[:90], number(share)] for name, share in result["scenarios"][s]["functions"]])
        return
    table("Uzun oyun", ["", "denetim", "sonuç", "en geç yanıt ms", "bellek MB"],
          [[f"{g['seed']} numara", g["checks"], g["failure"] or "sorunsuz", number(max(g["delays"], default=0) * 1000, 0),
            f"{number(g['memory_before'], 0)} → {number(g['memory_after'], 0)}"] for g in result["games"]])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--minutes", type=float, default=5)
    parser.add_argument("--screen", action="store_true", help="görünmeyen ekran yerine kendi ekranında")
    parser.add_argument("--seed", type=int, help="yalnız bu oyunu oynar")
    parser.add_argument("--profile", action="store_true", help="oynamadan, işlemci zamanını işlevlere böler")
    parser.add_argument("--checked", action="store_true", help="ölçmeden oynar; programın denetim bulgularını da hata sayar")
    parser.add_argument("--program", type=lambda path: pathlib.Path(path).resolve(), default=ROOT / "main")
    options = parser.parse_args()
    OUTPUT.mkdir(parents=True, exist_ok=True)
    begin = time.time()
    seeds = [options.seed] if options.seed is not None else [int(begin) % 100000 + i for i in range(1 if options.screen else 2 if options.checked else 4)]
    games, scenarios, servers, lock = [], {}, [], threading.Lock()

    def game(seed, screen):
        result = {"seed": seed, "checks": 0, "delays": [], "memory_before": 0, "memory_after": 0, "failure": ""}
        window = None
        try:
            window = Window(options.program, screen, f"oyun-{seed}{'-' + options.program.parent.name if options.checked else ''}")
            result.update(play(window, seed, begin + options.minutes * 60, resize=not options.screen))
        except Frozen as error:
            result["failure"] = str(error)
            if window:
                window.report(f"{seed} numaralı oyun: {error}")
        except Exception as error:  # pencere kapandıysa X hata verir
            result["failure"] = f"{type(error).__name__}: {error}"
            if window:
                window.report(f"{seed} numaralı oyun: {result['failure']}")
        finally:
            if window:
                window.close()
                for line in window.findings():
                    print(f"*** {line.replace(f'{ROOT}/', '')}\n    İz: {(OUTPUT / f'{window.name}.txt').relative_to(ROOT)}", flush=True)
                    result["failure"] = result["failure"] or "denetim bulgusu"
        with lock:
            games.append(result)

    try:
        screens = []
        for _ in seeds:
            if options.screen:
                screens.append(os.environ["DISPLAY"])
                continue
            reader, writer = os.pipe()
            servers.append(subprocess.Popen(["Xvfb", "-displayfd", str(writer), "-screen", "0", "1920x1040x24", "-nolisten", "tcp"], pass_fds=[writer], stderr=subprocess.DEVNULL))
            os.close(writer)
            screens.append(":" + os.read(reader, 16).decode().strip())
        if not options.checked:
            window = Window(options.program, screens[0], "olcum", options.profile)
            ready = window.ready
            try:
                scenarios = measure(window, hide=not options.screen, sampled=options.profile)
            finally:
                window.close()
        if options.profile:
            seeds = []
        else:
            print(f"Ölçüm bitti; {options.minutes:g} dakika oynanıyor: {', '.join(map(str, seeds))}", flush=True)
        begin = time.time()
        threads = [threading.Thread(target=game, args=pair) for pair in zip(seeds, screens)]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join()
    finally:
        for server in servers:
            server.terminate()
    if options.checked:
        sys.exit(any(g["failure"] for g in games))
    git = lambda *a: subprocess.run(["git", *a], cwd=ROOT, capture_output=True, text=True).stdout.strip()
    result = {"date": datetime.datetime.now().isoformat(timespec="seconds"), "mode": "pc-profile" if options.profile else "pc", "commit": git("rev-parse", "--short", "HEAD"),
              "changed": bool(git("status", "--porcelain", "--untracked-files=no")), "ready_ms": ready * 1000,
              "device": {"model": "kendi ekranı" if options.screen else "görünmeyen ekran, yazılımsal çizim"}, "scenarios": scenarios, "games": games}
    RESULTS.mkdir(exist_ok=True)
    earlier = [r for path in sorted(RESULTS.glob(f"*-{result['mode']}.json")) if (r := json.loads(path.read_text()))["device"] == result["device"]]
    path = RESULTS / f"{result['date'][:16].replace(':', '')}-{result['commit']}-{result['mode']}.json"
    path.write_text(json.dumps(result, ensure_ascii=False, separators=(",", ":")) + "\n")
    report(result, earlier[-1] if earlier else None)
    print(f"\nKayıt: {path.relative_to(ROOT)}")
    sys.exit(any(g["failure"] for g in games))


if __name__ == "__main__":
    main()
