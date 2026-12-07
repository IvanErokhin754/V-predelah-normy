#!/usr/bin/env python3
"""Импорт атласа материалов в текстуры игры.

Берёт квадратный атлас 2×2 (по умолчанию assets/prison_atlas.png):
  сверху слева  — бетон стен          -> data/textures/concrete.ppm
  сверху справа — краска на металле   -> data/textures/paint.ppm   (нижняя полоса стен)
  снизу слева   — пол                 -> data/textures/floor.ppm
  снизу справа  — рабочий стол        -> data/textures/table.ppm   (стол с терминалом)

Каждый материал:
  1) делается бесшовным (края сводятся со сдвинутой на полпериода копией);
  2) уменьшается до 64×64 — та же плотность пикселя, что у прежних текстур
     (32 px на метр): крупный квадратный пиксель остаётся;
  3) подгоняется по средней яркости и контрасту к прежней процедурной текстуре,
     чтобы освещение в сцене выглядело как раньше, — оттенок остаётся новым;
  4) на пол и стены наносятся те же швы, что были (плиты 1 м, стык опалубки);
  5) краска сохраняет прежний зелёно-серый цвет, чтобы стена осталась двухцветной.

Игра берёт файлы из data/textures/, если они есть; иначе рисует текстуры кодом.
Удалить файл — вернуть прежнюю текстуру.

Нужны Pillow и numpy:  python3 tools/import_textures.py [атлас.png]
"""
import os
import sys

import numpy as np
from PIL import Image

SIZE = 64
# Средняя яркость и разброс прежних процедурных текстур (texgen.cpp), 0–255.
TARGET = {
    'concrete': (106.0, 15.0),
    'paint': (74.0, 16.0),
    'floor': (78.0, 12.5),
    'table': (75.0, 14.0),
}
# Материалы, у которых сохраняется прежний средний цвет: нижняя полоса стен
# должна оставаться зелёно-серой казённой краской, иначе стена теряет два тона.
KEEP_COLOR = {'paint': (64.0, 80.0, 69.0)}
LAYOUT = {'concrete': (0, 0), 'paint': (1, 0), 'floor': (0, 1), 'table': (1, 1)}


def luminance(a):
    return a[..., 0] * 0.299 + a[..., 1] * 0.587 + a[..., 2] * 0.114


def seamless(a):
    """Бесшовность: в центре — оригинал, у краёв — копия, сдвинутая на полпериода."""
    h, w = a.shape[:2]
    y = np.sin(np.pi * (np.arange(h) + 0.5) / h)[:, None]
    x = np.sin(np.pi * (np.arange(w) + 0.5) / w)[None, :]
    mask = np.clip((x * y) ** 0.6 * 1.6, 0, 1)[..., None]
    shifted = np.roll(np.roll(a, h // 2, axis=0), w // 2, axis=1)
    return a * mask + shifted * (1 - mask)


def match(a, mean, std):
    """Яркость и контраст — как у прежней текстуры; цвет — новый, но приглушённый.

    Растягивается только яркость; отклонение цвета от серого масштабируется
    отдельно и не сильнее, чем яркость в целом, — иначе тёмный исходник
    после подтяжки становится кислотно-рыжим.
    """
    lum = luminance(a)
    chroma = a - lum[..., None]
    k = std / max(lum.std(), 1e-3)
    k = min(k * 1.25, 3.0)  # чуть больше фактуры, чем у старых текстур
    new_lum = (lum - lum.mean()) * k + mean
    c = min(mean / max(lum.mean(), 1e-3), 1.6) * 0.8
    return np.clip(new_lum[..., None] + chroma * c, 0, 255)


def joints(a, name):
    """Швы как у прежних текстур: пол — плиты по 1 м, стены — стык опалубки."""
    a = a.copy()
    if name == 'floor':
        for p in (0, SIZE // 2):
            a[p, :, :] *= 0.55
            a[:, p, :] *= 0.55
    elif name == 'concrete':
        a[SIZE // 2, :, :] *= 0.72
    return a


def save_ppm(path, a):
    a = np.clip(np.round(a), 0, 255).astype(np.uint8)
    with open(path, 'wb') as f:
        f.write(b'P6\n%d %d\n255\n' % (a.shape[1], a.shape[0]))
        f.write(a.tobytes())


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.join(here, '..')
    atlas_path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, 'assets', 'prison_atlas.png')
    out_dir = os.path.join(root, 'data', 'textures')
    os.makedirs(out_dir, exist_ok=True)
    atlas = Image.open(atlas_path).convert('RGB')
    half = atlas.width // 2
    for name, (cx, cy) in LAYOUT.items():
        tile = atlas.crop((cx * half, cy * half, cx * half + half, cy * half + half))
        a = seamless(np.asarray(tile).astype(float))
        small = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).resize((SIZE, SIZE), Image.BOX)
        b = match(np.asarray(small).astype(float), *TARGET[name])
        if name in KEEP_COLOR:
            b = np.clip(b - b.reshape(-1, 3).mean(0) + np.array(KEEP_COLOR[name]), 0, 255)
        b = joints(b, name)
        save_ppm(os.path.join(out_dir, name + '.ppm'), b)
        print('%-9s -> data/textures/%s.ppm' % (name, name))


if __name__ == '__main__':
    main()
