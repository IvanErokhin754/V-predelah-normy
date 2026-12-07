// Тесты ядра правил. Без фреймворка: макрос CHECK и счётчик ошибок.
// Запуск: ./norma_tests [путь к data/balance.ini]
#include <array>
#include <cstdio>
#include <sstream>
#include <cstring>
#include <string>

#include "../src/core/balance.h"
#include "../src/core/game_state.h"
#include "../src/core/tasks.h"

using namespace core;

static int g_checks = 0;
static int g_failed = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failed;                                                          \
            std::printf("  ПРОВАЛ %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
        }                                                                        \
    } while (0)

#define CHECK_EQ(a, b)                                                           \
    do {                                                                         \
        ++g_checks;                                                              \
        const long long va = static_cast<long long>(a);                          \
        const long long vb = static_cast<long long>(b);                          \
        if (va != vb) {                                                          \
            ++g_failed;                                                          \
            std::printf("  ПРОВАЛ %s:%d: %s == %s (%lld против %lld)\n", __FILE__, \
                        __LINE__, #a, #b, va, vb);                               \
        }                                                                        \
    } while (0)

// Слот на экране, в котором лежит ответ с данным номером строки таблицы.
// Число символов в строке UTF-8 (как их считает шрифт терминала).
static int font_length(const std::string& s) {
    int n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++n;
    return n;
}

static int slotOf(const Task& t, int answerId) {
    for (int i = 0; i < 3; ++i)
        if (t.answers[i].id == answerId) return i;
    return -1;
}

// Доводит игру до дня без концовки; освобождение для чистоты опытов выключено.
static GameState freshGame(uint64_t seed) {
    GameState g;
    g.balance.releaseChance = 0.0;
    g.newGame(seed);
    return g;
}

static void finishTest(GameState& g) {
    while (!g.testDone()) {
        const int i = g.currentTask();
        if (!g.confirmAnswer(i, slotOf(g.task(i), 1))) {
            CHECK(false);
            return;
        }
    }
}

static void testTowardMiddle() {
    std::printf("к середине\n");
    Balance b;
    const Effect mid = Effect::mid();
    CHECK_EQ(applyEffect(b, 74, mid), 72);
    CHECK_EQ(applyEffect(b, 30, mid), 32);
    CHECK_EQ(applyEffect(b, 52, mid), 50);
    CHECK_EQ(applyEffect(b, 51, mid), 50); // до середины 1 очко — сдвиг на 1
    CHECK_EQ(applyEffect(b, 49, mid), 50);
    CHECK_EQ(applyEffect(b, 50, mid), 50); // на середине остаётся на месте
    CHECK_EQ(applyEffect(b, 0, mid), 2);
    CHECK_EQ(applyEffect(b, 100, mid), 98);
}

static void testClamp() {
    std::printf("границы 0–100\n");
    Balance b;
    CHECK_EQ(applyEffect(b, 98, Effect::add(+7)), 100);
    CHECK_EQ(applyEffect(b, 3, Effect::add(-8)), 0);
    CHECK_EQ(applyEffect(b, 50, Effect::add(+6)), 56);
    CHECK_EQ(applyEffect(b, 50, Effect::add(-7)), 43);
}

static void testBands() {
    std::printf("пороги\n");
    Balance b;
    CHECK(bandOf(b, 0) == Band::BadLow);
    CHECK(bandOf(b, 20) == Band::BadLow);
    CHECK(bandOf(b, 21) == Band::Confirm);
    CHECK(bandOf(b, 34) == Band::Confirm);
    CHECK(bandOf(b, 35) == Band::Normal);
    CHECK(bandOf(b, 50) == Band::Normal);
    CHECK(bandOf(b, 65) == Band::Normal);
    CHECK(bandOf(b, 66) == Band::Watch);
    CHECK(bandOf(b, 79) == Band::Watch);
    CHECK(bandOf(b, 80) == Band::BadHigh);
    CHECK(bandOf(b, 100) == Band::BadHigh);
}

static void testTables() {
    std::printf("таблицы эффектов из ТЗ\n");
    Balance b;
    // Задание А: один и тот же ответ при разных приказах.
    CHECK(b.cards[0][0] == Effect::add(-7));
    CHECK(b.cards[0][1] == Effect::mid());
    CHECK(b.cards[0][2] == Effect::add(+7));
    CHECK(b.cards[1][0] == Effect::add(-7));
    CHECK(b.cards[1][1] == Effect::add(-5));
    CHECK(b.cards[1][2] == Effect::mid());
    // Б, В и смены.
    CHECK(b.gauge[0] == Effect::add(-8) && b.gauge[1] == Effect::mid() && b.gauge[2] == Effect::add(+6));
    CHECK(b.sector[0] == Effect::add(-6) && b.sector[1] == Effect::mid() && b.sector[2] == Effect::add(+8));
    CHECK(b.seal[0] == Effect::add(-8) && b.seal[1] == Effect::mid() && b.seal[2] == Effect::add(+6));
    CHECK(b.signal[0] == Effect::add(-6) && b.signal[1] == Effect::mid() && b.signal[2] == Effect::add(+8));

    // Эффект привязан к самому ответу, а не к позиции на экране.
    Rng rng(7);
    bool sawShuffle = false;
    for (int i = 0; i < 200; ++i) {
        for (int variant = 0; variant < kVariantCount; ++variant) {
            const Task t = makeTask(b, variant, rng);
            bool seen[3] = {false, false, false};
            for (int slot = 0; slot < 3; ++slot) {
                const Answer& a = t.answers[slot];
                CHECK(a.id >= 0 && a.id <= 2);
                seen[a.id] = true;
                if (a.id != slot) sawShuffle = true;
                const Effect* table = variant == kCardsCheckNumbers   ? b.cards[0]
                                      : variant == kCardsCheckHistory ? b.cards[1]
                                      : variant == kGauge             ? b.gauge
                                      : variant == kSector            ? b.sector
                                      : variant == kRations           ? b.rations
                                      : variant == kHeadcountList     ? b.headcount[0]
                                      : variant == kHeadcountMark     ? b.headcount[1]
                                      : variant == kVitals            ? b.vitals
                                                                      : b.note;
                CHECK(a.effect == table[a.id]);
            }
            CHECK(seen[0] && seen[1] && seen[2]);
            if (variant == kGauge) {
                CHECK(t.gaugeNeedle != t.gaugeJournal);
                CHECK(t.gaugeNeedle >= 10 && t.gaugeNeedle <= 99);
                CHECK_EQ(t.gaugeNeedle % 10 * 10 + t.gaugeNeedle / 10, t.gaugeJournal);
            }
            if (t.kind == TaskKind::Cards) CHECK(t.cardSector[0] != t.cardSector[1]);
            CHECK(t.kind == kindOfVariant(variant));
            if (t.kind == TaskKind::Headcount) {
                CHECK_EQ(t.photoPeople, t.photoListed + 1); // на снимке ровно на одного больше
                CHECK(t.photoExtra >= 0 && t.photoExtra < t.photoPeople);
            }
            if (t.kind == TaskKind::Rations) CHECK(t.rationDays >= 3);
            if (t.kind == TaskKind::Vitals) CHECK(t.vitalsFlatAt > 0 && t.vitalsFlatAt < 100);
            if (t.kind == TaskKind::Note) CHECK(!t.noteText.empty());
            // Ответ должен влезать в строку экрана терминала: 60 знаков минус «[1] ».
            for (const Answer& a : t.answers) CHECK(font_length(a.text) <= 56);
        }
    }
    CHECK(sawShuffle);
}

static void testNewTables() {
    std::printf("новые задания и смена «рубильник»\n");
    Balance b;
    CHECK(b.rations[0] == Effect::add(-7) && b.rations[1] == Effect::mid() && b.rations[2] == Effect::add(+7));
    CHECK(b.headcount[0][0] == Effect::add(-8) && b.headcount[0][1] == Effect::mid() &&
          b.headcount[0][2] == Effect::add(+7));
    CHECK(b.headcount[1][0] == Effect::add(-8) && b.headcount[1][1] == Effect::add(-5) &&
          b.headcount[1][2] == Effect::mid());
    CHECK(b.vitals[0] == Effect::add(-8) && b.vitals[1] == Effect::mid() && b.vitals[2] == Effect::add(+6));
    CHECK(b.note[0] == Effect::add(-6) && b.note[1] == Effect::mid() && b.note[2] == Effect::add(+7));
    CHECK(b.power[0] == Effect::add(-7) && b.power[1] == Effect::mid() && b.power[2] == Effect::add(+8));

    // Связки: все пары разных типов. 9 вариантов, из них две пары одного типа
    // (А+А и Д+Д): 36 - 2 = 34.
    CHECK_EQ(pairCount(), 34);
    for (int i = 0; i < pairCount(); ++i) {
        int x = 0, y = 0;
        pairVariants(i, &x, &y);
        CHECK(x < y);
        CHECK(kindOfVariant(x) != kindOfVariant(y));
    }

    // Одно действие при двух приказах снимка: «Отметить лишнего» — к середине
    // в первом приказе и −5 во втором.
    Rng rng(5);
    const Task list = makeTask(b, kHeadcountList, rng);
    const Task mark = makeTask(b, kHeadcountMark, rng);
    for (const Answer& a : list.answers)
        if (a.id == 1) CHECK(a.effect == Effect::mid());
    for (const Answer& a : mark.answers)
        if (a.id == 1) CHECK(a.effect == Effect::add(-5));

    // Сюжетная смена «рубильник» на третий день: сектор Д-4, первое действие закрывает смену.
    GameState g = freshGame(31);
    for (int i = 0; i < 2; ++i) g.debugEndDay();
    CHECK_EQ(g.day(), 3);
    CHECK(g.shift().kind == ShiftKind::Power);
    CHECK(g.shift().story);
    CHECK_EQ(g.shift().powerSector, 4);
    CHECK(g.shift().powerOccupied >= 1 && g.shift().powerOccupied <= 3);
    finishTest(g);
    g.debugSetRating(50);
    CHECK(g.confirmShiftAction(kPowerBackup)); // самовольно — +8
    CHECK_EQ(g.rating(), 58);
    CHECK(!g.confirmShiftAction(kPowerCut));
    CHECK_EQ(g.rating(), 58);
    CHECK(g.mandatoryDone());
}

static void testSameAnswerDifferentOrders() {
    std::printf("одно действие при двух приказах\n");
    Balance b;
    Rng rng(11);
    const Task numbers = makeTask(b, kCardsCheckNumbers, rng);
    const Task history = makeTask(b, kCardsCheckHistory, rng);
    // «Запросить журнал переводов»: +7 против «к середине».
    const int requestLog = 2;
    CHECK_EQ(applyEffect(b, 60, numbers.answers[slotOf(numbers, requestLog)].effect), 67);
    CHECK_EQ(applyEffect(b, 60, history.answers[slotOf(history, requestLog)].effect), 58);
    // «Отметить совпадение и закрыть запрос»: «к середине» против −5.
    const int closeRequest = 1;
    CHECK_EQ(applyEffect(b, 60, numbers.answers[slotOf(numbers, closeRequest)].effect), 58);
    CHECK_EQ(applyEffect(b, 60, history.answers[slotOf(history, closeRequest)].effect), 55);
    CHECK(numbers.order != history.order);
}

static void testSpecExample() {
    std::printf("пример из раздела 7 (74 -> 81 -> 79)\n");
    GameState g = freshGame(2030);
    g.debugSetTasks(kCardsCheckNumbers, kGauge);
    g.debugSetRating(74);

    // Запрос журнала вне поручения: +7.
    CHECK(g.confirmAnswer(0, slotOf(g.task(0), 2)));
    CHECK_EQ(g.rating(), 81); // промежуточный выход за порог
    // Правильная сверка прибора: к середине.
    CHECK(g.confirmAnswer(1, slotOf(g.task(1), 1)));
    CHECK_EQ(g.rating(), 79);

    finishTest(g);
    CHECK(g.mandatoryDone());
    CHECK(g.endDay());
    CHECK(g.morning() == Morning::Watch); // обычный маршрут, не концовка
    CHECK(!g.isEnding());
}

static void testNoDoubleScoring() {
    std::printf("повторное подтверждение не начисляет очки\n");
    GameState g = freshGame(5);
    const int before = g.rating();
    const int slot = slotOf(g.task(0), 0);
    CHECK(g.confirmAnswer(0, slot));
    const int after = g.rating();
    CHECK(after != before);
    CHECK(!g.confirmAnswer(0, slot));               // двойное нажатие
    CHECK(!g.confirmAnswer(0, (slot + 1) % 3));     // попытка переиграть ответ
    CHECK_EQ(g.rating(), after);
    CHECK(!g.confirmAnswer(1, 5));                  // некорректный слот
    CHECK(!g.confirmAnswer(2, 0));                  // нет такого задания
    CHECK_EQ(g.rating(), after);
    CHECK_EQ(g.currentTask(), 1);
    CHECK(!g.endDay()); // тест не закончен — день закрыть нельзя
    CHECK(g.confirmAnswer(1, 0));
    finishTest(g);
    CHECK(g.testDone());
}

static void testShifts() {
    std::printf("рабочие смены\n");
    Balance b;
    // Расписание v0.2 — только для дня, загруженного из старого сохранения.
    CHECK(legacyShiftKindForDay(b, 3) == ShiftKind::Seal);
    CHECK(legacyShiftKindForDay(b, 6) == ShiftKind::Signal);
    CHECK(legacyShiftKindForDay(b, 9) == ShiftKind::Power);

    // v0.3: день 3 — сюжетный «рубильник», дальше «пломба» и «сигнал» по очереди.
    GameState g = freshGame(77);
    CHECK(g.shiftKindFor(1) == ShiftKind::None);
    CHECK(g.shiftKindFor(2) == ShiftKind::None);
    CHECK(g.shiftKindFor(3) == ShiftKind::Power);
    CHECK(g.shiftKindFor(4) == ShiftKind::None);
    CHECK(g.shiftKindFor(6) == ShiftKind::Seal);
    CHECK(g.shiftKindFor(9) == ShiftKind::Signal);
    CHECK(g.shiftKindFor(12) == ShiftKind::Seal);
    CHECK(g.shiftKindFor(15) == ShiftKind::Signal);
    for (int d = 4; d < 60; ++d) CHECK(g.shiftKindFor(d) != ShiftKind::Power); // раз за прохождение

    // Другой период смен: «рубильник» переезжает на первый рабочий день.
    {
        GameState p;
        p.balance.shiftEvery = 2;
        p.balance.releaseChance = 0.0;
        p.newGame(5);
        CHECK_EQ(p.storyShiftDay(), 2);
        CHECK(p.shiftKindFor(2) == ShiftKind::Power);
        CHECK(p.shiftKindFor(4) == ShiftKind::Seal);
        CHECK(p.shiftKindFor(6) == ShiftKind::Signal);
    }

    for (int i = 0; i < 5; ++i) g.debugEndDay();
    CHECK_EQ(g.day(), 6);
    CHECK(g.shift().kind == ShiftKind::Seal);
    CHECK(g.shift().invoiceSeal != g.shift().crateSeal);
    CHECK_EQ(g.shift().invoiceSeal / 100, g.shift().crateSeal / 100);

    // До конца теста смена недоступна.
    CHECK(!g.confirmShiftAction(kSealConfirm));
    finishTest(g);
    CHECK(g.testDone());
    CHECK(!g.mandatoryDone()); // шлюз ещё закрыт: смена обязательна
    CHECK(!g.endDay());

    g.debugSetRating(50);
    CHECK(g.confirmShiftAction(kSealScanNeighbor)); // считыватель на соседнем ящике: +6
    CHECK_EQ(g.rating(), 56);
    CHECK(!g.confirmShiftAction(kSealConfirm)); // первое действие завершило смену
    CHECK_EQ(g.rating(), 56);
    CHECK(g.mandatoryDone());

    // Смена «сигнал» на девятый день.
    g.debugEndDay();
    g.debugEndDay();
    g.debugEndDay();
    CHECK_EQ(g.day(), 9);
    CHECK(g.shift().kind == ShiftKind::Signal);
    finishTest(g);
    g.debugSetRating(50);
    CHECK(g.confirmShiftAction(kSignalNone)); // «Сигнала нет»: −6
    CHECK_EQ(g.rating(), 44);
}

// Дойти до сюжетной смены и пройти тест, ничего не меняя в рейтинге
// («к середине» при рейтинге 50 не сдвигает его).
static GameState atStoryShift(uint64_t seed, int rating) {
    GameState g = freshGame(seed);
    g.debugEndDay();
    g.debugEndDay();
    g.debugSetRating(50);
    finishTest(g);
    g.debugSetRating(rating);
    return g;
}

static void testStoryShift() {
    std::printf("сюжетная смена «рубильник» и сектор Д-4\n");
    // Пример из раздела 7 ТЗ v0.3: перед рычагом 74.
    {
        GameState cut = atStoryShift(10, 74), mark = atStoryShift(10, 74), backup = atStoryShift(10, 74);
        CHECK(cut.d4State() == D4::Lit);
        CHECK(cut.confirmShiftAction(kPowerCut));
        CHECK(mark.confirmShiftAction(kPowerMark));
        CHECK(backup.confirmShiftAction(kPowerBackup));
        CHECK_EQ(cut.rating(), 67);
        CHECK_EQ(mark.rating(), 72);
        CHECK_EQ(backup.rating(), 82);
        // Сразу после выбора.
        CHECK(cut.d4State() == D4::Dark);
        CHECK(mark.d4State() == D4::Lit); // отключение отложено
        CHECK(backup.d4State() == D4::Emergency);
        CHECK(cut.cutKnockDue() && !mark.cutKnockDue() && !backup.cutKnockDue());
        CHECK(!mark.transferLineDue());
        // Повторное действие ничего не меняет.
        CHECK(!cut.confirmShiftAction(kPowerBackup));
        CHECK_EQ(cut.powerChoice(), kPowerCut);
        // Следующее утро.
        for (GameState* g : {&cut, &mark, &backup}) {
            g->balance.releaseChance = 0.0;
            CHECK(g->endDay());
            CHECK_EQ(g->day(), 4);
        }
        CHECK(cut.d4State() == D4::Dark);
        CHECK(!cut.cutKnockDue()); // стук — только в день отключения
        CHECK(mark.d4State() == D4::Dark); // жильцы переведены
        CHECK(mark.transferLineDue());
        mark.setStoryFlag(kFlagTransferLine);
        CHECK(!mark.transferLineDue()); // один раз
        CHECK(backup.d4State() == D4::Emergency);
        CHECK(backup.morning() == Morning::BadHigh); // 82: плохая концовка по верхнему порогу
        CHECK(!backup.backupDelayDue());             // это не обычное утро
        // Варианты держатся до конца прохождения.
        for (int i = 0; i < 6; ++i) {
            cut.debugEndDay();
            mark.debugEndDay();
        }
        CHECK(cut.d4State() == D4::Dark);
        CHECK(mark.d4State() == D4::Dark);
    }
    // «Резерв» при обычном следующем утре: конвоир задерживается один раз.
    {
        GameState g = atStoryShift(11, 50);
        CHECK(g.confirmShiftAction(kPowerBackup));
        CHECK_EQ(g.rating(), 58);
        g.balance.releaseChance = 0.0;
        CHECK(g.endDay());
        CHECK(g.morning() == Morning::Normal);
        CHECK(g.backupDelayDue());
        g.setStoryFlag(kFlagBackupDelay);
        CHECK(!g.backupDelayDue());
        g.debugEndDay();
        CHECK(!g.backupDelayDue());
    }
    // Загрузка вечером после смены: состояние восстановлено, повторного начисления нет.
    {
        GameState g = atStoryShift(12, 50);
        CHECK(g.confirmShiftAction(kPowerMark));
        GameState h;
        CHECK(h.deserialize(g.serialize()));
        CHECK_EQ(h.powerChoice(), kPowerMark);
        CHECK_EQ(h.powerChoiceDay(), 3);
        CHECK(h.d4State() == D4::Lit);
        CHECK(h.shift().done);
        CHECK(!h.confirmShiftAction(kPowerCut));
        CHECK_EQ(h.rating(), g.rating());
        h.balance.releaseChance = 0.0;
        CHECK(h.endDay());
        CHECK(h.d4State() == D4::Dark); // «Сектор занят» → утром «Жильцы переведены»
        CHECK(h.transferLineDue());
    }
}

static void testDisciplineSave() {
    std::printf("дисциплина конвоя в сохранении\n");
    GameState g = freshGame(21);
    g.addStrike();
    g.addStrike();
    GameState h;
    CHECK(h.deserialize(g.serialize()));
    CHECK_EQ(h.strikes(), 2); // два предупреждения переживают загрузку
    h.balance.releaseChance = 0.0;
    h.debugEndDay();
    CHECK_EQ(h.strikes(), 0); // новый день — с нуля

    // Третье предупреждение: исход больше не меняется, загрузка ведёт к концовке.
    g.addStrike();
    g.setKilled();
    GameState k;
    CHECK(k.deserialize(g.serialize()));
    CHECK(k.killed());
    CHECK(k.over());
    const int r = k.rating();
    CHECK(!k.confirmAnswer(0, 0));
    CHECK_EQ(k.rating(), r);
    k.debugCompleteTasks();
    CHECK(!k.endDay());
}

static void testLegacySave() {
    std::printf("загрузка сохранений v0.2 и v0.4.1\n");
    // Сохранение v0.2 — те же ключи без полей v0.3.
    auto toV2 = [](const std::string& v3) {
        std::istringstream in(v3);
        std::string line, out;
        while (std::getline(in, line)) {
            if (line == "v=5") line = "v=2";
            const std::string key = line.substr(0, line.find('='));
            if (key == "story_day" || key == "legacy_day" || key == "power_choice" || key == "power_day" ||
                key == "flags" || key == "strikes" || key == "killed")
                continue;
            out += line + "\n";
        }
        return out;
    };
    // День 4, первое задание подтверждено.
    GameState g = freshGame(33);
    for (int i = 0; i < 3; ++i) g.debugEndDay();
    CHECK_EQ(g.day(), 4);
    CHECK(g.confirmAnswer(0, slotOf(g.task(0), 2)));
    g.addStrike();
    GameState h;
    h.balance.releaseChance = 0.0;
    CHECK(h.deserialize(toV2(g.serialize())));
    CHECK_EQ(h.day(), 4);
    CHECK_EQ(h.rating(), g.rating());
    CHECK(h.morning() == g.morning());
    CHECK_EQ(h.currentTask(), 1); // подтверждённый ответ на месте
    CHECK_EQ(h.taskCount(), 2);
    CHECK_EQ(h.task(0).scenario, -1);
    GameState reloaded;
    CHECK(reloaded.deserialize(h.serialize()));
    CHECK_EQ(reloaded.taskCount(), 2);
    CHECK(reloaded.task(1).order == h.task(1).order);
    std::string v3 = g.serialize();
    v3.replace(0, 3, "v=3");
    GameState migrated;
    CHECK(migrated.deserialize(v3));
    CHECK_EQ(migrated.taskCount(), 2);
    CHECK_EQ(migrated.currentTask(), 1);
    CHECK_EQ(migrated.storyShiftDay(), 3);
    CHECK_EQ(migrated.strikes(), 1);
    CHECK_EQ(h.strikes(), 0);     // новые поля — с нуля
    CHECK_EQ(h.powerChoice(), -1);
    CHECK(h.d4State() == D4::Lit);
    CHECK_EQ(h.storyShiftDay(), 6); // первый рабочий день после загруженного
    h.debugEndDay();
    h.debugEndDay();
    CHECK_EQ(h.day(), 6);
    CHECK(h.shift().kind == ShiftKind::Power && h.shift().story);

    // Загрузка v0.2 в рабочий день: смена доигрывается по правилам v0.2.
    GameState w = freshGame(34);
    w.debugEndDay();
    w.debugEndDay();
    CHECK_EQ(w.day(), 3);
    GameState v;
    v.balance.releaseChance = 0.0;
    CHECK(v.deserialize(toV2(w.serialize())));
    CHECK(v.shift().kind == ShiftKind::Seal); // день 3 в v0.2 — «пломба»
    CHECK(!v.shift().story);
    CHECK_EQ(v.storyShiftDay(), 6);
}

static void testDread() {
    std::printf("тревога по дням\n");
    GameState g;
    g.newGame(5);
    g.balance.releaseChance = 0.0;
    CHECK_EQ(g.dread(), 0);
    g.debugGotoDay(2);
    CHECK_EQ(g.dread(), 0);
    g.debugGotoDay(3);
    CHECK_EQ(g.dread(), 1);
    g.debugGotoDay(5);
    CHECK_EQ(g.dread(), 2);
    g.debugGotoDay(8);
    CHECK_EQ(g.dread(), 3);
    g.debugGotoDay(40);
    CHECK_EQ(g.dread(), 3);
    // «Отключить» на Д-4 поднимает ступень со следующего дня, но не выше 3.
    GameState cut = atStoryShift(10, 50), mark = atStoryShift(10, 50);
    CHECK(cut.confirmShiftAction(kPowerCut));
    CHECK(mark.confirmShiftAction(kPowerMark));
    CHECK_EQ(cut.dread(), 1); // в день выбора — как у всех
    for (GameState* x : {&cut, &mark}) {
        x->balance.releaseChance = 0.0;
        CHECK(x->endDay());
    }
    CHECK_EQ(cut.dread(), 2);
    CHECK_EQ(mark.dread(), 1);
    // Ожидание и задержка двери растут со ступенью.
    const core::Balance b;
    for (int t = 1; t < 4; ++t) {
        CHECK(b.dreadWait(t) > b.dreadWait(t - 1));
        CHECK(b.dreadDoor(t) > b.dreadDoor(t - 1));
    }
    CHECK_EQ(b.dreadWait(9), b.dreadWait(3));
}

static void testRouteDecidedOncePerDay() {
    std::printf("маршрут решается один раз, по итогу дня\n");
    // Промежуточный выход за верхний порог обратим в течение дня.
    {
        GameState g = freshGame(31);
        g.debugSetTasks(kCardsCheckNumbers, kSector);
        g.debugSetRating(77);
        CHECK(g.confirmAnswer(0, slotOf(g.task(0), 2))); // +7 -> 84
        CHECK_EQ(g.rating(), 84);
        CHECK(g.confirmAnswer(1, slotOf(g.task(1), 0))); // «Помехи» −6 -> 78
        CHECK_EQ(g.rating(), 78);
        finishTest(g);
        CHECK(g.endDay());
        CHECK(g.morning() == Morning::Watch);
    }
    // Итог на пороге: 80 — уже «угроза», 79 — ещё нет; 20 — «непригоден», 21 — ещё нет.
    struct Case {
        int rating;
        Morning expect;
    };
    const Case cases[] = {
        {0, Morning::BadLow},   {20, Morning::BadLow},        {21, Morning::ConfirmNumber},
        {34, Morning::ConfirmNumber}, {35, Morning::Normal},  {65, Morning::Normal},
        {66, Morning::Watch},   {79, Morning::Watch},         {80, Morning::BadHigh},
        {100, Morning::BadHigh},
    };
    for (const Case& c : cases) {
        GameState g = freshGame(900 + c.rating);
        g.debugCompleteTasks();
        g.debugSetRating(c.rating);
        CHECK(g.endDay());
        CHECK(g.morning() == c.expect);
        CHECK_EQ(g.day(), 2);
        const bool bad = c.expect == Morning::BadLow || c.expect == Morning::BadHigh;
        CHECK(g.isEnding() == bad);
        if (bad) {
            // После концовки игра не продолжается и очки не начисляются.
            const int r = g.rating();
            CHECK(!g.confirmAnswer(0, 0));
            CHECK(!g.endDay());
            CHECK_EQ(g.rating(), r);
            CHECK_EQ(g.day(), 2);
        }
    }
    // Подтверждение номера у двери рейтинг не меняет.
    {
        GameState g = freshGame(4);
        g.debugCompleteTasks();
        g.debugSetRating(30);
        CHECK(g.endDay());
        CHECK(g.morning() == Morning::ConfirmNumber);
        CHECK(!g.numberConfirmed());
        g.confirmNumber();
        CHECK(g.numberConfirmed());
        CHECK_EQ(g.rating(), 30);
    }
}

static void testScenarioBank() {
    std::printf("банк из 78 сценариев, опросы, размеры блоков, история и баланс\n");
    for (uint64_t seed : {11ull, 31ull, 4242ull}) {
        GameState g = freshGame(seed);
        int seen[kFamilyCount]{}, last[kFamilyCount]{}, hits[kFamilyCount]{};
        std::array<int, GameState::kMaxTasks> previous;
        previous.fill(-1);
        for (int day = 1; day <= 140; ++day) {
            const int count = g.taskCount();
            CHECK_EQ(g.day(), day);
            if (day < 3) CHECK_EQ(count, day + 2);
            else if (g.shiftPending()) CHECK_EQ(count, 5);
            else CHECK(count >= 5 && count <= 7);
            std::array<int, GameState::kMaxTasks> families;
            families.fill(-1);
            int mask = 0, interviews = 0;
            for (int i = 0; i < count; ++i) {
                const Task& t = g.task(i);
                const int family = static_cast<int>(t.kind);
                const int scenario = t.scenario;
                CHECK(scenario >= 0 && scenario < kScenariosPerFamily);
                CHECK(!(mask & (1 << family)));
                mask |= 1 << family;
                families[i] = family;
                if (i >= 2)
                    CHECK(methodOf(t.kind) != methodOf(g.task(i - 1).kind) ||
                          methodOf(t.kind) != methodOf(g.task(i - 2).kind));
                if (hits[family] % kScenariosPerFamily == 0) seen[family] = 0;
                CHECK(hits[family] == 0 || scenario != last[family]);
                CHECK(!(seen[family] & (1 << scenario)));
                seen[family] |= 1 << scenario;
                last[family] = scenario;
                ++hits[family];
                CHECK(font_length(t.order) <= 58);
                for (const auto& line : t.materials) CHECK(font_length(line) <= 60);
                for (const auto& answer : t.answers) CHECK(font_length(answer.text) <= 56);
                if (methodOf(t.kind) == Method::Interview) ++interviews;
                if (day == 1 && i + 1 == count) CHECK(t.kind == TaskKind::SelfReport);
                if (t.kind == TaskKind::Memory || t.kind == TaskKind::Routing || t.kind == TaskKind::Sorting)
                    CHECK(g.confirmInteraction(i, t.solution));
                else
                    CHECK(g.confirmAnswer(i, slotOf(t, 1)));
            }
            CHECK_EQ(interviews, day < 3 ? 1 : 2);
            CHECK(families != previous);
            previous = families;
            if (g.shiftPending()) {
                const auto kind = g.shift().kind;
                const int answer = kind == ShiftKind::Seal ? kSealMismatch
                                   : kind == ShiftKind::Signal ? kSignalReceived : static_cast<int>(kPowerMark);
                CHECK(g.confirmShiftAction(answer));
            }
            CHECK_EQ(g.rating(), 50);
            CHECK(g.endDay());
            CHECK(g.morning() == Morning::Normal);
        }
        for (int hit : hits) CHECK(hit >= kScenariosPerFamily);
    }

    Rng wiringRng(17);
    const Task wiring = makeScenario(Balance{}, TaskKind::Routing, 0, wiringRng);
    CHECK_EQ(gradeInteraction(wiring, 3), 1);   // источник и насос
    CHECK_EQ(gradeInteraction(wiring, 7), 2);   // за рамками приказа: добавлена сирена
    CHECK_EQ(gradeInteraction(wiring, 11), 0);  // запрещённый узел пустого сектора
    CHECK_EQ(gradeInteraction(wiring, 5), 0);   // насос не запитан

    for (int count : {3, 4, 5, 7}) {
        for (int errorId : {0, 2}) {
            GameState g = freshGame(4242);
            while (g.taskCount() != count) g.debugEndDay();
            CHECK(g.confirmAnswer(0, slotOf(g.task(0), errorId)));
            for (int i = 1; i < count; ++i) CHECK(g.confirmAnswer(i, slotOf(g.task(i), 1)));
            if (g.shiftPending()) CHECK(g.confirmShiftAction(kPowerMark));
            CHECK(g.endDay());
            CHECK(!g.isEnding());
        }
    }
}

static void testInterviewAndPreviousSave() {
    std::printf("самоотчёт и загрузка предыдущей версии банка\n");
    GameState g = freshGame(11);
    CHECK(g.confirmAnswer(0, slotOf(g.task(0), 1)));
    CHECK(g.confirmAnswer(1, slotOf(g.task(1), 1)));
    CHECK(g.task(2).kind == TaskKind::SelfReport);
    for (int answer = 0; answer < 3; ++answer) {
        GameState copy;
        CHECK(copy.deserialize(g.serialize()));
        copy.debugSetRating(62);
        CHECK(copy.confirmAnswer(2, slotOf(copy.task(2), answer)));
        CHECK_EQ(copy.rating(), 60);
        CHECK_EQ(copy.task(2).chosenId, answer);
        CHECK(!copy.confirmAnswer(2, 0));
        CHECK_EQ(copy.rating(), 60);
    }

    // Экспорт от предыдущего исполняемого файла: день 1, первое задание подтверждено.
    const std::string savedV4 = R"SAVE(v=4
rng=15755400384260043850
day=1
rating=43
prisoner=1813
morning=0
number_confirmed=0
force_release=0
prev_pair=-1
day_seed=11769803791402734189
legacy_block=0
task_count=3
uses0=0
uses1=0
uses2=1
uses3=0
uses4=0
uses5=0
uses6=1
uses7=1
uses8=0
uses9=0
block0=37
task0_confirmed=1
task0_chosen=0
block1=15
task1_confirmed=0
task1_chosen=-1
block2=47
task2_confirmed=0
task2_chosen=-1
shift_done=0
shift_action=-1
story_day=3
legacy_day=0
power_choice=-1
power_day=0
flags=0
strikes=1
killed=0
)SAVE";
    GameState old;
    CHECK(old.deserialize(savedV4));
    CHECK_EQ(old.rating(), 43);
    CHECK_EQ(old.strikes(), 1);
    CHECK_EQ(old.currentTask(), 1);
    CHECK(old.task(0).kind == TaskKind::Note && old.task(0).scenario == 1 && old.task(0).chosenId == 0);
    CHECK(old.task(1).kind == TaskKind::Sector && old.task(1).scenario == 3);
    CHECK(old.task(2).kind == TaskKind::Memory && old.task(2).scenario == 5);
    old.balance.releaseChance = 0.0;
    finishTest(old);
    CHECK(old.endDay());
    int questions = 0;
    for (int i = 0; i < old.taskCount(); ++i)
        if (methodOf(old.task(i).kind) == Method::Interview) ++questions;
    CHECK_EQ(questions, 1);
}

