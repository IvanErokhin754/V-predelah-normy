#!/usr/bin/env python3
"""Генератор эмбиента «В пределах нормы».

Пишет два бесшовных WAV (стерео, 22050 Гц, 16 бит) в data/audio/:
  ambient.wav        — основной слой: гул комплекса, «хор» вентиляции,
                       далёкие металлические удары, стон конструкций;
  ambient_dread.wav  — слой тревоги поверх: звон в ушах, дышащие стены,
                       давление «пульса», обрывающиеся нарастания, скрежет.
Игра подмешивает второй слой тем громче, чем дальше заходит прохождение.

Нужен только numpy:  python3 tools/gen_ambient.py [--seed N] [--out DIR]
Свой эмбиент можно положить вместо ambient.wav — игра возьмёт его.
"""
import argparse
import os
import wave

import numpy as np

RATE = 22050


# ------------------------------------------------------------ инструменты

def stft_noise(seconds, envelope, rng, n=2048, hop=512):
    """Шум с меняющимся во времени спектром.

    envelope(t, f) -> амплитуда; t — массив времён кадров (столбец),
    f — массив частот (строка). Фазы случайные, сборка — перекрытием окон.
    """
    frames = int(seconds * RATE / hop) + 4
    t = (np.arange(frames) * hop / RATE)[:, None]
    f = np.fft.rfftfreq(n, 1 / RATE)[None, :]
    mag = envelope(t, f)
    phase = rng.uniform(0, 2 * np.pi, mag.shape)
    spec = mag * np.exp(1j * phase)
    win = np.hanning(n)
    out = np.zeros(frames * hop + n)
    norm = np.zeros_like(out)
    blocks = np.fft.irfft(spec, n) * win
    for i in range(frames):
        out[i * hop:i * hop + n] += blocks[i]
        norm[i * hop:i * hop + n] += win ** 2
    out /= np.maximum(norm, 1e-3)
    return out[:int(seconds * RATE)]


def band(f, center, width):
    """Гауссова полоса в спектре (ширина — в герцах)."""
    return np.exp(-0.5 * ((f - center) / width) ** 2)


def tone(seconds, freq, amp=1.0):
    """Синус с меняющейся частотой: freq и amp — числа или массивы по времени."""
    n = int(seconds * RATE)
    fr = np.broadcast_to(np.asarray(freq, dtype=float), (n,))
    ph = 2 * np.pi * np.cumsum(fr) / RATE
    return np.sin(ph) * amp


def lowpass_fft(x, cutoff, slope=4):
    spec = np.fft.rfft(x)
    f = np.fft.rfftfreq(len(x), 1 / RATE)
    spec /= np.sqrt(1 + (f / cutoff) ** (2 * slope))
    return np.fft.irfft(spec, len(x))


def reverb_ir(seconds, rng, damp=3.0, predelay=0.02):
    """Импульс большого бетонного объёма: затухающий шум, высокие гаснут быстрее."""
    n = int(seconds * RATE)
    t = np.arange(n) / RATE
    def side():
        noise = rng.standard_normal(n)
        lo = lowpass_fft(noise, 900) * np.exp(-t * damp)
        hi = (noise - lowpass_fft(noise, 900)) * np.exp(-t * damp * 2.8)
        ir = lo + 0.35 * hi
        ir[:int(predelay * RATE)] = 0
        return ir / np.sqrt(np.sum(ir ** 2))
    return side(), side()


def periodic_tone(L, f0, amp=1.0, wobble=0.0, wobble_periods=1, phase=0.0):
    """Тон, который укладывается в петлю длиной L отсчётов целым числом периодов.

    Частота f0 округляется до кратной 1/(L/RATE); колебание частоты wobble (в долях)
    тоже кратно длине петли, поэтому на стыке фаза совпадает.
    """
    secs = L / RATE
    f0 = max(1, round(f0 * secs)) / secs
    t = np.arange(L) / RATE
    k = 2 * np.pi * wobble_periods / secs
    ph = 2 * np.pi * f0 * t
    if wobble:
        ph += f0 * wobble * 2 * np.pi * (1 - np.cos(k * t)) / k
    return np.sin(ph + phase) * amp


