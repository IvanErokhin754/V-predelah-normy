// Комплекс: план помещений, геометрия, коллизии, двери, источники света,
// предметы для взаимодействия. План задаётся текстовой сеткой в level.cpp.
#pragma once

#include <string>
#include <vector>

#include "../core/tasks.h"
#include "../engine/renderer.h"

namespace game {

// --- ключевые точки маршрутов (метры; x — на восток, z — на юг) ---
namespace spot {
const Vec3 kBunkWake{6.55f, 0, 12.6f};      // игрок встаёт с койки
const Vec3 kEscortAtCell{7.7f, 0, 9.0f};     // конвоир ждёт у двери камеры
const Vec3 kCorridorAtCell{6.5f, 0, 9.0f};
const Vec3 kFork{12.5f, 0, 9.0f};            // развилка
const Vec3 kGalleryDoor{12.5f, 0, 7.5f};     // дверь из коридора на галерею
const Vec3 kGallerySouth{12.9f, 0, 5.6f};    // галерея атриума, южный конец
const Vec3 kGalleryNorth{12.9f, 0, -7.4f};   // северный конец, у шлюза
const Vec3 kTestNeck{12.5f, 0, -8.6f};       // проход сквозь стену шахты к шлюзу
const Vec3 kTestInside{12.5f, 0, -10.8f};
const Vec3 kEscortPost{14.3f, 0, -11.0f};    // место конвоира в помещении для тестов
const Vec3 kD4Center{0.6f, 1.3f, -0.25f};    // сектор Д-4 на стене напротив галереи
const Vec3 kShaftCenter{7.0f, 2.0f, -0.5f};  // середина шахты на игровом ярусе
const Vec3 kBadNeck{12.5f, 0, 11.4f};
const Vec3 kBadInside{12.5f, 0, 13.9f};
const Vec3 kExitLight{1.3f, 0, 9.5f};        // дневной свет у наружной двери
const Vec3 kHumanAtCell{7.4f, 0, 9.2f};      // человек, открывший камеру
// Положение камеры перед экраном монитора.
const Vec3 kMonitorEye{12.5f, 0.9777f, -14.243f};
} // namespace spot

enum DoorId { DoorCell, DoorGate, DoorBad, DoorExit, DoorGallery, kDoorCount };

struct Door {
    Vec3 base;          // центр створки на полу в закрытом положении
    Vec3 slide;         // куда уезжает при открытии (вектор на полную ширину)
    bool alongX = true; // створка стоит поперёк оси Z (ширина по X)
    float open = 0;     // 0 — закрыта, 1 — открыта
    float target = 0;
    float speed = 1.1f;
    bool heavy = false; // звук тяжёлой двери
};

// Чем можно пользоваться клавишей E.
enum InteractId {
    UseNone = -1,
    UseTerminal,
    UseBunk,
    UsePlate,
    UseSealConfirm,
    UseSealMismatch,
    UseSealReader,
    UseSignalNone,
    UseSignalReceived,
    UseSignalRespond,
    UsePowerLever,
    UsePowerMark,
    UsePowerBackup,
    kUseCount
};

struct Interactable {
    InteractId id;
    Vec3 mn, mx;
};

// Источники света; яркостью управляет игра.
enum LightId {
    LightCell,
    LightCellDoor,
    LightFork,
    LightBadDoor,
    LightTestMain,
    LightMonitor,
    LightSeal,
    LightWing,
    LightBadRoom,
    LightDay,
    LightPower,
    LightShaft,   // холодный свет шахты атриума
    LightGallery, // лампа над галереей
    LightD4,      // свет сектора Д-4 на стене напротив
    LightRobot,
    kLightCount
};

// Отдельно рисуемый предмет: своя текстура, положение и свечение.
struct Object {
    gfx::Mesh mesh;
    gfx::Texture tex;
    Mat4 model;
    Vec3 tint{1, 1, 1};
    float emissive = 0;
    float lit = 1;
    bool visible = true;
};

enum ObjectId {
    ObjScreen,
    ObjPlate,
    ObjInvoice,
    ObjSealTag,
    ObjSealTagNeighbor,
    ObjCrateLabel,
    ObjCrateLabelNeighbor,
    ObjReaderLed,
    ObjBtnSealConfirm,
    ObjBtnSealMismatch,
    ObjBtnSignalNone,
    ObjBtnSignalReceived,
    ObjBtnSignalRespond,
    ObjPowerPanel,
    ObjPowerLever,
    ObjPowerGrip,
    ObjBtnPowerMark,
    ObjBtnPowerBackup,
    ObjLampCell,
    ObjLampCellDoor,
    ObjLampFork,
    ObjLampBadDoor,
    ObjLampTest,
    ObjLampSeal,
    ObjLampWing,
    ObjLampBadRoom,
    ObjLampPower,
    ObjLampGate,       // лампа над проходом к шлюзу: виден следующий проём
    ObjDoorGallery,
    ObjAtriumWindows,  // редкие тёплые окна камер
    ObjAtriumLamps,    // лампы под ярусами шахты
    ObjD4Windows,      // окна сектора Д-4
    ObjD4Emergency,    // аварийные лампы у дверей Д-4 (резерв)
    ObjD4Sign,         // табличка «СЕКТОР Д-4»
    ObjD4Stencil,      // номер Д-4 краской на стене
    ObjStripCell,
    ObjStripBad,
    ObjStripWing,
    ObjDaylight,
    ObjOuterDoor,
    ObjDoorCell,
    ObjDoorGate,
    ObjDoorBad,
    ObjDoorExit,
    ObjRobotBody,
    ObjRobotDark,
    ObjRobotPanel,
    ObjRobotEye,
    ObjHumanJacket,
    ObjHumanPants,
    ObjHumanSkin,
    ObjPrisonerCloth,  // другой пленный: серая роба
    ObjPrisonerSkin,
    ObjPrisonerFace,   // тёмные провалы глаз и рта
    kObjectCount
};

class Level {
public:
    void build(int prisonerNumber);