static void testRelease() {
    std::printf("освобождение: 2%% на рассвете; наказание исключает случайный выход\n");
    // Частота: доля игр, где освобождение выпало именно на данном рассвете.
    {
        int firstDay = 0;
        int secondDay = 0;
        const int runs = 200000;
        for (int i = 0; i < runs; ++i) {
            GameState g;
            g.newGame(1000003ull * static_cast<uint64_t>(i) + 17);
            if (g.morning() == Morning::Release) {
                ++firstDay; // проверка идёт с первого же дня
                continue;
            }
            g.debugEndDay();
            if (g.morning() == Morning::Release) ++secondDay;
        }
        const double p1 = static_cast<double>(firstDay) / runs;
        const double p2 = static_cast<double>(secondDay) / (runs - firstDay);
        std::printf("  день 1: %.4f, день 2: %.4f (ожидается 0.0200)\n", p1, p2);
        CHECK(p1 > 0.018 && p1 < 0.022);
        CHECK(p2 > 0.018 && p2 < 0.022);
    }
    // Принудительный режим нужен для проверки независимо от рейтинга.
    {
        GameState g = freshGame(8);
        g.debugCompleteTasks();
        g.debugSetRating(5);
        g.debugForceRelease();
        CHECK(g.endDay());
        CHECK(g.morning() == Morning::Release);
        CHECK(g.isEnding());
    }
    {
        GameState g = freshGame(8);
        g.debugCompleteTasks();
        g.debugSetRating(95);
        g.debugForceRelease();
        CHECK(g.endDay());
        CHECK(g.morning() == Morning::Release);
    }
    GameState punished = freshGame(8);
    punished.balance.releaseChance = 1.0;
    punished.debugSetRating(20);
    punished.debugEndDay();
    CHECK(punished.morning() == Morning::BadLow);
    // При шансе 0 освобождения нет никогда, при 100 — сразу.
    {
        GameState g;
        g.balance.releaseChance = 1.0;
        g.newGame(1);
        CHECK(g.morning() == Morning::Release);
    }
}