def loop_noise(L, envelope, rng, fade_seconds=1.5):
    """Шум из stft_noise, сведённый в петлю перекрёстным затуханием."""
    fade = int(fade_seconds * RATE)
    x = stft_noise((L + fade) / RATE + 0.1, envelope, rng)[:L + fade]
    w = np.sin(0.5 * np.pi * np.arange(fade) / fade)
    y = x[:L].copy()
    y[:fade] = x[:fade] * w + x[L:L + fade] * np.cos(0.5 * np.pi * np.arange(fade) / fade)
    return y


def circular_reverb(dry, ir):
    """Круговая свёртка: хвост реверберации конца петли звучит в её начале."""
    L = len(dry)
    h = np.zeros(L)
    m = min(L, len(ir))
    h[:m] = ir[:m]
    return np.fft.irfft(np.fft.rfft(dry) * np.fft.rfft(h), L)


def wrap_add(buf, start, sig):
    """Добавить событие в петлю: что не влезло в конец — продолжается с начала."""
    n = len(buf)
    start %= n
    end = start + len(sig)
    if end <= n:
        buf[start:end] += sig
    else:
        cut = n - start
        buf[start:] += sig[:cut]
        rest = sig[cut:]
        while len(rest):
            m = min(n, len(rest))
            buf[:m] += rest[:m]
            rest = rest[m:]


def write_wav(path, left, right):
    st = np.stack([left, right], axis=1)
    data = (np.clip(st, -1, 1) * 32767).astype('<i2')
    with wave.open(path, 'wb') as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(data.tobytes())


def normalize(l, r, rms_db):
    rms = np.sqrt(np.mean(np.concatenate([l, r]) ** 2))
    k = 10 ** (rms_db / 20) / max(rms, 1e-9)
    l, r = l * k, r * k
    peak = max(np.abs(l).max(), np.abs(r).max())
    if peak > 0.89:  # мягкий предел вместо обрезания
        l, r = np.tanh(l / 0.89) * 0.89, np.tanh(r / 0.89) * 0.89
    return l, r


# ------------------------------------------------------------ основной слой

