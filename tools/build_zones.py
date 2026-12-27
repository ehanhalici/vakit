#!/usr/bin/env python3
"""data/zones.tsv: data/places.bin'de geçen saat dilimlerinin UTC farkları.

Telefonların kendi saat dilimi verisi yıllarca eski kalabildiği ve Windows'ta IANA verisi
bulunmadığı için veri programla gelir; sisteminki daha yeniyse program onu kullanır. İlk satırdaki
sürüm bunun içindir. Kaynak, IANA tz veritabanıdır (kamu malı):

    python3 tools/build_zones.py /etc/zoneinfo/tzdata.zi

`zic` gerekir (nix-shell -p tzdata.bin). Satır biçimi, sekmeyle ayrılmış:
    ad, son geçişten sonraki kural (POSIX TZ), ilk fark, geçişler ("an:fark an:fark ...")
Anlar Unix zamanı, farklar UTC'nin doğusuna saniyedir.
"""
import pathlib
import struct
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent


def read_zone(path):
    data = path.read_bytes()
    header = struct.Struct(">4s c 15x 6I")

    def counts(at):
        magic, _, isut, isstd, leap, times, types, chars = header.unpack_from(data, at)
        assert magic == b"TZif"
        return isut, isstd, leap, times, types, chars

    isut, isstd, leap, times, types, chars = counts(0)  # 32 bitlik bölüm atlanır
    at = header.size + times * 5 + types * 6 + chars + leap * 8 + isstd + isut
    isut, isstd, leap, times, types, chars = counts(at)
    at += header.size
    moments = struct.unpack_from(f">{times}q", data, at)
    indices = data[at + times * 8:at + times * 9]
    offsets = [struct.unpack_from(">i", data, at + times * 9 + i * 6)[0] for i in range(types)]
    end = at + times * 9 + types * 6 + chars + leap * 12 + isstd + isut
    rule = data[end:].strip(b"\n").decode("ascii")
    transitions, current = [], offsets[0]
    for i, (moment, index) in enumerate(zip(moments, indices)):
        # Yalnız adı değişenler atlanır; sonuncusu kuralın başladığı an olduğu için kalır.
        if offsets[index] != current or i == times - 1:
            current = offsets[index]
            transitions.append(f"{moment}:{current}")
    return rule, offsets[0], transitions


def main():
    source = pathlib.Path(sys.argv[1])
    version = source.open().readline().split()[-1]
    # Dosya, ilk satırı saat dilimleri olan bir yazıyla başlar (src/packed.hpp).
    names = sorted(filter(None, (ROOT / "data/places.bin").read_bytes()[4:].split(b"\n", 1)[0].decode().split("\t")))
    with tempfile.TemporaryDirectory() as folder:
        subprocess.run(["zic", "-b", "slim", "-d", folder, str(source)], check=True)
        lines = [f"# IANA tz {version}; tools/build_zones.py"]
        for name in names:
            rule, first, transitions = read_zone(pathlib.Path(folder, name))
            lines.append(f"{name}\t{rule}\t{first}\t{' '.join(transitions)}")
    (ROOT / "data/zones.tsv").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{len(names)} saat dilimi, sürüm {version}")


main()
