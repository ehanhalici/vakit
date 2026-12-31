#!/usr/bin/env python3
"""Hazır alarm sesleri (src/sounds.hpp): hepsi burada hesaplanır, kayıt değildir."""
import array
import math
import pathlib
import wave

RATE = 22050
DATA = pathlib.Path(__file__).resolve().parent.parent / "data"


def bell(t, pitch, partials, decay):
    """Vurulunca sönen ses; `partials`: kat, güç, sönme hızı."""
    if t < 0:
        return 0
    return min(1, t / 0.012) * sum(power * math.exp(-decay * fade * t) * math.sin(2 * math.pi * pitch * n * t) for n, power, fade in partials)


def two_tones(length):
    """Yumuşak iki ton: re ve üstündeki la."""
    partials = [(1, 1.0, 1.0), (2, 0.28, 1.8), (3, 0.10, 2.8)]
    return [bell(i / RATE, 587.33, partials, 3.2) + bell(i / RATE - 0.28, 880.0, partials, 3.2) for i in range(int(RATE * length))]


def add_sweep(values, start, length, pitch, loud):
    """Sıklığı `pitch(0..1)` ile değişen kısa ses; evre toplanarak bulunur, yoksa sıklık kayarken ses bozulur."""
    phase, first = 0, int(start * RATE)
    for i in range(int(length * RATE)):
        x = i / (length * RATE)
        phase += 2 * math.pi * pitch(x) / RATE
        if first + i < len(values):
            values[first + i] += loud(x) * math.sin(phase)


def drops(length):
    """Su damlaları: sıklığı hızla yükselen kısa sesler ve uzaktan yankıları."""
    values = [0.0] * int(RATE * length)
    for start, low, power in [(0.05, 620, 1), (0.62, 830, 0.7), (0.95, 540, 0.9), (1.72, 740, 1), (2.05, 980, 0.55), (2.62, 590, 0.85)]:
        for delay, echo in [(0, 1), (0.11, 0.28), (0.23, 0.12)]:
            add_sweep(values, start + delay, 0.16, lambda x, low=low: low * (1 + 1.3 * x * x),
                      lambda x, gain=power * echo: gain * min(1, x / 0.03) * math.exp(-5.5 * x) * (1 - x))
    return values


def birds(length):
    """İki kuşun karşılıklı ötüşü: inip çıkan ıslıklar ve titrek bir ses."""
    values = [0.0] * int(RATE * length)
    soft = lambda gain: lambda x: gain * math.sin(math.pi * x) ** 1.5
    for start in (0.0, 1.9):
        for k in range(3):
            add_sweep(values, start + 0.05 + 0.17 * k, 0.12, lambda x, k=k: 2900 + 250 * k + 900 * math.sin(math.pi * x), soft(0.8))
        add_sweep(values, start + 0.62, 0.42, lambda x: 3300 + 260 * math.sin(2 * math.pi * 11 * x) - 500 * x, soft(0.7))
    for start in (1.25, 3.15):
        add_sweep(values, start, 0.2, lambda x: 2500 - 600 * x, soft(0.45))
        add_sweep(values, start + 0.26, 0.16, lambda x: 2150 + 700 * x, soft(0.45))
    return values


def rising(length):
    """Çok hafif başlayıp yirmi saniyede yükselen ezgi."""
    notes, partials = [293.66, 440.0, 587.33, 739.99, 880.0, 739.99, 587.33, 440.0], [(1, 1.0, 1.0), (2, 0.35, 1.6), (4, 0.08, 3.0)]
    values, step = [0.0] * int(RATE * length), 0.42
    for k in range(int((length - 1.2) / step)):
        first = int(k * step * RATE)
        for i in range(first, min(len(values), first + int(1.8 * RATE))):
            values[i] += bell((i - first) / RATE, notes[k % len(notes)], partials, 2.6)
    return [value * (0.04 + 0.96 * (i / len(values)) ** 1.6) for i, value in enumerate(values)]


for name, make, length, level in [("alarm.wav", two_tones, 1.8, 0.5), ("ses-damla.wav", drops, 3.2, 0.6), ("ses-kus.wav", birds, 4.0, 0.45), ("ses-yukselen.wav", rising, 20.0, 0.7)]:
    values = make(length)
    count = len(values)
    values = [value * min(1, (count - i) / (0.15 * RATE)) for i, value in enumerate(values)]  # sonunda tık sesi çıkmasın
    peak = max(map(abs, values))
    with wave.open(str(DATA / name), "wb") as file:
        file.setnchannels(1), file.setsampwidth(2), file.setframerate(RATE)
        file.writeframes(array.array("h", (round(v / peak * level * 32767) for v in values)).tobytes())
    print(name, (DATA / name).stat().st_size, "bayt")
