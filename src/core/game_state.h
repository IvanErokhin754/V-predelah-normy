// Состояние прохождения: номер дня, скрытый рейтинг, исход утра, задания дня.
// Модуль ничего не знает о графике и вводе — его можно тестировать отдельно.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "balance.h"
#include "rng.h"
#include "scenarios.h"

namespace core {

// Что происходит утром. Решается один раз на рассвете и хранится в сохранении.
enum class Morning {
    Normal,        // 35–65: привычный порядок вызова
    ConfirmNumber, // 21–34: конвоир просит подтвердить номер у двери
    Watch,         // 66–79: дополнительное наблюдение
    BadLow,        // 0–20: «Рабочее назначение отменено»
    BadHigh,       // 80–100: «Вас ожидает индивидуальное собеседование»
    Release        // сработали 2%: хорошая концовка
};

// Вид сектора Д-4 с галереи. Выводится из выбора на смене и номера дня.
enum class D4 {
    Lit,       // основное питание: окна горят
    Dark,      // обесточен (рубильник) или жильцы переведены («Сектор занят», со следующего утра)
    Emergency  // резерв: основной свет погашен, у дверей слабые аварийные лампы
};

// Сюжетные отметки: каждая выдаётся один раз за прохождение.
enum StoryFlag {
    kFlagGalleryIntro = 1, // первый выход на галерею: конвоир ждёт у шлюза до 12 с
    kFlagTransferLine = 2, // «Жильцы сектора Д-4 переведены» прозвучало
    kFlagBackupDelay = 4,  // конвоир молча задержался у камеры после «Резерва»
    kFlagCutKnock = 8      // стук из обесточенного сектора прозвучал
};

class GameState {
public:
    Balance balance;

    // Начинает игру с первого дня. Рассвет первого дня тоже проверяет освобождение.
    void newGame(uint64_t seed);

    int day() const { return day_; }
    Morning morning() const { return morning_; }
    int prisonerNumber() const { return prisoner_; }
    bool isEnding() const {
        return morning_ == Morning::BadLow || morning_ == Morning::BadHigh ||
               morning_ == Morning::Release;
    }
    // Игра окончена: концовка утра или расправа конвоира. Ничего не начисляется.
    bool over() const { return isEnding() || killed_; }

    static constexpr int kMaxTasks = 7;
    int taskCount() const { return taskCount_; }
    const Task& task(int index) const { return tasks_[index]; }
    const Shift& shift() const { return shift_; }

    // Индекс первого неподтверждённого задания теста или taskCount(), если тест пройден.
    int currentTask() const;
    bool testDone() const { return currentTask() == taskCount_; }
    bool shiftPending() const { return shift_.kind != ShiftKind::None && !shift_.done; }
    // Обязательные задания дня: тест и, если сегодня смена, действие смены.
    bool mandatoryDone() const { return testDone() && !shiftPending(); }

    // Подтверждает ответ в позиции slot (0–2, как на экране) для задания taskIndex.
    // Возвращает false и ничего не меняет, если задание уже подтверждено,
    // очередь до него не дошла или аргументы некорректны.
    bool confirmAnswer(int taskIndex, int slot);
    bool confirmInteraction(int taskIndex, int input);

    // Первое подтверждённое действие завершает смену. Смена доступна после теста.
    bool confirmShiftAction(int action);

    // Утреннее подтверждение номера у двери: рейтинг не меняется.
    bool numberConfirmed() const { return numberConfirmed_; }
    void confirmNumber() { numberConfirmed_ = true; }

    // Закрывает день: маршрут следующего утра определяется здесь, один раз,
    // по итоговому рейтингу. Затем наступает рассвет нового дня.
    // Возвращает false, если обязательные задания не выполнены или игра окончена.
    bool endDay();

    // --- сюжетная смена «Рубильник» (v0.3) ---
    int storyShiftDay() const { return storyDay_; }
    // Какая смена в указанный день по расписанию этого прохождения.
    ShiftKind shiftKindFor(int day) const;
    int powerChoice() const { return powerChoice_; } // -1 — смена ещё не пройдена
    int powerChoiceDay() const { return powerChoiceDay_; }
    // Тревога 0–3: растёт с днями; после «Отключить» на Д-4 — на ступень выше.
    // Ничего не меняет в рейтинге, только то, что пленный видит и слышит.
    int dread() const;
    D4 d4State() const;
    bool storyFlag(int flag) const { return (flags_ & flag) != 0; }
    void setStoryFlag(int flag) { flags_ |= flag; }
    // Что из последствий смены причитается сейчас (и ещё не выдано).
    bool cutKnockDue() const;     // стук на обратном пути в день отключения
    bool transferLineDue() const; // реплика о переводе на первом проходе после «Сектор занят»
    bool backupDelayDue() const;  // молчаливая задержка конвоира утром после «Резерва»

    // --- дисциплина конвоя: предупреждения за день хранятся в сохранении ---
    int strikes() const { return strikes_; }
    void addStrike() { ++strikes_; }
    bool killed() const { return killed_; }
    void setKilled() { killed_ = true; } // третье предупреждение: исход больше не меняется

    // Сохранение. Текст «ключ=значение»; pack/unpack делают его нечитаемым
    // в блокноте, чтобы рейтинг не подсматривали в файле.
    std::string serialize() const;
    bool deserialize(const std::string& text);
    static std::string pack(const std::string& plain);
    static bool unpack(const std::string& packed, std::string* plain);

    // --- для режима разработчика и тестов; в обычной игре нигде не показывается ---
    int rating() const { return rating_; }
    void debugSetRating(int value);
    void debugForceRelease() { forceRelease_ = true; }
    bool debugReleaseForced() const { return forceRelease_; }
    void debugCompleteTest();
    void debugCompleteTasks(); // закрывает задания дня без начисления очков
    void debugEndDay();        // завершает день в обход проверки заданий
    // Подменяет задания дня на указанные варианты (для проверки экранов).
    // В сохранение не попадает: после загрузки день собирается заново из зерна.
    void debugSetTasks(int first, int second);
    void debugSetScenario(TaskKind family, int scenario);
    // Перейти к началу указанного дня (задания и смены прошлых дней закрываются без очков).
    void debugGotoDay(int day);

private:
    void dawn(Band route);
    void buildDay(bool newBlock);
    void selectBlock(Rng& rng);

    Rng rng_{1};
    int day_ = 0;
    int rating_ = 50;
    int prisoner_ = 0;
    Morning morning_ = Morning::Normal;
    bool numberConfirmed_ = false;
    bool forceRelease_ = false;

    int storyDay_ = 3;       // день сюжетной смены «Рубильник»
    int legacyDay_ = 0;      // день из сохранения v0.2: его смена — по расписанию v0.2
    int powerChoice_ = -1;   // выбор на сюжетной смене
    int powerChoiceDay_ = 0;
    int flags_ = 0;          // StoryFlag
    int strikes_ = 0;        // предупреждения конвоя за текущий день
    bool killed_ = false;    // запущена расправа

    int prevPair_ = -1;    // связка вчерашнего дня
    int todayPair_ = -1;   // связка сегодняшнего дня
    uint64_t daySeed_ = 0; // зерно, из которого собраны задания дня
    bool legacyBlock_ = false;
    int taskCount_ = 0;
    std::array<int, kFamilyCount> scenarioUses_{};
    std::array<int, kMaxTasks> block_{};
    Task tasks_[kMaxTasks];
    Shift shift_;
};

} // namespace core
