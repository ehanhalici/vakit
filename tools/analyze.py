#!/usr/bin/env python3
"""Kodda gizli duran hataları arar; hepsi aynı anda çalışır, ~2 dakika.

    make analyze

- tidy:    clang-tidy. Derlemeden, koda bakarak: taşma, ondalık sayaçlı döngü, yanlış kilit, kullanılmış nesne...
- memory:  AddressSanitizer, UBSan ve LeakSanitizer. Testler ve rastgele oyun çalışırken: sınır dışı erişim, sızıntı,
           sıfıra bölme, tanımsız davranış.
- thread:  ThreadSanitizer. Aynı testler ve oyun; iki iş parçacığının aynı belleğe kilitsiz dokunması.

Bulgu varsa yerini yazar ve hatayla biter. Ayrıntılar build/play/ altındadır.
"""
import concurrent.futures
import os
import re
import subprocess
import sys

from benchmark import ROOT

CHECKS = ",".join(["-*", "clang-analyzer-*", "concurrency-*", "bugprone-*", "cert-flp30-c",
                   # Biçimle ilgili olanlar, ya da burada yanlış alarm verenler
                   "-concurrency-mt-unsafe", "-bugprone-easily-swappable-parameters", "-bugprone-narrowing-conversions",
                   "-bugprone-implicit-widening-of-multiplication-result"])
TESTS = ["settings", "timezone", "places", "sun", "moon", "eclipse", "hijri", "prayer", "diyanet", "widget", "alarm", "marks", "camera", "worker", "scene", "bands", "labels", "text"]
FOUND = re.compile(r"runtime error:|ERROR: AddressSanitizer|ERROR: LeakSanitizer|WARNING: ThreadSanitizer")


def tidy(path):
    out = subprocess.run(["clang-tidy", "--quiet", "-p", "build/pc", path, f"--checks={CHECKS}"], cwd=ROOT, capture_output=True, text=True).stdout
    return sorted({line.replace(f"{ROOT}/", "") for line in out.splitlines()
                   if re.search(r"(warning|error):", line) and re.match(rf"{ROOT}/(src|ui|desktop)/", line)})


def test(kind, name):
    run = subprocess.run([ROOT / f"build/{kind}/test_{name}"], cwd=ROOT, capture_output=True, text=True)
    lines = [line for line in (run.stdout + run.stderr).splitlines() if FOUND.search(line) or line.startswith("HATA")]
    return lines or ([f"test_{name} {run.returncode} ile bitti"] if run.returncode else [])


def play(kind):
    run = subprocess.run([sys.executable, "tools/play.py", "--checked", "--minutes", "0.8", "--program", f"build/{kind}/main"], cwd=ROOT, capture_output=True, text=True)
    return [line for line in run.stdout.splitlines() if line.startswith("***")] or ([run.stderr[-500:] or "oyun başarısız"] if run.returncode else [])


def main():
    suppressions = ROOT / "tools/suppressions"
    os.environ.update(
        ASAN_OPTIONS="detect_stack_use_after_return=1:strict_string_checks=1", UBSAN_OPTIONS="print_stacktrace=1",
        LSAN_OPTIONS=f"suppressions={suppressions}/leak.txt:print_suppressions=0", TSAN_OPTIONS=f"suppressions={suppressions}/thread.txt:history_size=4")
    jobs = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() // 2) as pool:
        for kind in ("memory", "thread"):
            jobs[pool.submit(play, kind)] = f"{kind}: rastgele oyun"
            for name in TESTS:
                jobs[pool.submit(test, kind, name)] = f"{kind}: test_{name}"
        for path in sorted([*ROOT.glob("src/*.cpp"), *ROOT.glob("ui/*.cpp"), *ROOT.glob("desktop/*.cpp")]):
            jobs[pool.submit(tidy, path)] = f"tidy: {path.relative_to(ROOT)}"
        failed = 0
        for job in concurrent.futures.as_completed(jobs):
            found = job.result()
            failed += bool(found)
            print(f"{'BULGU ' if found else 'temiz '} {jobs[job]}", *[f"    {line}" for line in found[:20]], sep="\n", flush=True)
    print(f"\n{len(jobs) - failed}/{len(jobs)} temiz")
    sys.exit(failed > 0)


if __name__ == "__main__":
    main()