def base_layer(seconds, rng):
    L = int(seconds * RATE)
    t = np.arange(L) / RATE
    T = L / RATE
    lfo = lambda periods, phase=0.0: np.sin(2 * np.pi * periods * t / T + phase)

    # 1. Подвал: два почти одинаковых низких тона бьются друг о друга.
    sub = (periodic_tone(L, 36.7, 0.5, wobble=0.006, wobble_periods=3) + periodic_tone(L, 37.25, 0.45) +
           periodic_tone(L, 55.2, 0.18))
    sub *= 0.75 + 0.25 * lfo(5, 1.0)

    # 2. Низкий диссонанс: ре и ми-бемоль большой октавы. «Фильтр» открывается и
    #    закрывается: верхние гармоники то проступают, то уходят.
    cut = 230 + 260 * (0.5 + 0.5 * lfo(3, 2.0))
    cluster = np.zeros(L)
    for f0, a in ((73.4, 1.0), (77.8, 0.8), (110.3, 0.35)):
        for h in range(1, 11):
            gain = 1 / np.sqrt(1 + (f0 * h / cut) ** 6)
            cluster += periodic_tone(L, f0 * h, a / h ** 1.1, wobble=0.0015, wobble_periods=2,
                                     phase=h * 0.7) * gain
    cluster *= 0.07

    # 3. «Хор» вентиляции: узкие полосы шума, медленно плывут.
    def vent_env(tt, f):
        drift = 1 + 0.04 * np.sin(2 * np.pi * 2 * tt / T)
        swell = 0.55 + 0.45 * np.sin(2 * np.pi * 7 * tt / T) ** 2
        e = (band(f, 311 * drift, 9) + 0.8 * band(f, 622 * drift, 14) + 0.5 * band(f, 933 * drift, 20) +
             0.35 * band(f, 1405 / drift, 30))
        floor = 0.06 * band(f, 180, 140) + 0.012 * band(f, 2000, 1500)  # воздух
        return (e * swell + floor) / (1 + f / 3000)
    air = loop_noise(L, vent_env, rng)
    air = air / np.abs(air).max() * 0.3

    # 4. Стон конструкции: низкая пила сползает вниз.
    groan = np.zeros(L)
    for start in (0.18, 0.61):
        dur = 7.0
        m = int(dur * RATE)
        tt = np.arange(m) / RATE
        f = 43 - 8 * tt / dur + 1.5 * np.sin(2 * np.pi * 0.7 * tt)
        saw = sum(tone(dur, f * h, 1 / h) for h in range(1, 14))
        env = np.sin(np.pi * tt / dur) ** 2
        wrap_add(groan, int(start * L), lowpass_fft(saw, 320, 3) * env * 0.16)

    # 5. Далёкий металл: неровные частоты, долгое затухание, высота чуть падает.
    metal = np.zeros(L)
    when = 4.0
    while when < seconds:
        m = int(7.5 * RATE)
        tt = np.arange(m) / RATE
        base_f = rng.uniform(0.85, 1.2)
        hit = np.zeros(m)
        for p, d, a in ((211, 4.0, 1.0), (347, 3.0, 0.7), (563, 2.2, 0.55), (891, 1.5, 0.4),
                        (1290, 1.0, 0.25), (1977, 0.6, 0.15)):
            fr = p * base_f * (1 - 0.012 * tt / 7.5)
            hit += tone(7.5, fr, a) * np.exp(-tt / d)
        att = int(0.004 * RATE)
        hit[:att] *= np.linspace(0, 1, att)
        wrap_add(metal, int(when * RATE), lowpass_fft(hit, 2200, 2) * rng.uniform(0.07, 0.15))
        when += rng.uniform(13, 27)

    far = air + groan + metal  # всё далёкое — в реверберацию
    irl, irr = reverb_ir(6.0, rng, damp=1.1)
    wet = 0.75
    left = sub * 0.45 + cluster + far * (1 - wet) + circular_reverb(far, irl) * wet * 3.0
    right = sub * 0.45 + cluster * 0.94 + far * (1 - wet) + circular_reverb(far, irr) * wet * 3.0
    return normalize(left, right, -23)


# ------------------------------------------------------------ слой тревоги

