#include "level.h"

#include <algorithm>
#include <cmath>

#include "../engine/texgen.h"

namespace game {

namespace {

// План комплекса. Клетка — 1x1 м. Север сверху, первая строка — z = kMapZ0.
//   #  стена          .  пол
//   ~  пустота шахты атриума: не пройти, но видно и слышно насквозь
//   C  дверь камеры   G  шлюз (решётка) в помещение для тестов
//   D  дверь на галерею
//   B  дверь комнаты плохой концовки
//   E  решётка выхода
const int kMapW = 25;
const int kMapH = 32;
const int kMapZ0 = -16;
const char* const kMap[kMapH] = {
    "#########################", // -16
    "#######.........#########", // -15  помещение для тестов: x 7..15, z -15..-11
    "#######.........#########", // -14
    "#######.........#########", // -13
    "#######.........#########", // -12
    "#######.........#########", // -11
    "############G############", // -10  шлюз
    "############.############", //  -9  проход сквозь стену шахты
    "~~~~~~~~~~~~..###########", //  -8  галерея атриума: x 12..13, z -8..6
    "~~~~~~~~~~~~..###########", //  -7  слева — шахта (x 0..11)
    "~~~~~~~~~~~~..###########", //  -6
    "~~~~~~~~~~~~..###########", //  -5
    "~~~~~~~~~~~~..###########", //  -4
    "~~~~~~~~~~~~..###########", //  -3
    "~~~~~~~~~~~~..###########", //  -2
    "~~~~~~~~~~~~..###########", //  -1
    "~~~~~~~~~~~~..###########", //   0
    "~~~~~~~~~~~~..###########", //   1
    "~~~~~~~~~~~~..###########", //   2
    "~~~~~~~~~~~~..###########", //   3
    "~~~~~~~~~~~~..###########", //   4
    "~~~~~~~~~~~~..###########", //   5
    "~~~~~~~~~~~~..###########", //   6
    "############D############", //   7  дверь на галерею
    "#####.........###########", //   8  коридор: x 5..13, z 8..9
    "#...E.........###########", //   9  слева — проход к наружной двери
    "######C#####B############", //  10  дверь камеры и дверь на развилке
    "#####...####.############", //  11  камера: x 5..7, z 11..14
    "#####...###...###########", //  12  комната плохой концовки: x 11..13, z 12..14
    "#####...###...###########", //  13
    "#####...###...###########", //  14
    "#########################", //  15
};

const float kWallH = 3.0f;   // высота потолка
const float kDoorH = 2.2f;   // высота дверного проёма
const float kPaintH = 1.1f;  // высота окрашенной полосы
const float kTile = 0.5f;    // грубые текстуры: один повтор на 2 м (32 px на метр)

char cellAt(int x, int z) {
    const int row = z - kMapZ0;
    if (x < 0 || row < 0 || x >= kMapW || row >= kMapH) return '#';
    return kMap[row][x];
}

// Стена: из неё строится геометрия, она закрывает обзор и звук.
bool isSolid(int x, int z) { return cellAt(x, z) == '#'; }
// Не пройти: стена или пустота шахты (перила держат на маршруте).
bool isBlocked(int x, int z) {
    const char c = cellAt(x, z);
    return c == '#' || c == '~';
}

// Клетки с низким потолком: двери и короткие проходы за ними.
bool isLow(int x, int z) {
    const char c = cellAt(x, z);
    if (c == 'C' || c == 'G' || c == 'B' || c == 'E' || c == 'D') return true;
    return (x == 12 && z == -9) || (x == 12 && z == 11);
}

// Голый бетон без краски: комната плохой концовки и проход к выходу.
bool isBare(int x, int z) { return (x >= 11 && z >= 11) || (x <= 4 && z == 9); }

enum Mat {
    MConcrete,
    MPaint,
    MFloor,
    MCeiling,
    MSteel,
    MBlanket,
    MPillow,
    MTable,
    MMonCase,
    MMonBezel,
    MKeyboard,
    MCrate,
    MSpeaker,
    MWingDoor,
    MPanelSeal,
    MPanelWing,
    MDark,
    MCellDoor,
    kMatCount
};

gfx::Mesh boxMesh(const Vec3& mn, const Vec3& mx, unsigned faces = gfx::MeshBuilder::AllFaces) {
    gfx::MeshBuilder b;
    b.box(mn, mx, 0, faces);
    return gfx::uploadMesh(b);
}

// Решётка: вертикальные прутья и рама. Локальные координаты, ширина по X.
gfx::Mesh grateMesh() {
    gfx::MeshBuilder b;
    for (int i = 0; i < 9; ++i) {
        const float x = -0.44f + i * 0.11f;
        b.box({x - 0.02f, 0, -0.02f}, {x + 0.02f, kDoorH, 0.02f}, 2);
    }
    b.box({-0.5f, 0, -0.03f}, {0.5f, 0.06f, 0.03f}, 2);
    b.box({-0.5f, 1.05f, -0.03f}, {0.5f, 1.11f, 0.03f}, 2);
    b.box({-0.5f, kDoorH - 0.06f, -0.03f}, {0.5f, kDoorH, 0.03f}, 2);
    b.box({-0.5f, 0, -0.03f}, {-0.46f, kDoorH, 0.03f}, 2);
    b.box({0.46f, 0, -0.03f}, {0.5f, kDoorH, 0.03f}, 2);
    return gfx::uploadMesh(b);
}

bool circleHitsBox(float x, float z, float r, float x0, float z0, float x1, float z1) {
    const float cx = std::clamp(x, x0, x1);
    const float cz = std::clamp(z, z0, z1);
    const float dx = x - cx, dz = z - cz;
    return dx * dx + dz * dz < r * r;
}

// Пересечение луча с коробкой; возвращает расстояние или -1.
float rayBox(const Vec3& o, const Vec3& d, const Vec3& mn, const Vec3& mx) {
    float t0 = 0, t1 = 1e9f;
    const float oo[3] = {o.x, o.y, o.z}, dd[3] = {d.x, d.y, d.z};
    const float lo[3] = {mn.x, mn.y, mn.z}, hi[3] = {mx.x, mx.y, mx.z};
    for (int a = 0; a < 3; ++a) {
        if (std::fabs(dd[a]) < 1e-6f) {
            if (oo[a] < lo[a] || oo[a] > hi[a]) return -1;
            continue;
        }
        float ta = (lo[a] - oo[a]) / dd[a];
        float tb = (hi[a] - oo[a]) / dd[a];
        if (ta > tb) std::swap(ta, tb);
        t0 = std::max(t0, ta);
        t1 = std::min(t1, tb);
        if (t0 > t1) return -1;
    }
    return t0;
}

} // namespace

void Level::build(int prisonerNumber) {
    gfx::Texture tex[kMatCount];
    tex[MConcrete] = gfx::makeTexture(texgen::concrete(), true, true);
    tex[MPaint] = gfx::makeTexture(texgen::paint(), true, true);
    tex[MFloor] = gfx::makeTexture(texgen::floorTiles(), true, true);
    tex[MCeiling] = gfx::makeTexture(texgen::ceiling(), true, true);
    tex[MSteel] = gfx::makeTexture(texgen::steel(), true, true);
    tex[MBlanket] = gfx::makeTexture(texgen::blanket(), true, true);
    tex[MPillow] = gfx::makeTexture(texgen::pillow(), true, false);
    tex[MTable] = gfx::makeTexture(texgen::tableTop(), true, false);
    tex[MMonCase] = gfx::makeTexture(texgen::monitorCase(), true, false);
    tex[MMonBezel] = gfx::makeTexture(texgen::monitorBezel(), false, false);
    tex[MKeyboard] = gfx::makeTexture(texgen::keyboard(), true, false);
    tex[MCrate] = gfx::makeTexture(texgen::crate(), true, false);
    tex[MSpeaker] = gfx::makeTexture(texgen::speaker(), true, false);
    tex[MWingDoor] = gfx::makeTexture(texgen::wingDoor(), true, false);
    tex[MPanelSeal] = gfx::makeTexture(texgen::controlPanel("СВЕРКА ПЛОМБ"), false, false);
    tex[MPanelWing] = gfx::makeTexture(texgen::controlPanel("ПУСТОЕ КРЫЛО · СВЯЗЬ"), false, false);
    tex[MDark] = gfx::makeTexture(texgen::flat(Color{26, 28, 28, 255}), true, true);
    tex[MCellDoor] = gfx::makeTexture(texgen::cellDoor(), true, false);

    gfx::MeshBuilder mb[kMatCount];
    const unsigned All = gfx::MeshBuilder::AllFaces;

    // ---------- стены, пол и потолок по сетке ----------
    for (int z = kMapZ0; z < kMapZ0 + kMapH; ++z) {
        for (int x = 0; x < kMapW; ++x) {
            if (isBlocked(x, z)) continue;
            const float fx = static_cast<float>(x), fz = static_cast<float>(z);
            const bool low = isLow(x, z);
            const float top = low ? kDoorH : kWallH;

            mb[MFloor].quad({fx + 0.5f, 0, fz + 0.5f}, {0.5f, 0, 0}, {0, 0, -0.5f}, {0, 1, 0},
                            fx * kTile, fz * kTile, (fx + 1) * kTile, (fz + 1) * kTile);
            // Над кромкой галереи потолка нет: ярусы выше отступают к стене,
            // и вверх видна шахта.
            const bool openAbove = x == 12 && z >= -8 && z <= 6;
            if (openAbove) {
            } else if (low) {
                // Перемычка над проходом.
                mb[MConcrete].box({fx, kDoorH, fz}, {fx + 1, kWallH, fz + 1}, kTile);
            } else {
                mb[MCeiling].quad({fx + 0.5f, kWallH, fz + 0.5f}, {0.5f, 0, 0}, {0, 0, 0.5f},
                                  {0, -1, 0}, fx * kTile, fz * kTile, (fx + 1) * kTile,
                                  (fz + 1) * kTile);
            }

            // Стена на границе с каждой соседней сплошной клеткой.
            struct Side {
                int dx, dz;
                Vec3 center, right, normal;
                float u0;
            };
            const Side sides[4] = {
                {1, 0, {fx + 1, 0, fz + 0.5f}, {0, 0, 0.5f}, {-1, 0, 0}, fz * kTile},
                {-1, 0, {fx, 0, fz + 0.5f}, {0, 0, -0.5f}, {1, 0, 0}, -(fz + 1) * kTile},
                {0, 1, {fx + 0.5f, 0, fz + 1}, {-0.5f, 0, 0}, {0, 0, -1}, -(fx + 1) * kTile},
                {0, -1, {fx + 0.5f, 0, fz}, {0.5f, 0, 0}, {0, 0, 1}, fx * kTile},
            };
            const float paintTop = isBare(x, z) ? 0.0f : kPaintH;
            for (const Side& s : sides) {
                if (!isSolid(x + s.dx, z + s.dz)) continue;
                if (paintTop > 0) {
                    Vec3 c = s.center;
                    c.y = paintTop * 0.5f;
                    mb[MPaint].quad(c, s.right, {0, paintTop * 0.5f, 0}, s.normal, s.u0, 0,
                                    s.u0 + kTile, 1);
                }
                Vec3 c = s.center;
                c.y = (paintTop + top) * 0.5f;
                mb[MConcrete].quad(c, s.right, {0, (top - paintTop) * 0.5f, 0}, s.normal, s.u0,
                                   (kWallH - top) * kTile, s.u0 + kTile,
                                   (kWallH - paintTop) * kTile);
            }
        }
    }


    // ---------- атриум ----------
    // Шахта x 0..14, z -8..7; галереи шириной 2 м по всем стенам каждого яруса,
    // проём x 2..12, z -6..5. Игровой ярус — 0, доступна только восточная галерея
    // (её пол, потолок и восточную стену строит сетка). Ярусы -2..3 подробные,
    // остальные — упрощённый модуль; верх и низ шахты теряются в тумане.
    gfx::MeshBuilder winB, lampB, d4WinB, d4EmB;
    {
        const float H = 3.4f, slab = 0.38f;
        const float X0 = 0, X1 = 14, Z0 = -8, Z1 = 7;
        const float IX0 = 2, IX1 = 12, IZ0 = -6, IZ1 = 5;
        const int kLowTier = -6, kHighTier = 11;
        const float yBottom = kLowTier * H - 0.8f, yTop = (kHighTier + 1) * H;
        uint32_t seed = 977;
        auto rnd = [&]() {
            seed = seed * 1664525u + 1013904223u;
            return static_cast<float>((seed >> 8) & 0xFFFF) / 65535.0f;
        };
        // Стена шахты: плоскость, по высоте от ya до yb.
        auto wallX = [&](float x, float nx, float za, float zb, float ya, float yb) {
            mb[MConcrete].quad({x, (ya + yb) * 0.5f, (za + zb) * 0.5f}, {0, 0, (zb - za) * 0.5f},
                               {0, (yb - ya) * 0.5f, 0}, {nx, 0, 0}, za * kTile, ya * kTile, zb * kTile, yb * kTile);
        };
        auto wallZ = [&](float z, float nz, float xa, float xb, float ya, float yb) {
            mb[MConcrete].quad({(xa + xb) * 0.5f, (ya + yb) * 0.5f, z}, {(xb - xa) * 0.5f, 0, 0},
                               {0, (yb - ya) * 0.5f, 0}, {0, 0, nz}, xa * kTile, ya * kTile, xb * kTile, yb * kTile);
        };
        wallX(X0, 1, Z0, Z1, yBottom, yTop);
        // На игровом ярусе стены у галереи и прохода строит сетка.
        wallX(X1, -1, Z0, Z1, yBottom, 0);
        wallX(X1, -1, Z0, Z1, kWallH, yTop);
        wallZ(Z0, 1, X0, X1, yBottom, 0);
        wallZ(Z0, 1, X0, X1, kWallH, yTop);
        wallZ(Z0, 1, X0, IX1, 0, kWallH);
        wallZ(Z1, -1, X0, X1, yBottom, 0);
        wallZ(Z1, -1, X0, X1, kWallH, yTop);
        wallZ(Z1, -1, X0, IX1, 0, kWallH);
        // Дно и крышка шахты — в тумане их не видно, но пустоты за ними нет.
        mb[MConcrete].box({X0, yBottom - 0.4f, Z0}, {X1, yBottom, Z1}, kTile);
        mb[MConcrete].box({X0, yTop, Z0}, {X1, yTop + 0.4f, Z1}, kTile);

        // Перила вдоль кромки. Ближние — стойки и поручни, дальние — сплошной парапет.
        auto railing = [&](Vec3 a, Vec3 b, bool detailed) {
            const Vec3 d = b - a;
            const float len = length(d);
            const bool alongX = std::fabs(d.x) > std::fabs(d.z);
            const float t = 0.03f;
            auto bar = [&](float y0, float y1, float w) {
                const Vec3 mn{std::min(a.x, b.x) - (alongX ? 0 : w), y0, std::min(a.z, b.z) - (alongX ? w : 0)};
                const Vec3 mx{std::max(a.x, b.x) + (alongX ? 0 : w), y1, std::max(a.z, b.z) + (alongX ? w : 0)};
                return std::make_pair(mn, mx);
            };
            if (!detailed) {
                auto p = bar(a.y, a.y + 1.0f, 0.05f);
                mb[MSteel].box(p.first, p.second, 2);
                return;
            }
            for (float y : {1.02f, 0.52f}) {
                auto p = bar(a.y + y, a.y + y + 0.05f, t);
                mb[MSteel].box(p.first, p.second, 2);
            }
            auto kick = bar(a.y, a.y + 0.12f, 0.015f);
            mb[MSteel].box(kick.first, kick.second, 2);
            const int posts = std::max(1, static_cast<int>(len / 1.25f));
            for (int i = 0; i <= posts; ++i) {
                const Vec3 p = a + d * (static_cast<float>(i) / posts);
                mb[MSteel].box({p.x - t, a.y, p.z - t}, {p.x + t, a.y + 1.07f, p.z + t}, 2);
            }
        };

        // Дверь камеры на стене шахты. normal — куда смотрит дверь (в шахту).
        auto cellDoor = [&](Vec3 c, Vec3 normal, bool detailed, bool lit, gfx::MeshBuilder* windowTo) {
            const bool alongZ = std::fabs(normal.x) > 0.5f; // дверь в плоскости x = const
            const Vec3 half = alongZ ? Vec3{0, 0, 0.5f} : Vec3{0.5f, 0, 0};
            const Vec3 out = normal * 0.05f;
            if (detailed) {
                const Vec3 a = c - half, b = c + half + out + Vec3{0, 2.1f, 0};
                mb[MCellDoor].box({std::min(a.x, b.x), c.y, std::min(a.z, b.z)},
                                  {std::max(a.x, b.x), c.y + 2.1f, std::max(a.z, b.z)});
                // Рама.
                const Vec3 side = alongZ ? Vec3{0, 0, 0.07f} : Vec3{0.07f, 0, 0};
                for (float sgn : {-1.0f, 1.0f}) {
                    const Vec3 p = c + half * sgn + side * (sgn > 0 ? 0.0f : -1.0f);
                    const Vec3 q = p + side + out * 1.4f;
                    mb[MSteel].box({std::min(p.x, q.x), c.y, std::min(p.z, q.z)},
                                   {std::max(p.x, q.x), c.y + 2.2f, std::max(p.z, q.z)}, 2);
                }
                const Vec3 p = c - half - side + Vec3{0, 2.1f, 0}, q = c + half + side + out * 1.4f + Vec3{0, 2.2f, 0};
                mb[MSteel].box({std::min(p.x, q.x), p.y, std::min(p.z, q.z)}, {std::max(p.x, q.x), q.y, std::max(p.z, q.z)},
                               2);
            } else {
                mb[MDark].quad(c + normal * 0.02f + Vec3{0, 1.05f, 0}, half, {0, 1.05f, 0}, normal, 0, 0, 1, 1);
            }
            if (lit && windowTo != nullptr) {
                const Vec3 w = c + normal * (detailed ? 0.06f : 0.03f) + Vec3{0, 1.68f, 0};
                windowTo->quad(w, half * 0.34f, {0, 0.1f, 0}, normal, 0, 0, 1, 1);
            }
        };

        for (int k = kLowTier; k <= kHighTier; ++k) {
            const float y = k * H;
            const bool near = k >= -2 && k <= 3;
            const float top = k == 0 ? y - 0.01f : y; // на игровом ярусе пол галереи — из сетки
            if (k > kLowTier) {
                mb[MConcrete].box({X0, y - slab, Z0}, {X1, top, IZ0}, kTile);
                // На игровом ярусе южной галереи нет: шахта открывается сразу за дверью.
                mb[MConcrete].box({k == 0 ? IX1 : X0, y - slab, IZ1}, {X1, top, Z1}, kTile);
                mb[MConcrete].box({X0, y - slab, IZ0}, {IX0, top, IZ1}, kTile);
                // Восточная галерея на игровом ярусе — 2 м (это наш проход), на остальных — 1 м:
                // над проходом открыта шахта.
                const float eastEdge = k == 0 ? IX1 : IX1 + 1.0f;
                mb[MConcrete].box({eastEdge, y - slab, IZ0}, {X1, top, IZ1}, kTile);
                // Перила вокруг проёма.
                railing({IX0, y, IZ0}, {eastEdge, y, IZ0}, near);
                if (k == 0) {
                    railing({X0, y, IZ1}, {IX0, y, IZ1}, near); // торец западной галереи (Д-4)
                } else {
                    railing({IX0, y, IZ1}, {eastEdge, y, IZ1}, near);
                }
                railing({IX0, y, IZ0}, {IX0, y, IZ1}, near);
                railing({eastEdge, y, IZ0}, {eastEdge, y, k == 0 ? Z1 : IZ1}, near);
            }
            if (k == kLowTier) continue;
            // Полоса краски и двери камер по четырём стенам.
            if (near) {
                mb[MPaint].quad({X0 + 0.01f, y + 0.55f, (Z0 + Z1) * 0.5f}, {0, 0, (Z1 - Z0) * 0.5f}, {0, 0.55f, 0},
                                {1, 0, 0}, Z0 * kTile, 0, Z1 * kTile, 1);
                mb[MPaint].quad({(X0 + IX1) * 0.5f, y + 0.55f, Z0 + 0.01f}, {(IX1 - X0) * 0.5f, 0, 0}, {0, 0.55f, 0},
                                {0, 0, 1}, X0 * kTile, 0, IX1 * kTile, 1);
                if (k != 0)
                    mb[MPaint].quad({(X0 + IX1) * 0.5f, y + 0.55f, Z1 - 0.01f}, {(IX1 - X0) * 0.5f, 0, 0},
                                    {0, 0.55f, 0}, {0, 0, -1}, X0 * kTile, 0, IX1 * kTile, 1);
                if (k != 0)
                    mb[MPaint].quad({X1 - 0.01f, y + 0.55f, (Z0 + Z1) * 0.5f}, {0, 0, (Z1 - Z0) * 0.5f}, {0, 0.55f, 0},
                                    {-1, 0, 0}, Z0 * kTile, 0, Z1 * kTile, 1);
            }
            const float rowZ[] = {-5.25f, -2.75f, -0.25f, 2.25f, 4.75f};
            const float rowX[] = {3.0f, 5.5f, 8.0f, 10.5f};
            for (float z : rowZ) {
                const bool d4 = k == 0; // западный ряд игрового яруса — сектор Д-4
                if (d4) {
                    cellDoor({X0, y, z}, {1, 0, 0}, true, true, &d4WinB);
                    // Фрамуга над дверью и аварийная лампа.
                    d4WinB.quad({X0 + 0.07f, y + 2.32f, z}, {0, 0, 0.42f}, {0, 0.04f, 0}, {1, 0, 0}, 0, 0, 1, 1);
                    d4EmB.box({X0 + 0.02f, y + 2.42f, z - 0.09f}, {X0 + 0.12f, y + 2.52f, z + 0.09f});
                } else {
                    cellDoor({X0, y, z}, {1, 0, 0}, near, rnd() < 0.22f, &winB);
                }
                cellDoor({X1, y, z}, {-1, 0, 0}, near, k != 0 && rnd() < 0.22f, &winB);
            }
            for (float x : rowX) {
                cellDoor({x, y, Z0}, {0, 0, 1}, near, rnd() < 0.22f, &winB);
                if (k != 0) cellDoor({x, y, Z1}, {0, 0, -1}, near, rnd() < 0.22f, &winB);
            }
            // Лампы под перекрытием следующего яруса, у кромки проёма.
            const Vec3 lampSpots[] = {{6.0f, 0, IZ0 - 0.6f}, {9.0f, 0, IZ1 + 0.6f}, {IX0 - 0.6f, 0, 2.5f},
                                      {IX0 - 0.6f, 0, -3.5f}, {4.0f, 0, IZ1 + 0.6f}};
            for (const Vec3& l : lampSpots) {
                if (k == 0 || rnd() > (near ? 0.55f : 0.45f)) continue;
                const float ly = y + H - slab - 0.1f;
                lampB.box({l.x - 0.25f, ly, l.z - 0.12f}, {l.x + 0.25f, ly + 0.08f, l.z + 0.12f});
            }
            // Силуэты на дальних ярусах — у перил, на фоне окон.
            if ((k >= 4 && k <= 8) || k == -3) {
                const float fx = IX0 + 1.0f + rnd() * 8.0f;
                const bool north = rnd() < 0.5f;
                const float fz = north ? IZ0 - 0.45f : IZ1 + 0.45f;
                mb[MDark].box({fx - 0.21f, y, fz - 0.13f}, {fx + 0.21f, y + 1.45f, fz + 0.13f});
                mb[MDark].box({fx - 0.11f, y + 1.45f, fz - 0.11f}, {fx + 0.11f, y + 1.72f, fz + 0.11f});
            }
        }

        // Мостики через шахту: ближний (ярус +2, поперёк) и дальний (ярус +6, вдоль).
        for (int k : {2, 6}) {
            const float y = k * H;
            if (k == 2) {
                mb[MConcrete].box({IX0, y - 0.3f, -0.9f}, {IX1, y, 0.4f}, kTile);
                railing({IX0, y, -0.9f}, {IX1, y, -0.9f}, true);
                railing({IX0, y, 0.4f}, {IX1, y, 0.4f}, true);
            } else {
                mb[MConcrete].box({6.4f, y - 0.3f, IZ0}, {7.7f, y, IZ1}, kTile);
                railing({6.4f, y, IZ0}, {6.4f, y, IZ1}, false);
                railing({7.7f, y, IZ0}, {7.7f, y, IZ1}, false);
            }
        }

        // Игровой ярус: решётки поперёк северной и южной галерей — дальше не пройти.
        for (float z0 : {Z0}) {
            const float z1 = IZ0;
            for (float z = z0 + 0.1f; z < z1; z += 0.11f)
                mb[MSteel].box({IX1 - 0.02f, 0, z - 0.02f}, {IX1 + 0.02f, kDoorH, z + 0.02f}, 2);
            mb[MSteel].box({IX1 - 0.03f, kDoorH - 0.06f, z0}, {IX1 + 0.03f, kDoorH, z1}, 2);
            mb[MSteel].box({IX1 - 0.03f, 1.05f, z0}, {IX1 + 0.03f, 1.11f, z1}, 2);
        }
        // Проём в коридор и проход к шлюзу: рамы.
        mb[MSteel].box({11.9f, 0, 6.9f}, {12.0f, kDoorH + 0.1f, 7.0f}, 2);
        mb[MSteel].box({13.0f, 0, 6.9f}, {13.1f, kDoorH + 0.1f, 7.0f}, 2);
        mb[MSteel].box({11.9f, kDoorH, 6.9f}, {13.1f, kDoorH + 0.1f, 7.0f}, 2);
    }

    // ---------- камера ----------
    // Койка у западной стены.
    mb[MSteel].box({5.0f, 0.25f, 12.0f}, {5.95f, 0.32f, 13.95f}, 2);
    for (float lx : {5.02f, 5.87f})
        for (float lz : {12.02f, 13.87f})
            mb[MSteel].box({lx, 0, lz}, {lx + 0.06f, 0.25f, lz + 0.06f}, 2);
    mb[MBlanket].box({5.02f, 0.32f, 12.02f}, {5.93f, 0.45f, 13.93f}, 1);
    mb[MPillow].box({5.12f, 0.45f, 12.08f}, {5.83f, 0.55f, 12.48f});
    colliders_.push_back({5.0f, 12.0f, 5.95f, 13.95f});

    // ---------- помещение для тестов ----------
    // Стол с монитором у северной стены.
    mb[MTable].box({11.6f, 0.70f, -15.0f}, {13.4f, 0.75f, -14.15f});
    for (float lx : {11.64f, 13.30f})
        for (float lz : {-14.96f, -14.25f})
            mb[MSteel].box({lx, 0, lz}, {lx + 0.06f, 0.70f, lz + 0.06f}, 2);
    colliders_.push_back({11.6f, -15.0f, 13.4f, -14.15f});
    // Корпус ЭЛТ-монитора: рамка спереди, пластик по бокам.
    mb[MMonBezel].box({12.27f, 0.75f, -14.9f}, {12.73f, 1.15f, -14.5f}, 0, gfx::MeshBuilder::PosZ);
    mb[MMonCase].box({12.27f, 0.75f, -14.9f}, {12.73f, 1.15f, -14.5f}, 0, All & ~gfx::MeshBuilder::PosZ);
    // Клавиатура.
    mb[MKeyboard].box({12.30f, 0.75f, -14.42f}, {12.70f, 0.78f, -14.27f}, 0, gfx::MeshBuilder::PosY);
    mb[MMonCase].box({12.30f, 0.75f, -14.42f}, {12.70f, 0.78f, -14.27f}, 0, All & ~gfx::MeshBuilder::PosY);
    // Динамик над столом.
    mb[MSpeaker].box({12.32f, 2.15f, -15.0f}, {12.68f, 2.50f, -14.92f});

    // Оборудование смены «пломба»: два ящика, пульт и накладная на восточной стене.
    mb[MCrate].box({14.9f, 0, -14.8f}, {15.9f, 1.0f, -13.8f});
    mb[MCrate].box({14.9f, 0, -13.5f}, {15.9f, 1.0f, -12.5f});
    colliders_.push_back({14.9f, -14.8f, 15.9f, -13.8f});
    colliders_.push_back({14.9f, -13.5f, 15.9f, -12.5f});
    mb[MPanelSeal].box({15.8f, 0.9f, -12.0f}, {16.0f, 1.3f, -11.0f}, 0, gfx::MeshBuilder::NegX);
    mb[MSteel].box({15.8f, 0.9f, -12.0f}, {16.0f, 1.3f, -11.0f}, 2, All & ~gfx::MeshBuilder::NegX);
    mb[MSteel].box({15.86f, 0, -11.6f}, {15.96f, 0.9f, -11.4f}, 2);
    colliders_.push_back({15.8f, -12.0f, 16.0f, -11.0f});
    // Считыватель на соседнем ящике.
    mb[MDark].box({15.05f, 1.0f, -13.15f}, {15.35f, 1.07f, -12.85f});

    // Оборудование смены «сигнал»: дверь пустого крыла, панель связи, динамик.
    mb[MWingDoor].box({7.0f, 0, -13.5f}, {7.06f, kDoorH, -12.5f}, 0, gfx::MeshBuilder::PosX);
    mb[MSteel].box({7.0f, 0, -13.58f}, {7.08f, kDoorH + 0.08f, -13.5f}, 2);
    mb[MSteel].box({7.0f, 0, -12.5f}, {7.08f, kDoorH + 0.08f, -12.42f}, 2);
    mb[MSteel].box({7.0f, kDoorH, -13.5f}, {7.08f, kDoorH + 0.08f, -12.5f}, 2);
    mb[MPanelWing].box({7.0f, 0.95f, -12.15f}, {7.08f, 1.80f, -11.3f}, 0, gfx::MeshBuilder::PosX);
    mb[MSteel].box({7.0f, 0.95f, -12.15f}, {7.08f, 1.80f, -11.3f}, 2, All & ~gfx::MeshBuilder::PosX);
    mb[MSpeaker].box({7.0f, 2.35f, -12.05f}, {7.08f, 2.65f, -11.75f});

    // Оборудование смены «рубильник»: пульт на северной стене, слева от стола.
    mb[MSteel].box({9.55f, 0.95f, -15.0f}, {9.85f, 1.65f, -14.9f}, 2); // короб рубильника
    mb[MDark].box({9.62f, 1.02f, -14.9f}, {9.78f, 1.58f, -14.89f});    // прорезь
    mb[MSteel].box({8.32f, 0.55f, -15.0f}, {9.48f, 0.86f, -14.94f}, 2);  // полка с кнопками

    // ---------- комната плохой концовки ----------
    // Один стул посреди пустой комнаты.
    mb[MSteel].box({12.27f, 0.42f, 13.15f}, {12.73f, 0.46f, 13.60f}, 2);
    mb[MSteel].box({12.27f, 0.46f, 13.56f}, {12.73f, 0.95f, 13.60f}, 2);
    for (float lx : {12.27f, 12.69f})
        for (float lz : {13.15f, 13.56f})
            mb[MSteel].box({lx, 0, lz}, {lx + 0.04f, 0.42f, lz + 0.04f}, 2);
    colliders_.push_back({12.27f, 13.15f, 12.73f, 13.60f});

    for (int m = 0; m < kMatCount; ++m)
        if (!mb[m].empty()) statics_.push_back({gfx::uploadMesh(mb[m]), tex[m]});

    // ---------- отдельные предметы ----------
    const gfx::Texture white = gfx::makeTexture(texgen::flat(Color{255, 255, 255, 255}), true, false);

    // Экран монитора: на него выводится текстура терминала.
    objects[ObjScreen].mesh =
        boxMesh({12.3104f, 0.83661f, -14.5f}, {12.6896f, 1.11875f, -14.498f}, gfx::MeshBuilder::PosZ);
    objects[ObjScreen].emissive = 1.0f;
    objects[ObjScreen].lit = 0.0f;

    // Номерная табличка в камере, справа от двери.
    objects[ObjPlate].mesh = boxMesh({7.15f, 1.45f, 11.0f}, {7.65f, 1.70f, 11.02f});
    texPlate_ = gfx::makeTexture(texgen::numberPlate(12, prisonerNumber), false, false);
    objects[ObjPlate].tex = texPlate_;

    // Накладная и пломбы; надписи обновляются под смену.
    objects[ObjInvoice].mesh =
        boxMesh({15.985f, 1.40f, -11.66f}, {16.0f, 1.80f, -11.34f}, gfx::MeshBuilder::NegX);
    texInvoice_ = gfx::makeTexture(texgen::invoice(12, 317), false, false);
    objects[ObjInvoice].tex = texInvoice_;
    const float crateZ[2] = {-14.3f, -13.0f};
    for (int i = 0; i < 2; ++i) {
        const float z = crateZ[i];
        texSealTag_[i] = gfx::makeTexture(texgen::sealTag(371), true, false);
        texCrateLabel_[i] = gfx::makeTexture(texgen::crateLabel(12 + i), true, false);
        Object& tag = objects[i == 0 ? ObjSealTag : ObjSealTagNeighbor];
        tag.mesh = boxMesh({14.885f, 0.62f, z - 0.16f}, {14.9f, 0.78f, z + 0.16f}, gfx::MeshBuilder::NegX);
        tag.tex = texSealTag_[i];
        Object& label = objects[i == 0 ? ObjCrateLabel : ObjCrateLabelNeighbor];
        label.mesh = boxMesh({14.885f, 0.26f, z - 0.16f}, {14.9f, 0.42f, z + 0.16f}, gfx::MeshBuilder::NegX);
        label.tex = texCrateLabel_[i];
    }
    objects[ObjReaderLed].mesh = boxMesh({15.26f, 1.07f, -13.1f}, {15.31f, 1.085f, -13.05f});
    objects[ObjReaderLed].tex = white;
    objects[ObjReaderLed].tint = {0.3f, 1.0f, 0.4f};

    // Пульт «рубильник»: табло обновляется под смену.
    objects[ObjPowerPanel].mesh = boxMesh({8.30f, 0.92f, -15.0f}, {9.50f, 1.92f, -14.94f});
    texPower_ = gfx::makeTexture(texgen::powerPanel(4, 2, 0, false), false, false);
    objects[ObjPowerPanel].tex = texPower_;
    {
        // Рычаг: ось на уровне 1.3 м, в покое смотрит вверх.
        gfx::MeshBuilder arm, grip;
        arm.box({-0.025f, 0.0f, -0.025f}, {0.025f, 0.30f, 0.025f}, 2);
        arm.box({-0.06f, -0.03f, -0.03f}, {0.06f, 0.03f, 0.03f}, 2);
        grip.box({-0.045f, 0.28f, -0.045f}, {0.045f, 0.40f, 0.045f});
        objects[ObjPowerLever].mesh = gfx::uploadMesh(arm);
        objects[ObjPowerLever].tex = tex[MSteel];
        objects[ObjPowerGrip].mesh = gfx::uploadMesh(grip);
        objects[ObjPowerGrip].tex = gfx::makeTexture(texgen::flat(Color{150, 34, 28, 255}), true, false);
        setLever(0);
    }
    interactables.push_back({UsePowerLever, {9.50f, 1.0f, -15.0f}, {9.90f, 1.85f, -14.45f}});

    // Кнопки. Каждая — отдельный предмет со своей надписью.
    struct ButtonDef {
        ObjectId obj;
        InteractId use;
        const char* text;
        Color color;
        Vec3 mn, mx;
        unsigned face;
    };
    const Color kGreen{52, 96, 60, 255}, kAmber{132, 96, 34, 255}, kRed{120, 44, 38, 255},
        kBlue{44, 70, 110, 255};
    const ButtonDef buttons[] = {
        {ObjBtnSealConfirm, UseSealConfirm, "ПОДТВЕРДИТЬ", kGreen, {15.77f, 1.02f, -11.94f}, {15.8f, 1.18f, -11.52f}, gfx::MeshBuilder::NegX},
        {ObjBtnSealMismatch, UseSealMismatch, "РАСХОЖДЕНИЕ", kAmber, {15.77f, 1.02f, -11.48f}, {15.8f, 1.18f, -11.06f}, gfx::MeshBuilder::NegX},
        {ObjBtnSignalNone, UseSignalNone, "СИГНАЛА НЕТ", kRed, {7.08f, 1.50f, -11.935f}, {7.11f, 1.66f, -11.515f}, gfx::MeshBuilder::PosX},
        {ObjBtnSignalReceived, UseSignalReceived, "СИГНАЛ ПРИНЯТ", kGreen, {7.08f, 1.29f, -11.935f}, {7.11f, 1.45f, -11.515f}, gfx::MeshBuilder::PosX},
        {ObjBtnSignalRespond, UseSignalRespond, "ЗАПРОС СВЯЗИ", kBlue, {7.08f, 1.08f, -11.935f}, {7.11f, 1.24f, -11.515f}, gfx::MeshBuilder::PosX},
        {ObjBtnPowerMark, UsePowerMark, "СЕКТОР ЗАНЯТ", kAmber, {8.38f, 0.62f, -14.94f}, {8.86f, 0.80f, -14.91f}, gfx::MeshBuilder::PosZ},
        {ObjBtnPowerBackup, UsePowerBackup, "РЕЗЕРВ", kBlue, {8.94f, 0.62f, -14.94f}, {9.42f, 0.80f, -14.91f}, gfx::MeshBuilder::PosZ},
    };
    for (const ButtonDef& b : buttons) {
        objects[b.obj].mesh = boxMesh(b.mn, b.mx);
        objects[b.obj].tex = gfx::makeTexture(texgen::buttonLabel(b.text, b.color), false, false);
        interactables.push_back({b.use, b.mn, b.mx});
    }

    // Лампы: светящиеся коробки, яркость задаёт игра.
    struct LampDef {
        ObjectId obj;
        Vec3 mn, mx;
    };
    const LampDef lamps[] = {
        {ObjLampCell, {6.3f, 2.92f, 12.6f}, {6.7f, 3.0f, 13.0f}},
        {ObjLampCellDoor, {6.35f, 2.30f, 9.92f}, {6.65f, 2.42f, 10.0f}},
        {ObjLampFork, {12.35f, 2.30f, 8.0f}, {12.65f, 2.42f, 8.08f}},
        {ObjLampBadDoor, {12.35f, 2.30f, 9.92f}, {12.65f, 2.42f, 10.0f}},
        {ObjLampTest, {11.2f, 2.92f, -13.0f}, {11.8f, 3.0f, -12.6f}},
        {ObjLampSeal, {15.0f, 2.92f, -13.4f}, {15.4f, 3.0f, -13.0f}},
        {ObjLampWing, {7.0f, 2.36f, -13.12f}, {7.07f, 2.46f, -12.88f}},
        {ObjLampBadRoom, {12.3f, 2.92f, 13.3f}, {12.7f, 3.0f, 13.7f}},
        {ObjLampPower, {8.75f, 2.10f, -15.0f}, {9.05f, 2.20f, -14.92f}},
    };
    for (const LampDef& l : lamps) {
        objects[l.obj].mesh = boxMesh(l.mn, l.mx);
        objects[l.obj].tex = white;
        objects[l.obj].lit = 0.0f;
    }

    // Атриум: окна, лампы, сектор Д-4. Яркость и видимость задаёт игра.
    auto emissiveObject = [&](ObjectId id, gfx::MeshBuilder& b, Vec3 tint) {
        objects[id].mesh = gfx::uploadMesh(b);
        objects[id].tex = white;
        objects[id].tint = tint;
        objects[id].lit = 0.0f;
        objects[id].emissive = 1.0f;
    };
    emissiveObject(ObjAtriumWindows, winB, {1.0f, 0.72f, 0.42f});
    emissiveObject(ObjAtriumLamps, lampB, {0.72f, 0.86f, 1.0f});
    emissiveObject(ObjD4Windows, d4WinB, {1.0f, 0.76f, 0.46f});
    emissiveObject(ObjD4Emergency, d4EmB, {1.0f, 0.22f, 0.10f});
    // Табличка под перекрытием верхнего яруса, лицом к галерее: читается в обе стороны.
    objects[ObjD4Sign].mesh = boxMesh({2.03f, 2.48f, -1.85f}, {2.06f, 3.38f, 0.55f}, gfx::MeshBuilder::PosX);
    objects[ObjD4Sign].tex = gfx::makeTexture(texgen::sectorSign("Д-4"), false, false);
    {
        // Тот же номер краской на стене по краям ряда камер.
        gfx::MeshBuilder b;
        for (float z : {-6.6f, 6.0f}) b.quad({0.02f, 1.75f, z}, {0, 0, -0.55f}, {0, 0.28f, 0}, {1, 0, 0}, 0, 0, 1, 1);
        objects[ObjD4Stencil].mesh = gfx::uploadMesh(b);
        objects[ObjD4Stencil].tex = gfx::makeTexture(texgen::sectorStencil("Д-4"), false, false);
    }
    objects[ObjLampGate].mesh = boxMesh({12.35f, 2.30f, -8.0f}, {12.65f, 2.42f, -7.92f});
    objects[ObjLampGate].tex = white;
    objects[ObjLampGate].lit = 0.0f;
    objects[ObjDoorGallery].mesh = boxMesh({-0.5f, 0, -0.06f}, {0.5f, kDoorH, 0.06f});
    objects[ObjDoorGallery].tex = gfx::makeTexture(texgen::cellDoor(), true, false);

    // Свет из-под дверей: пятно на полу, которое гаснет к краю и
    // рассыпается на пиксели. Верхний край текстуры — у самой двери.
    {
        const gfx::Texture spill = gfx::makeTexture(texgen::lightSpill(), true, false);
        auto floorSpill = [&](ObjectId id, const Vec3& center, const Vec3& halfRight, const Vec3& towardDoor) {
            gfx::MeshBuilder b;
            b.quad(center, halfRight, towardDoor, {0, 1, 0}, 0, 0, 1, 1);
            objects[id].mesh = gfx::uploadMesh(b);
            objects[id].tex = spill;
            objects[id].lit = 0.0f;
        };
        // В камеру — свет коридора; в коридор — свет комнаты за развилкой;
        // в помещение для тестов — из пустого крыла.
        floorSpill(ObjStripCell, {6.5f, 0.004f, 10.80f}, {0.46f, 0, 0}, {0, 0, -0.24f});
        floorSpill(ObjStripBad, {12.5f, 0.004f, 10.20f}, {-0.46f, 0, 0}, {0, 0, 0.24f});
        floorSpill(ObjStripWing, {7.30f, 0.004f, -13.0f}, {0, 0, -0.46f}, {-0.24f, 0, 0});
    }

    // Наружная дверь: закрытая створка или дневной свет.
    objects[ObjOuterDoor].mesh = boxMesh({1.0f, 0, 9.0f}, {1.08f, kDoorH, 10.0f});
    objects[ObjOuterDoor].tex = gfx::makeTexture(texgen::cellDoor(), true, false);
    objects[ObjDaylight].mesh = boxMesh({1.0f, 0, 9.0f}, {1.03f, kDoorH, 10.0f});
    objects[ObjDaylight].tex = white;
    objects[ObjDaylight].lit = 0.0f;
    objects[ObjDaylight].emissive = 1.6f;
    objects[ObjDaylight].visible = false;

    // Двери. Локальные координаты створки: ширина по X, низ на полу.
    const Vec3 slabMin{-0.5f, 0, -0.06f}, slabMax{0.5f, kDoorH, 0.06f};
    objects[ObjDoorCell].mesh = boxMesh(slabMin, slabMax);
    objects[ObjDoorCell].tex = gfx::makeTexture(texgen::cellDoor(), true, false);
    objects[ObjDoorBad].mesh = boxMesh(slabMin, slabMax);
    objects[ObjDoorBad].tex = gfx::makeTexture(texgen::heavyDoor(), true, false);
    objects[ObjDoorGate].mesh = grateMesh();
    objects[ObjDoorGate].tex = tex[MSteel];
    objects[ObjDoorExit].mesh = grateMesh();
    objects[ObjDoorExit].tex = tex[MSteel];

    doors[DoorCell] = Door{{6.5f, 0, 10.5f}, {0.98f, 0, 0}, true, 0, 0, 1.1f, false};
    doors[DoorGate] = Door{{12.5f, 0, -9.5f}, {0.98f, 0, 0}, true, 0, 0, 1.0f, false};
    doors[DoorBad] = Door{{12.5f, 0, 10.5f}, {0.98f, 0, 0}, true, 0, 0, 0.45f, true};
    doors[DoorExit] = Door{{4.5f, 0, 9.5f}, {0, 0, -0.98f}, false, 0, 0, 1.0f, false};
    doors[DoorGallery] = Door{{12.5f, 0, 7.5f}, {0.98f, 0, 0}, true, 0, 0, 1.0f, false};

    // Конвоир. Локально смотрит на -Z, начало координат — у пола.
    {
        gfx::MeshBuilder body, dark, panel, eye;
        for (float x : {-0.255f, 0.255f}) {
            dark.box({x - 0.105f, 0.0f, -0.39f}, {x + 0.105f, 0.27f, 0.39f}, 2);
            body.box({x - 0.111f, 0.18f, -0.35f}, {x + 0.111f, 0.31f, 0.31f});
        }
        dark.box({-0.19f, 0.09f, -0.26f}, {0.19f, 0.27f, 0.25f}, 2);
        body.box({-0.28f, 0.27f, -0.225f}, {0.28f, 1.25f, 0.21f});
        dark.box({-0.38f, 1.045f, -0.16f}, {0.38f, 1.23f, 0.16f}, 2);
        body.box({-0.405f, 0.56f, -0.135f}, {-0.265f, 1.16f, 0.12f});
        dark.box({0.275f, 0.50f, -0.125f}, {0.37f, 1.05f, 0.11f}, 2);
        body.box({0.30f, 0.93f, -0.14f}, {0.403f, 1.20f, 0.13f});
        dark.box({-0.094f, 1.25f, -0.085f}, {0.094f, 1.39f, 0.085f}, 2);
        body.box({-0.20f, 1.38f, -0.18f}, {0.20f, 1.66f, 0.18f});
        body.box({-0.15f, 1.64f, -0.14f}, {0.15f, 1.68f, 0.14f});
        dark.box({-0.174f, 1.43f, -0.190f}, {0.174f, 1.61f, -0.174f});
        panel.quad({0.018f, 0.76f, -0.227f}, {-0.205f, 0, 0}, {0, 0.266f, 0}, {0, 0, -1},
                   0, 0, 1, 1);
        eye.quad({0, 1.525f, -0.196f}, {-0.145f, 0, 0}, {0, 0.036f, 0}, {0, 0, -1},
                 0, 0, 1, 1);
        objects[ObjRobotBody].mesh = gfx::uploadMesh(body);
        objects[ObjRobotBody].tex = gfx::makeTexture(texgen::robotBody(), true, false);
        objects[ObjRobotDark].mesh = gfx::uploadMesh(dark);
        objects[ObjRobotDark].tex = gfx::makeTexture(texgen::robotDark(), true, true);
        objects[ObjRobotPanel].mesh = gfx::uploadMesh(panel);
        objects[ObjRobotPanel].tex = gfx::makeTexture(texgen::robotPanel(), true, false);
        objects[ObjRobotEye].mesh = gfx::uploadMesh(eye);
        objects[ObjRobotEye].tex = gfx::makeTexture(texgen::robotEye(), true, false);
        objects[ObjRobotEye].tint = {0.98f, 0.30f, 0.16f};
        objects[ObjRobotEye].lit = 0.0f;
    }

    // Человек снаружи (хорошая концовка).
    {
        gfx::MeshBuilder jacket, pants, skin;
        pants.box({-0.17f, 0, -0.09f}, {-0.03f, 0.85f, 0.09f});
        pants.box({0.03f, 0, -0.09f}, {0.17f, 0.85f, 0.09f});
        jacket.box({-0.22f, 0.85f, -0.13f}, {0.22f, 1.45f, 0.13f});
        jacket.box({-0.32f, 0.90f, -0.08f}, {-0.22f, 1.42f, 0.08f});
        jacket.box({0.22f, 0.90f, -0.08f}, {0.32f, 1.42f, 0.08f});
        skin.box({-0.05f, 1.45f, -0.05f}, {0.05f, 1.52f, 0.05f});
        skin.box({-0.11f, 1.50f, -0.11f}, {0.11f, 1.74f, 0.11f});
        jacket.box({-0.125f, 1.70f, -0.125f}, {0.125f, 1.80f, 0.125f}); // каска
        objects[ObjHumanJacket].mesh = gfx::uploadMesh(jacket);
        objects[ObjHumanJacket].tex =
            gfx::makeTexture(texgen::cloth(Color{196, 104, 36, 255}, Color{220, 220, 200, 255}), true, false);
        objects[ObjHumanPants].mesh = gfx::uploadMesh(pants);
        objects[ObjHumanPants].tex =
            gfx::makeTexture(texgen::cloth(Color{52, 58, 72, 255}, Color{44, 50, 62, 255}), true, false);
        objects[ObjHumanSkin].mesh = gfx::uploadMesh(skin);
        objects[ObjHumanSkin].tex = gfx::makeTexture(texgen::flat(Color{196, 152, 120, 255}), true, false);
        placeHuman({0, 0, 0}, 0, false);
    }

    // Другой пленный (сцены в плохих концовках): серая роба, бритая голова.
    // Тело и голова — отдельно: голову можно опустить. Лицо смотрит в -Z.
    {
        gfx::MeshBuilder cloth, skin, face;
        cloth.box({-0.16f, 0, -0.09f}, {-0.03f, 0.84f, 0.09f});
        cloth.box({0.03f, 0, -0.09f}, {0.16f, 0.84f, 0.09f});
        cloth.box({-0.21f, 0.84f, -0.12f}, {0.21f, 1.42f, 0.12f});
        cloth.box({-0.30f, 0.86f, -0.07f}, {-0.21f, 1.40f, 0.07f});
        cloth.box({0.21f, 0.86f, -0.07f}, {0.30f, 1.40f, 0.07f});
        skin.box({-0.05f, 1.42f, -0.05f}, {0.05f, 1.50f, 0.05f});  // шея
        skin.box({-0.105f, 1.49f, -0.115f}, {0.105f, 1.73f, 0.105f}); // голова
        face.box({-0.075f, 1.605f, -0.122f}, {-0.025f, 1.632f, -0.114f}); // глаза
        face.box({0.025f, 1.605f, -0.122f}, {0.075f, 1.632f, -0.114f});
        face.box({-0.035f, 1.535f, -0.120f}, {0.035f, 1.548f, -0.114f}); // рот
        objects[ObjPrisonerCloth].mesh = gfx::uploadMesh(cloth);
        objects[ObjPrisonerCloth].tex =
            gfx::makeTexture(texgen::cloth(Color{92, 94, 90, 255}, Color{70, 72, 70, 255}), true, false);
        objects[ObjPrisonerSkin].mesh = gfx::uploadMesh(skin);
        objects[ObjPrisonerSkin].tex = gfx::makeTexture(texgen::flat(Color{128, 112, 100, 255}), true, false);
        objects[ObjPrisonerFace].mesh = gfx::uploadMesh(face);
        objects[ObjPrisonerFace].tex = gfx::makeTexture(texgen::flat(Color{22, 16, 14, 255}), true, false);
        placePrisoner({0, 0, 0}, 0, false);
    }

    // ---------- источники света ----------
    // Коробка источника — помещение, которое он освещает (с небольшим запасом).
    auto light = [&](LightId id, Vec3 pos, float radius, Vec3 mn, Vec3 mx) {
        lights[id].pos = pos;
        lights[id].radius = radius;
        lights[id].boxMin = mn - Vec3{0.05f, 0.05f, 0.05f};
        lights[id].boxMax = mx + Vec3{0.05f, 0.05f, 0.05f};
    };
    light(LightCell, {6.5f, 2.75f, 12.8f}, 6.5f, {5, 0, 10.5f}, {8, 3, 15});
    light(LightCellDoor, {6.5f, 2.25f, 9.6f}, 4.5f, {5, 0, 8}, {10, 3, 10.5f});
    light(LightFork, {12.5f, 2.25f, 8.4f}, 5.0f, {9, 0, 6.5f}, {14, 3, 10.5f});
    light(LightBadDoor, {12.5f, 2.25f, 9.6f}, 4.5f, {9.5f, 0, 8}, {14, 3, 10.5f});
    light(LightTestMain, {11.5f, 2.8f, -12.8f}, 9.5f, {7, 0, -15}, {16, 3, -9.5f});
    light(LightMonitor, {12.5f, 1.0f, -14.05f}, 2.4f, {7, 0, -15}, {16, 3, -9.5f});
    light(LightSeal, {15.2f, 2.75f, -13.2f}, 5.0f, {7, 0, -15}, {16, 3, -9.5f});
    light(LightWing, {7.4f, 2.3f, -13.0f}, 3.2f, {7, 0, -15}, {16, 3, -9.5f});
    light(LightBadRoom, {12.5f, 2.75f, 13.5f}, 5.5f, {11, 0, 10.5f}, {14, 3, 15});
    light(LightDay, {1.4f, 1.4f, 9.5f}, 13.0f, {1, 0, 8}, {14, 3, 10});
    light(LightPower, {8.9f, 2.0f, -14.5f}, 3.2f, {7, 0, -15}, {16, 3, -9.5f});
    // Шахта: холодный свет сверху, лампа над галереей, свет сектора Д-4 напротив.
    light(LightShaft, {7.0f, 9.0f, -0.5f}, 25.0f, {0, -25, -8}, {14, 45, 7});
    light(LightGallery, {13.2f, 2.8f, -0.5f}, 10.5f, {0, -25, -8}, {14, 45, 7});
    light(LightD4, {2.4f, 2.4f, -0.25f}, 7.5f, {0, -1, -8}, {4.5f, 4, 7});
    lights[LightRobot].radius = 1.7f;

    // ---------- предметы для взаимодействия ----------
    interactables.push_back({UseTerminal, {12.2f, 0.72f, -14.95f}, {12.8f, 1.2f, -14.2f}});
    interactables.push_back({UseBunk, {5.0f, 0.2f, 12.0f}, {5.95f, 0.6f, 13.95f}});
    interactables.push_back({UsePlate, {7.1f, 1.40f, 10.98f}, {7.7f, 1.75f, 11.05f}});
    interactables.push_back({UseSealReader, {15.0f, 0.98f, -13.2f}, {15.4f, 1.12f, -12.8f}});
}

void Level::setPlate(int prisonerNumber) {
    gfx::updateTexture(texPlate_, texgen::numberPlate(12, prisonerNumber));
}

void Level::setShiftTextures(const core::Shift& shift) {
    if (shift.kind != core::ShiftKind::Seal) return;
    gfx::updateTexture(texInvoice_, texgen::invoice(shift.crateNo, shift.invoiceSeal));
    gfx::updateTexture(texSealTag_[0], texgen::sealTag(shift.crateSeal));
    gfx::updateTexture(texSealTag_[1], texgen::sealTag(shift.neighborSeal));
    gfx::updateTexture(texCrateLabel_[0], texgen::crateLabel(shift.crateNo));
    gfx::updateTexture(texCrateLabel_[1], texgen::crateLabel(shift.neighborNo));
}

void Level::setPowerPanel(int sector, int occupied, int status, bool active) {
    const int key = ((sector * 10 + occupied) * 10 + status) * 2 + (active ? 1 : 0);
    if (key == powerShown_) return;
    powerShown_ = key;
    gfx::updateTexture(texPower_, texgen::powerPanel(sector, occupied, status, active));
}

void Level::setLever(float down) {
    const float angle = 2.5f * clamp01(down); // от «вверх» до «вниз, к себе»
    const Mat4 m = Mat4::translate({9.70f, 1.30f, -14.88f}) * Mat4::rotateX(angle);
    objects[ObjPowerLever].model = m;
    objects[ObjPowerGrip].model = m;
}

bool Level::solidCell(int cx, int cz) const { return isSolid(cx, cz); }

bool Level::blocked(float x, float z, float r) const {
    const int x0 = static_cast<int>(std::floor(x - r)), x1 = static_cast<int>(std::floor(x + r));
    const int z0 = static_cast<int>(std::floor(z - r)), z1 = static_cast<int>(std::floor(z + r));
    for (int cz = z0; cz <= z1; ++cz)
        for (int cx = x0; cx <= x1; ++cx)
            if (isBlocked(cx, cz) &&
                circleHitsBox(x, z, r, static_cast<float>(cx), static_cast<float>(cz), cx + 1.0f, cz + 1.0f))
                return true;
    for (const Box2& b : colliders_)
        if (circleHitsBox(x, z, r, b.x0, b.z0, b.x1, b.z1)) return true;
    for (const Door& d : doors) {
        if (d.open > 0.8f) continue; // открытая дверь не мешает
        const float hw = d.alongX ? 0.5f : 0.08f;
        const float hd = d.alongX ? 0.08f : 0.5f;
        if (circleHitsBox(x, z, r, d.base.x - hw, d.base.z - hd, d.base.x + hw, d.base.z + hd)) return true;
    }
    return false;
}

void Level::moveWithCollision(float* x, float* z, float dx, float dz, float r) const {
    // Оси проверяются по отдельности: упёршись в стену под углом, игрок скользит вдоль неё.
    if (!blocked(*x + dx, *z, r)) *x += dx;
    if (!blocked(*x, *z + dz, r)) *z += dz;
}

bool Level::lineClear(const Vec3& from, const Vec3& to) const {
    const Vec3 d = to - from;
    const float len = length(d);
    const int steps = std::max(1, static_cast<int>(len / 0.05f));
    for (int i = 0; i <= steps; ++i) {
        const Vec3 p = from + d * (static_cast<float>(i) / steps);
        if (isSolid(static_cast<int>(std::floor(p.x)), static_cast<int>(std::floor(p.z)))) return false;
        for (const Door& door : doors) {
            if (door.open > 0.8f) continue;
            const float hw = door.alongX ? 0.5f : 0.08f;
            const float hd = door.alongX ? 0.08f : 0.5f;
            if (p.x > door.base.x - hw && p.x < door.base.x + hw && p.z > door.base.z - hd &&
                p.z < door.base.z + hd && p.y < kDoorH)
                return false;
        }
    }
    return true;
}

InteractId Level::pick(const Vec3& eye, const Vec3& dir, float reach) const {
    float best = reach;
    InteractId found = UseNone;
    for (const Interactable& it : interactables) {
        const float t = rayBox(eye, dir, it.mn, it.mx);
        if (t < 0 || t > best) continue;
        best = t;
        found = it.id;
    }
    if (found == UseNone) return UseNone;
    // Чуть не доходя до предмета, чтобы стена за ним не считалась преградой.
    if (!lineClear(eye, eye + dir * std::max(0.0f, best - 0.12f))) return UseNone;
    return found;
}

void Level::updateDoors(float dt) {
    for (Door& d : doors) {
        if (d.open < d.target) d.open = std::min(d.target, d.open + d.speed * dt);
        if (d.open > d.target) d.open = std::max(d.target, d.open - d.speed * dt);
    }
    const ObjectId ids[kDoorCount] = {ObjDoorCell, ObjDoorGate, ObjDoorBad, ObjDoorExit, ObjDoorGallery};
    for (int i = 0; i < kDoorCount; ++i) {
        const Mat4 turn = doors[i].alongX ? Mat4::identity() : Mat4::rotateY(kPi * 0.5f);
        objects[ids[i]].model = Mat4::translate(doorPos(i)) * turn;
    }
}

void Level::placeRobot(const Vec3& pos, float yaw, float bob, float eyeGlow, float eyeOpen) {
    const Mat4 m = Mat4::translate({pos.x, bob, pos.z}) * Mat4::rotateY(-yaw) *
                   Mat4::scale({1.18f, 1.18f, 1.18f});
    objects[ObjRobotBody].model = m;
    objects[ObjRobotDark].model = m;
    objects[ObjRobotPanel].model = m;
    const Vec3 eyeCenter{0, 1.525f, -0.19f};
    objects[ObjRobotEye].model = m * Mat4::translate(eyeCenter) *
                                 Mat4::scale({1.0f + 0.25f * (eyeOpen - 1.0f), eyeOpen, 1.0f}) *
                                 Mat4::translate(eyeCenter * -1.0f);
    objects[ObjRobotEye].emissive = 0.63f * eyeGlow;
    const Vec3 forward{std::sin(yaw), 0, -std::cos(yaw)};
    lights[LightRobot].pos = Vec3{pos.x, 1.8f, pos.z} + forward * 0.4f;
    lights[LightRobot].color = Vec3{0.52f, 0.09f, 0.05f} * eyeGlow;
}

void Level::placeHuman(const Vec3& pos, float yaw, bool visible) {
    const Mat4 m = Mat4::translate(pos) * Mat4::rotateY(-yaw);
    for (ObjectId id : {ObjHumanJacket, ObjHumanPants, ObjHumanSkin}) {
        objects[id].model = m;
        objects[id].visible = visible;
    }
}

void Level::placePrisoner(const Vec3& pos, float yaw, bool visible, float bow, float lean) {
    // Наклон корпуса — вокруг пояса, голова — ещё и вокруг шеи.
    const Mat4 base = Mat4::translate(pos) * Mat4::rotateY(-yaw);
    const Mat4 body = base * Mat4::translate({0, 0.84f, 0}) * Mat4::rotateX(-lean * 0.35f) *
                      Mat4::translate({0, -0.84f, 0});
    const Mat4 head = body * Mat4::translate({0, 1.46f, 0}) * Mat4::rotateX(-bow * 0.6f) *
                      Mat4::translate({0, -1.46f, 0});
    objects[ObjPrisonerCloth].model = body;
    objects[ObjPrisonerSkin].model = head;
    objects[ObjPrisonerFace].model = head;
    for (ObjectId id : {ObjPrisonerCloth, ObjPrisonerSkin, ObjPrisonerFace}) objects[id].visible = visible;
}

void Level::draw(gfx::Renderer& r) const {
    const Mat4 identity;
    for (const StaticBatch& s : statics_) r.drawMesh(s.mesh, s.tex, identity);
    for (const Object& o : objects) {
        if (!o.visible || o.mesh.count == 0) continue;
        r.drawMesh(o.mesh, o.tex, o.model, o.tint, o.emissive, o.lit);
    }
}

} // namespace game
