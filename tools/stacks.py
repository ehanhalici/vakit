"""Örneklenen çağrı yığınlarını işin parçalarına böler: işlemcinin zamanı neye gidiyor?

Telefonda simpleperf (tools/benchmark.py --profile), masaüstünde gperftools (tools/play.py --profile) örnekler.
İkisi de sistemin ayarlarına dokunmadan çalışır.
"""
import array
import collections
import pathlib
import re
import subprocess

# Yığında adı geçen ilk satır geçerlidir; ayrıntılı olan üsttedir.
PARTS = [
    ("Kıyı ve sınır çizgileri", r"\bdraw_line\b|\badd_point\b|MapView::draw_line"),
    ("Yakın karanın dolgusu", r"MapView::(draw_ground|cut_rows)"),
    ("Harita katmanının kalanı", r"MapView::(paint_land|update_layer|draw_land)"),
    ("Yakın haritanın yüklenmesi", r"Borders::|load_detail|ground_color|water_color|World::elevation"),
    ("Vakit renklerinin hesabı", r"PeriodCurves|PrayerCalendar"),
    ("Yer adları", r"MapView::(draw_labels|find_labels)"),
    ("Gece ve vakit renkleri", r"MapView::draw_(night|bands|periods)|night_bands"),
    ("İmlecin altındaki yer", r"\bdescribe\b|Places::nearest|World::country_at"),
    ("Vakit hesabı", r"calculate_day|sun_events|moon_events|solar_prayer_times|sun_path|iau[A-Z]"),
    ("Ekran kartına gönderme", r"RenderDrawData"),
    ("Paneller, düğmeler, yazılar", r"App::frame|ImGui::|ImDrawList"),
    ("Ekran kartı sürücüsü", r"GLES|libEGL|libgallium|nvidia|libGLX|libGL\."),
    ("Girdi ve olay döngüsü", r"PollEvents|WaitEvents|Program::(poll|handle_input|run)|android_app"),
    ("Çekirdek", r"^\[kernel|kallsyms"),
]
REST = "Öbür"


def read(path):
    """gperftools kaydındaki yığınlar: [["içteki işlev", ..., "dıştaki"], ...].

    Biçim: 64 bitlik [0, 3, 0, aralık, 0], sonra [kaç kez, derinlik, adresler...], sonda [0, 1, 0] ve bellek haritası.
    """
    data = pathlib.Path(path).read_bytes()
    words = array.array("Q", data[: len(data) // 8 * 8])
    at, taken = 5, []
    while words[at]:
        count, depth = words[at], words[at + 1]
        # Çağıranların adresi dönüş yeridir; çağrının kendisi bir önceki bayttadır.
        taken.append((count, [pc - (i > 0) for i, pc in enumerate(words[at + 2 : at + 2 + depth])]))
        at += 2 + depth
    files = []
    for line in data[(at + 3) * 8 :].decode(errors="replace").splitlines():
        if m := re.match(r"([0-9a-f]+)-([0-9a-f]+) \S+ ([0-9a-f]+) \S+ \S+\s+(/.*)", line):
            files.append((int(m[1], 16), int(m[2], 16), int(m[3], 16), m[4]))
    program = next(path for _, _, _, path in files if path.endswith("/main"))
    base = min(low for low, _, _, path in files if path == program)
    names, ours = {}, []
    for pc in {pc for _, steps in taken for pc in steps}:
        path = next((p for low, high, _, p in files if low <= pc < high), "?")
        names[pc] = [pathlib.Path(path).name]
        if path == program:
            ours.append(pc)
    # Satır içine alınmış işlevler de ayrı adım olur.
    text = subprocess.run(["addr2line", "-afiCe", program], input="\n".join(hex(pc - base) for pc in ours), capture_output=True, text=True).stdout
    for pc, block in zip(ours, re.split(r"^0x[0-9a-f]+\n", text, flags=re.M)[1:]):
        names[pc] = block.splitlines()[::2]
    return [[name for pc in steps for name in names[pc]] for count, steps in taken for _ in range(count)]


def split(stacks):
    """[["içteki işlev", ..., "dıştaki"], ...] → {parça: yüzde}, büyükten küçüğe."""
    known = {}

    def part(name):
        if name not in known:
            known[name] = next((i for i, (_, pattern) in enumerate(PARTS) if re.search(pattern, name)), len(PARTS))
        return known[name]

    def title(stack):
        i = min(map(part, stack))
        if i < len(PARTS):
            return PARTS[i][0]
        library = next((m[0] for name in stack if (m := re.match(r"[\w+-]+\.(so|oat|odex)", name))), None)
        return f"Kitaplık: {library}" if library else REST

    count = collections.Counter(map(title, filter(None, stacks)))
    total = max(1, sum(count.values()))
    return {name: n / total * 100 for name, n in count.most_common()}


def functions(stacks, ours, limit=12):
    """Kendi işlevlerimizden, çağırdıklarıyla birlikte en çok zaman alanlar: [(işlev, yüzde)]."""
    count = collections.Counter()
    for stack in stacks:
        count.update({re.sub(r"\(.*", "", name) for name in stack if re.search(ours, name)})
    return [(name, n / max(1, len(stacks)) * 100) for name, n in count.most_common(limit)]


def rows(profiles, cpu, titles, number):
    """Tablo: her senaryoda her parçanın yükü, % tek çekirdek."""
    shown = [name for name in titles if name in profiles]
    parts = sorted({part for p in profiles.values() for part in p}, key=lambda part: -max(profiles[s].get(part, 0) * cpu[s] for s in shown))
    cell = lambda s, part: number(profiles[s][part] * cpu[s] / 100) if profiles[s].get(part, 0) * cpu[s] >= 5 else "·"
    return ["", *[titles[s] for s in shown]], [[part, *[cell(s, part) for s in shown]] for part in parts if any(cell(s, part) != "·" for s in shown)]