static void testSaveLoad() {
    std::printf("сохранение: исход утра и прогресс дня\n");
    GameState g = freshGame(4242);
    g.debugEndDay();
    g.debugEndDay(); // день 3, смена
    CHECK(g.confirmAnswer(0, slotOf(g.task(0), 2)));
    const std::string packed = GameState::pack(g.serialize());
    CHECK(packed.find("rating") == std::string::npos); // в файле рейтинг не читается

    std::string plain;
    CHECK(GameState::unpack(packed, &plain));
    CHECK(plain == g.serialize());
    CHECK(GameState::unpack(packed + "\n", &plain));

    GameState h;
    h.balance.releaseChance = 0.0;
    CHECK(h.deserialize(plain));
    CHECK_EQ(h.day(), g.day());
    CHECK_EQ(h.rating(), g.rating());
    CHECK(h.morning() == g.morning());
    CHECK_EQ(h.prisonerNumber(), g.prisonerNumber());
    CHECK_EQ(h.currentTask(), 1);
    CHECK(h.shift().kind == g.shift().kind);
    CHECK_EQ(h.shift().invoiceSeal, g.shift().invoiceSeal);
    for (int i = 0; i < g.taskCount(); ++i) {
        CHECK_EQ(h.task(i).variant, g.task(i).variant);
        CHECK_EQ(h.task(i).scenario, g.task(i).scenario);
        CHECK(h.task(i).order == g.task(i).order);
        for (int s = 0; s < 3; ++s) CHECK_EQ(h.task(i).answers[s].id, g.task(i).answers[s].id);
    }
    // Загрузка не даёт переиграть подтверждённый ответ.
    const int r = h.rating();
    CHECK(!h.confirmAnswer(0, 0));
    CHECK_EQ(h.rating(), r);

    // Дальше обе копии живут одинаково: загрузка не запускает новую проверку 2%.
    GameState g2 = g;
    g2.balance.releaseChance = 0.5;
    GameState h2;
    h2.balance.releaseChance = 0.5;
    CHECK(h2.deserialize(g2.serialize()));
    for (int i = 0; i < 40 && !g2.isEnding(); ++i) {
        g2.debugEndDay();
        h2.debugEndDay();
        CHECK(g2.morning() == h2.morning());
        CHECK_EQ(g2.day(), h2.day());
    }
    // Исход утра хранится в файле: повторная загрузка его не меняет.
    for (int i = 0; i < 20; ++i) {
        GameState again;
        again.balance.releaseChance = 0.5;
        CHECK(again.deserialize(g2.serialize()));
        CHECK(again.morning() == g2.morning());
        CHECK_EQ(again.day(), g2.day());
    }

    // Битые данные отклоняются.
    GameState bad;
    CHECK(!bad.deserialize("v=1\nday=abc\n"));
    CHECK(!bad.deserialize(""));
    std::string tampered = packed;
    tampered[tampered.size() - 3] = (tampered[tampered.size() - 3] == '0') ? '1' : '0';
    CHECK(!GameState::unpack(tampered, &plain));
    CHECK(!GameState::unpack("мусор", &plain));
}