def dread_layer(seconds, rng):
    L = int(seconds * RATE)
    t = np.arange(L) / RATE
    T = L / RATE

    # 1. Звон в ушах: малая секунда и тритон высоко, дрожат.
    ring = (periodic_tone(L, 2093, 1.0, wobble=0.002, wobble_periods=8) + periodic_tone(L, 2217, 0.7) +
            periodic_tone(L, 1480, 0.5))
    trem = periodic_tone(L, 4.3, 0.3)
    ring *= (0.5 + 0.5 * np.sin(2 * np.pi * 3 * t / T) ** 2) * (1 + trem) * 0.012

    # 2. Стены дышат: медленный вдох и выдох шумом, очень далеко.
    period = T / round(T / 7.5)
    def breath_env(tt, f):
        ph = (tt % period) / period
        inhale = np.where(ph < 0.4, np.sin(np.pi * ph / 0.4), 0)
        exhale = np.where(ph > 0.5, np.sin(np.pi * np.clip((ph - 0.5) / 0.45, 0, 1)), 0)
        depth = 0.3 + 0.7 * np.sin(2 * np.pi * 3 * tt / T + 0.4) ** 2  # то ближе, то почти не слышно
        return depth * (inhale * 0.7 * (band(f, 1250, 220) + 0.3 * band(f, 2400, 400)) +
                        exhale * 1.4 * (band(f, 480, 120) + 0.6 * band(f, 1100, 200)))
    walls = loop_noise(L, breath_env, rng, fade_seconds=period)  # затухание в целый вдох
    walls = walls / np.abs(walls).max() * 0.2

    # 3. Давление: редкие низкие толчки, как пульс в ушах, с неровным ритмом.
    pulse = np.zeros(L)
    when = 1.0
    while when < seconds:
        for k, (f, a) in enumerate(((44, 1.0), (58, 0.6))):
            m = int(0.5 * RATE)
            tt = np.arange(m) / RATE
            thump = np.sin(2 * np.pi * f * tt * (1 + 0.3 * np.exp(-tt / 0.05))) * np.exp(-tt / 0.11) * a
            wrap_add(pulse, int((when + k * 0.24) * RATE), thump * 0.22)
        when += rng.uniform(1.05, 1.6) if rng.random() > 0.2 else rng.uniform(3.0, 5.0)

    # 4. Нарастание, которое обрывается: шум поднимается и вдруг исчезает.
    swells = np.zeros(L)
    when = 9.0
    while when < seconds - 2:
        dur = rng.uniform(3.5, 5.5)
        m = int(dur * RATE)
        def rise_env(ttt, f, dur=dur):
            k = np.clip(ttt / dur, 0, 1)
            centre = 300 + 2200 * k ** 2
            return band(f, centre, 120 + 600 * k) * (k ** 3)
        sw = stft_noise(dur, rise_env, rng)[:m]
        cut = int(0.01 * RATE)
        sw[-cut:] *= np.linspace(1, 0, cut)
        wrap_add(swells, int(when * RATE), sw / max(np.abs(sw).max(), 1e-9) * 0.2)
        when += rng.uniform(16, 26)

    # 5. Скрежет: узкая полоса шума ползёт вверх.
    scrape = np.zeros(L)
    when = 3.0
    while when < seconds:
        dur = rng.uniform(1.8, 3.2)
        lo, hi = rng.uniform(700, 1000), rng.uniform(1300, 1900)
        def scrape_env(ttt, f, dur=dur, lo=lo, hi=hi):
            k = np.clip(ttt / dur, 0, 1)
            return band(f, lo + (hi - lo) * k, 25) * np.sin(np.pi * k) * (0.6 + 0.4 * np.sin(2 * np.pi * 11 * ttt))
        sc = stft_noise(dur, scrape_env, rng)
        wrap_add(scrape, int(when * RATE), sc / max(np.abs(sc).max(), 1e-9) * 0.07)
        when += rng.uniform(11, 19)

    irl, irr = reverb_ir(5.0, rng, damp=1.3)
    far = walls + swells * 0.6 + scrape
    wet = 0.7
    # звон и пульс — без реверберации: они «в голове»
    left = far * (1 - wet) + circular_reverb(far, irl) * wet * 3.0 + pulse + ring * 1.1 + swells * 0.4
    right = (far * (1 - wet) + circular_reverb(far, irr) * wet * 3.0 + pulse + ring * 0.9 +
             np.roll(swells, int(0.013 * RATE)) * 0.4)
    return normalize(left, right, -26)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--seed', type=int, default=7)
    ap.add_argument('--out', default=os.path.join(here, '..', 'data', 'audio'))
    ap.add_argument('--base-seconds', type=float, default=100)
    ap.add_argument('--dread-seconds', type=float, default=74)
    args = ap.parse_args()
    rng = np.random.default_rng(args.seed)
    os.makedirs(args.out, exist_ok=True)
    l, r = base_layer(args.base_seconds, rng)
    write_wav(os.path.join(args.out, 'ambient.wav'), l, r)
    l, r = dread_layer(args.dread_seconds, rng)
    write_wav(os.path.join(args.out, 'ambient_dread.wav'), l, r)
    print('готово:', os.path.abspath(args.out))


if __name__ == '__main__':
    main()
