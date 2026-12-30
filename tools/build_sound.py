#!/usr/bin/env python3
"""Bilgisayardaki alarmın sesi: data/alarm.wav, yumuşak iki ton. Telefon kendi bildirim sesini kullanır."""
import array
import math
import pathlib
import wave

RATE, LENGTH = 22050, 1.8
NOTES = [(0.0, 587.33), (0.28, 880.0)]  # başlangıç (saniye), sıklık (Hz): re ve üstündeki la
PARTIALS = [(1, 1.0, 1.0), (2, 0.28, 1.8), (3, 0.10, 2.8)]  # kat, güç, sönme hızı


def sample(time):
    value = 0
    for start, pitch in NOTES:
        t = time - start
        if t < 0:
            continue
        attack = min(1, t / 0.012)
        value += attack * sum(power * math.exp(-3.2 * decay * t) * math.sin(2 * math.pi * pitch * n * t) for n, power, decay in PARTIALS)
    return value * min(1, (LENGTH - time) / 0.15)  # sonunda tık sesi çıkmasın


values = [sample(i / RATE) for i in range(int(RATE * LENGTH))]
peak = max(map(abs, values))
target = pathlib.Path(__file__).resolve().parent.parent / "data/alarm.wav"
with wave.open(str(target), "wb") as file:
    file.setnchannels(1), file.setsampwidth(2), file.setframerate(RATE)
    file.writeframes(array.array("h", (round(v / peak * 0.5 * 32767) for v in values)).tobytes())
print(target, target.stat().st_size, "bayt")