    // Обновляет надписи на накладной, пломбах и ящиках под смену дня.
    void setShiftTextures(const core::Shift& shift);
    void setScreenTexture(const gfx::Texture& tex) { objects[ObjScreen].tex = tex; }
    // Перерисовывает номерную табличку под номер пленного.
    void setPlate(int prisonerNumber);
    // Табло пульта «рубильник» (см. texgen::powerPanel); active — смена идёт.
    void setPowerPanel(int sector, int occupied, int status, bool active);
    // Положение рубильника: 0 — поднят, 1 — опущен.
    void setLever(float down);

    // --- коллизии ---
    bool solidCell(int cx, int cz) const;
    // Пересекает ли круг (x, z, r) стены, мебель или закрытые двери.
    bool blocked(float x, float z, float r) const;
    // Двигает точку с учётом препятствий; скользит вдоль стен.
    void moveWithCollision(float* x, float* z, float dx, float dz, float r) const;
    // Виден ли отрезок без стен на пути (для взаимодействия через «прицел»).
    bool lineClear(const Vec3& from, const Vec3& to) const;

    // Какой предмет под прицелом, не дальше reach метров.
    InteractId pick(const Vec3& eye, const Vec3& dir, float reach) const;

    void updateDoors(float dt);
    Vec3 doorPos(int id) const { return doors[id].base + doors[id].slide * doors[id].open; }

    void draw(gfx::Renderer& r) const;

    Door doors[kDoorCount];
    gfx::Light lights[kLightCount];
    Object objects[kObjectCount];
    std::vector<Interactable> interactables;

    // Положение конвоира и человека задаёт игра перед отрисовкой.
    // eyeOpen > 1 — глаз-щель раскрывается (скример).
    void placeRobot(const Vec3& pos, float yaw, float bob, float eyeGlow, float eyeOpen = 1.0f);
    void placeHuman(const Vec3& pos, float yaw, bool visible);
    // Другой пленный. bow — голова опущена (0..1), lean — наклон вперёд (0..1).
    void placePrisoner(const Vec3& pos, float yaw, bool visible, float bow = 0.0f, float lean = 0.0f);

private:
    struct Box2 {
        float x0, z0, x1, z1;
    };
    std::vector<Box2> colliders_; // мебель
    struct StaticBatch {
        gfx::Mesh mesh;
        gfx::Texture tex;
    };
    std::vector<StaticBatch> statics_;

    gfx::Texture texCrateLabel_[2];
    gfx::Texture texSealTag_[2];
    gfx::Texture texInvoice_;
    gfx::Texture texPlate_;
    gfx::Texture texPower_;
    int powerShown_ = -1; // что сейчас нарисовано на табло (чтобы не перерисовывать каждый кадр)
};

} // namespace game