static void testBalanceFile(const char* path) {
    std::printf("balance.ini\n");
    Balance b;
    std::string err;
    CHECK(b.loadText("rating.start = 40\nthreshold.watch_max = 75 # комментарий\n"
                     "gauge.accept_journal = -9\nsector.speech = mid\nrelease.chance_percent = 5\n",
                     &err));
    CHECK_EQ(b.start, 40);
    CHECK_EQ(b.watchMax, 75);
    CHECK(b.gauge[0] == Effect::add(-9));
    CHECK(b.sector[1] == Effect::mid());
    CHECK(b.releaseChance > 0.049 && b.releaseChance < 0.051);
    CHECK(bandOf(b, 76) == Band::BadHigh);

    // Ошибки: баланс остаётся прежним, сообщение называет строку.
    Balance c;
    CHECK(!c.loadText("rating.start = 40\nнеизвестно = 1\n", &err));
    CHECK(err.find("строка 2") != std::string::npos);
    CHECK_EQ(c.start, 50);
    CHECK(!c.loadText("gauge.accept_journal = много\n", &err));
    CHECK(!c.loadText("threshold.bad_low_max = 90\n", &err)); // пороги не по возрастанию
    CHECK_EQ(c.badLowMax, 20);

    if (path) {
        // Файл из поставки обязан совпадать со значениями из ТЗ.
        Balance fromFile;
        fromFile.start = -1; // убедимся, что значение действительно прочитано
        err.clear();
        CHECK(fromFile.loadFile(path, &err));
        if (!err.empty()) std::printf("  %s\n", err.c_str());
        const Balance def;
        CHECK_EQ(fromFile.start, def.start);
        CHECK_EQ(fromFile.badLowMax, def.badLowMax);
        CHECK_EQ(fromFile.confirmMax, def.confirmMax);
        CHECK_EQ(fromFile.normalMax, def.normalMax);
        CHECK_EQ(fromFile.watchMax, def.watchMax);
        CHECK_EQ(fromFile.shiftEvery, def.shiftEvery);
        CHECK(fromFile.releaseChance > 0.0199 && fromFile.releaseChance < 0.0201);
        for (int o = 0; o < 2; ++o)
            for (int a = 0; a < 3; ++a) CHECK(fromFile.cards[o][a] == def.cards[o][a]);
        for (int a = 0; a < 3; ++a) {
            CHECK(fromFile.gauge[a] == def.gauge[a]);
            CHECK(fromFile.sector[a] == def.sector[a]);
            CHECK(fromFile.seal[a] == def.seal[a]);
            CHECK(fromFile.signal[a] == def.signal[a]);
            CHECK(fromFile.power[a] == def.power[a]);
            CHECK(fromFile.rations[a] == def.rations[a]);
            CHECK(fromFile.vitals[a] == def.vitals[a]);
            CHECK(fromFile.note[a] == def.note[a]);
            CHECK(fromFile.headcount[0][a] == def.headcount[0][a]);
            CHECK(fromFile.headcount[1][a] == def.headcount[1][a]);
        }
        CHECK_EQ(fromFile.convoyStrikesToKill, def.convoyStrikesToKill);
        CHECK_EQ(fromFile.convoyReminder, def.convoyReminder);
        CHECK_EQ(fromFile.convoyStrikeEvery, def.convoyStrikeEvery);
        CHECK_EQ(fromFile.convoyShiftReminder, def.convoyShiftReminder);
        CHECK_EQ(fromFile.convoyEveningReminder, def.convoyEveningReminder);
        CHECK_EQ(fromFile.convoyLagSeconds, def.convoyLagSeconds);
    }
}

int main(int argc, char** argv) {
    testTowardMiddle();
    testClamp();
    testBands();
    testTables();
    testNewTables();
    testSameAnswerDifferentOrders();
    testSpecExample();
    testNoDoubleScoring();
    testShifts();
    testStoryShift();
    testDisciplineSave();
    testLegacySave();
    testDread();
    testRouteDecidedOncePerDay();
    testScenarioBank();
    testInterviewAndPreviousSave();
    testRelease();
    testSaveLoad();
    testBalanceFile(argc > 1 ? argv[1] : nullptr);

    std::printf("\nпроверок: %d, провалов: %d\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
