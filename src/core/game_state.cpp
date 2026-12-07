#include "game_state.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <sstream>
#include <utility>

namespace core {

namespace {

Morning morningFromBand(Band band) {
    switch (band) {
        case Band::BadLow: return Morning::BadLow;
        case Band::Confirm: return Morning::ConfirmNumber;
        case Band::Normal: return Morning::Normal;
        case Band::Watch: return Morning::Watch;
        case Band::BadHigh: return Morning::BadHigh;
    }
    return Morning::Normal;
}

} // namespace

void GameState::newGame(uint64_t seed) {
    rng_ = Rng(seed);
    day_ = 0;
    rating_ = balance.start;
    prisoner_ = rng_.range(1000, 9999);
    prevPair_ = -1;
    todayPair_ = -1;
    legacyBlock_ = false;
    taskCount_ = 0;
    scenarioUses_.fill(0);
    block_.fill(-1);
    storyDay_ = std::max(1, balance.shiftEvery); // первый рабочий день
    legacyDay_ = 0;
    powerChoice_ = -1;
    powerChoiceDay_ = 0;
    flags_ = 0;
    strikes_ = 0;
    killed_ = false;
    dawn(bandOf(balance, rating_));
}

ShiftKind GameState::shiftKindFor(int day) const {
    if (day == legacyDay_) return legacyShiftKindForDay(balance, day); // доигрываем по правилам v0.2
    if (day == storyDay_) return ShiftKind::Power;
    const int every = std::max(1, balance.shiftEvery);
    if (day < storyDay_ || day % every != 0) return ShiftKind::None;
    // После сюжетной смены: «пломба», «сигнал», «пломба», ...
    const int n = (day - storyDay_) / every;
    return n % 2 == 1 ? ShiftKind::Seal : ShiftKind::Signal;
}

D4 GameState::d4State() const {
    switch (powerChoice_) {
        case kPowerCut: return D4::Dark;
        case kPowerBackup: return D4::Emergency;
        case kPowerMark: return day_ > powerChoiceDay_ ? D4::Dark : D4::Lit; // отсрочка до утра
        default: return D4::Lit;
    }
}

bool GameState::cutKnockDue() const {
    return powerChoice_ == kPowerCut && day_ == powerChoiceDay_ && !storyFlag(kFlagCutKnock);
}

bool GameState::transferLineDue() const {
    return powerChoice_ == kPowerMark && day_ > powerChoiceDay_ && !storyFlag(kFlagTransferLine);
}

bool GameState::backupDelayDue() const {
    if (powerChoice_ != kPowerBackup || day_ <= powerChoiceDay_ || storyFlag(kFlagBackupDelay)) return false;
    return morning_ == Morning::Normal || morning_ == Morning::ConfirmNumber || morning_ == Morning::Watch;
}

void GameState::dawn(Band route) {
    ++day_;
    numberConfirmed_ = false;
    strikes_ = 0; // предупреждения считаются за день

    // Бросок расходует одно значение ГСЧ на рассвет. При назначенном
    // переназначении случайное освобождение невозможно.
    const bool rolled = rng_.unit() < balance.releaseChance;
    const bool transfer = route == Band::BadLow || route == Band::BadHigh;
    const bool release = forceRelease_ || (rolled && !transfer);
    forceRelease_ = false;
    morning_ = release ? Morning::Release : morningFromBand(route);

    daySeed_ = rng_.next();
    legacyBlock_ = false;
    buildDay(true);
}

void GameState::selectBlock(Rng& rng) {
    const auto yesterday = block_;
    const int yesterdayCount = taskCount_;
    taskCount_ = day_ < 3 ? day_ + 2 : shiftKindFor(day_) != ShiftKind::None ? 5 : rng.range(5, 7);
    std::array<int, kFamilyCount> families{};
    for (int i = 0; i < kFamilyCount; ++i) families[i] = i;
    const int interviews = day_ < 3 ? 1 : 2;
    auto choose = [&](auto&& chooseNext, int pos, int remainingInterviews) -> bool {
        if (pos == taskCount_) {
            if (taskCount_ != yesterdayCount) return true;
            for (int i = 0; i < taskCount_; ++i)
                if (block_[i] / kScenariosPerFamily != yesterday[i] / kScenariosPerFamily) return true;
            return false;
        }
        for (int i = pos; i < kFamilyCount; ++i) {
            const int family = families[i];
            const auto method = methodOf(static_cast<TaskKind>(family));
            // Первый опрос появляется в конце первого блока, после привычных процедур.
            if (day_ == 1 && method == Method::Interview &&
                (family != static_cast<int>(TaskKind::SelfReport) || pos != taskCount_ - 1)) continue;
            const int nextRemaining = remainingInterviews - (method == Method::Interview ? 1 : 0);
            if (nextRemaining < 0 || nextRemaining >= taskCount_ - pos) continue;
            if (pos >= 2 &&
                method == methodOf(static_cast<TaskKind>(families[pos - 1])) &&
                method == methodOf(static_cast<TaskKind>(families[pos - 2]))) continue;
            std::swap(families[pos], families[i]);
            block_[pos] = family * kScenariosPerFamily;
            if (chooseNext(chooseNext, pos + 1, nextRemaining)) return true;
            std::swap(families[pos], families[i]);
        }
        return false;
    };
    // Случайный приоритет семейств, затем выбор допустимого порядка.
    for (int i = kFamilyCount - 1; i > 0; --i) std::swap(families[i], families[rng.range(0, i)]);
    choose(choose, 0, interviews);
    for (int i = 0; i < taskCount_; ++i) {
        const int family = families[i];
        const int used = scenarioUses_[family]++;
        const int cycle = used / kScenariosPerFamily;
        auto shuffledDeck = [this, family](int round) {
            Rng deck(static_cast<uint64_t>(prisoner_) * 104729 + family * 65537ull + round);
            std::array<int, kScenariosPerFamily> order{0, 1, 2, 3, 4, 5};
            for (int j = kScenariosPerFamily - 1; j > 0; --j) std::swap(order[j], order[deck.range(0, j)]);
            return order;
        };
        auto order = shuffledDeck(cycle);
        // Эта перестановка не меняет последний элемент предыдущего цикла.
        if (cycle > 0 && order.front() == shuffledDeck(cycle - 1).back()) std::swap(order[0], order[1]);
        block_[i] += order[used % kScenariosPerFamily];
    }
    for (int i = taskCount_; i < kMaxTasks; ++i) block_[i] = -1;
}

void GameState::buildDay(bool newBlock) {
    Rng r(daySeed_);
    if (legacyBlock_) {
        const int n = pairCount();
        int index = r.range(0, prevPair_ < 0 ? n - 1 : n - 2);
        if (prevPair_ >= 0 && index >= prevPair_) ++index;
        todayPair_ = index;

        int first = 0;
        int second = 0;
        pairVariants(index, &first, &second);
        if (r.range(0, 1) == 1) std::swap(first, second);
        tasks_[0] = makeTask(balance, first, r);
        tasks_[1] = makeTask(balance, second, r);
    } else {
        if (newBlock) selectBlock(r);
        // Материалы и порядок ответов собираются одинаково при старте и загрузке.
        r = Rng(daySeed_ ^ 0x174BB9A46F104E09ull);
        for (int i = 0; i < taskCount_; ++i) {
            tasks_[i] = makeScenario(balance, static_cast<TaskKind>(block_[i] / kScenariosPerFamily),
                                     block_[i] % kScenariosPerFamily, r);
        }
    }

    const ShiftKind kind = shiftKindFor(day_);
    const bool story = kind == ShiftKind::Power && day_ == storyDay_ && day_ != legacyDay_;
    shift_ = story ? makeStoryShift(r) : makeShift(kind, r);
}

void GameState::debugSetTasks(int first, int second) {
    if (first < 0 || first >= kVariantCount || second < 0 || second >= kVariantCount) return;
    Rng r(daySeed_ ^ 0x5EEDull);
    tasks_[0] = makeTask(balance, first, r);
    tasks_[1] = makeTask(balance, second, r);
}

void GameState::debugSetScenario(TaskKind family, int scenario) {
    if (testDone() || static_cast<int>(family) < 0 || static_cast<int>(family) >= kFamilyCount ||
        scenario < 0 || scenario >= kScenariosPerFamily) return;
    Rng r(daySeed_ ^ 0x5EEDull);
    tasks_[currentTask()] = makeScenario(balance, family, scenario, r);
}

int GameState::currentTask() const {
    for (int i = 0; i < taskCount_; ++i)
        if (!tasks_[i].confirmed) return i;
    return taskCount_;
}

bool GameState::confirmAnswer(int taskIndex, int slot) {
    if (over()) return false;
    if (slot < 0 || slot > 2) return false;
    // Подтверждать можно только текущее задание: уже принятые ответы
    // не редактируются, а до следующих очередь ещё не дошла.
    if (taskIndex < 0 || taskIndex >= taskCount_ || taskIndex != currentTask()) return false;

    Task& t = tasks_[taskIndex];
    const Answer& a = t.answers[slot];
    rating_ = applyEffect(balance, rating_, a.effect);
    t.confirmed = true;
    t.chosenId = a.id;
    return true;
}

bool GameState::confirmInteraction(int taskIndex, int input) {
    if (taskIndex < 0 || taskIndex >= taskCount_ || taskIndex != currentTask()) return false;
    const Task& t = tasks_[taskIndex];
    if (t.kind != TaskKind::Memory && t.kind != TaskKind::Routing && t.kind != TaskKind::Sorting) return false;
    const int id = gradeInteraction(t, input);
    for (int slot = 0; slot < 3; ++slot)
        if (t.answers[slot].id == id) return confirmAnswer(taskIndex, slot);
    return false;
}

bool GameState::confirmShiftAction(int action) {
    if (over()) return false;
    if (action < 0 || action > 2) return false;
    if (!testDone() || !shiftPending()) return false;

    const Effect& e = shift_.kind == ShiftKind::Seal     ? balance.seal[action]
                      : shift_.kind == ShiftKind::Signal ? balance.signal[action]
                                                         : balance.power[action];
    rating_ = applyEffect(balance, rating_, e);
    shift_.done = true;
    shift_.action = action;
    if (shift_.story) {
        powerChoice_ = action;
        powerChoiceDay_ = day_;
    }
    return true;
}

bool GameState::endDay() {
    if (over() || !mandatoryDone()) return false;
    const Band route = bandOf(balance, rating_); // решение — один раз, по итогу дня
    prevPair_ = todayPair_;
    dawn(route);
    return true;
}

void GameState::debugSetRating(int value) {
    rating_ = std::clamp(value, balance.minRating, balance.maxRating);
}

void GameState::debugCompleteTest() {
    for (int i = 0; i < taskCount_; ++i) tasks_[i].confirmed = true;
}

void GameState::debugCompleteTasks() {
    debugCompleteTest();
    if (shift_.kind != ShiftKind::None) shift_.done = true;
}

void GameState::debugEndDay() {
    if (over()) return;
    debugCompleteTasks();
    endDay();
}

void GameState::debugGotoDay(int day) {
    while (day_ < day && !over()) {
        forceRelease_ = false;
        debugCompleteTasks();
        const Band route = bandOf(balance, rating_);
        prevPair_ = todayPair_;
        // Рассвет без броска 2%: переход к нужному дню не должен кончиться освобождением.
        ++day_;
        numberConfirmed_ = false;
        strikes_ = 0;
        morning_ = morningFromBand(route);
        daySeed_ = rng_.next();
        legacyBlock_ = false;
        buildDay(true);
    }
}

// ---------------------------------------------------------------- сохранение

std::string GameState::serialize() const {
    std::ostringstream out;
    out << "v=5\n";
    out << "rng=" << rng_.state << "\n";
    out << "day=" << day_ << "\n";
    out << "rating=" << rating_ << "\n";
    out << "prisoner=" << prisoner_ << "\n";
    out << "morning=" << static_cast<int>(morning_) << "\n";
    out << "number_confirmed=" << (numberConfirmed_ ? 1 : 0) << "\n";
    out << "force_release=" << (forceRelease_ ? 1 : 0) << "\n";
    out << "prev_pair=" << prevPair_ << "\n";
    out << "day_seed=" << daySeed_ << "\n";
    out << "legacy_block=" << legacyBlock_ << "\n";
    out << "task_count=" << taskCount_ << "\n";
    for (int i = 0; i < kFamilyCount; ++i) out << "uses" << i << '=' << scenarioUses_[i] << '\n';
    for (int i = 0; i < taskCount_; ++i) {
        out << "block" << i << '=' << block_[i] << '\n';
        out << "task" << i << "_confirmed=" << (tasks_[i].confirmed ? 1 : 0) << "\n";
        out << "task" << i << "_chosen=" << tasks_[i].chosenId << "\n";
    }
    out << "shift_done=" << (shift_.done ? 1 : 0) << "\n";
    out << "shift_action=" << shift_.action << "\n";
    out << "story_day=" << storyDay_ << "\n";
    out << "legacy_day=" << legacyDay_ << "\n";
    out << "power_choice=" << powerChoice_ << "\n";
    out << "power_day=" << powerChoiceDay_ << "\n";
    out << "flags=" << flags_ << "\n";
    out << "strikes=" << strikes_ << "\n";
    out << "killed=" << (killed_ ? 1 : 0) << "\n";
    return out.str();
}

bool GameState::deserialize(const std::string& text) {
    std::map<std::string, std::string> kv;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        kv[line.substr(0, eq)] = line.substr(eq + 1);
    }

    bool ok = true;
    auto getU64 = [&](const char* key) -> uint64_t {
        auto it = kv.find(key);
        if (it == kv.end() || it->second.empty()) {
            ok = false;
            return 0;
        }
        char* end = nullptr;
        const uint64_t v = std::strtoull(it->second.c_str(), &end, 10);
        if (*end != '\0') ok = false;
        return v;
    };
    auto getInt = [&](const char* key) -> int {
        auto it = kv.find(key);
        if (it == kv.end() || it->second.empty()) {
            ok = false;
            return 0;
        }
        char* end = nullptr;
        const long v = std::strtol(it->second.c_str(), &end, 10);
        if (*end != '\0') ok = false;
        return static_cast<int>(v);
    };

    // v1 — сохранения версии 0.1 с другим набором заданий; v2 — версия 0.2, читается.
    const int version = getInt("v");
    if (version < 2 || version > 5) return false;
    const uint64_t rngState = getU64("rng");
    const int day = getInt("day");
    const int rating = getInt("rating");
    const int prisoner = getInt("prisoner");
    const int morning = getInt("morning");
    const int numberConfirmed = getInt("number_confirmed");
    const int forceRelease = getInt("force_release");
    const int prevPair = getInt("prev_pair");
    const uint64_t daySeed = getU64("day_seed");
    const bool legacyBlock = version < 4 || getInt("legacy_block") != 0;
    const int count = version < 4 ? 2 : getInt("task_count");
    if (legacyBlock ? count != 2 : count < 3 || count > kMaxTasks) return false;
    std::array<int, kFamilyCount> uses{};
    std::array<int, kMaxTasks> block;
    block.fill(-1);
    if (version >= 4) {
        const int savedFamilies = version == 4 ? kTechnicalFamilyCount : kFamilyCount;
        for (int i = 0; i < savedFamilies; ++i) {
            uses[i] = getInt(("uses" + std::to_string(i)).c_str());
            if (uses[i] < 0 || uses[i] > day || uses[i] == 2147483647) return false;
        }
        if (!legacyBlock) {
            int families = 0;
            for (int i = 0; i < count; ++i) {
                const int id = getInt(("block" + std::to_string(i)).c_str());
                if (id < 0 || id >= savedFamilies * kScenariosPerFamily) return false;
                const int family = id / kScenariosPerFamily;
                if ((families & (1 << family)) != 0 || uses[family] == 0) return false;
                families |= 1 << family;
                block[i] = id;
            }
        }
    }
    bool taskConfirmed[kMaxTasks];
    int taskChosen[kMaxTasks];
    for (int i = 0; i < count; ++i) {
        const std::string prefix = "task" + std::to_string(i);
        taskConfirmed[i] = getInt((prefix + "_confirmed").c_str()) != 0;
        taskChosen[i] = getInt((prefix + "_chosen").c_str());
    }
    const bool shiftDone = getInt("shift_done") != 0;
    const int shiftAction = getInt("shift_action");

    // Поля версии 0.3. В сохранении v0.2 их нет: ноль предупреждений, исходный Д-4,
    // текущая смена доигрывается по правилам v0.2, а сюжетная смена назначается
    // на первый рабочий день после загруженного.
    const int every = std::max(1, balance.shiftEvery);
    int storyDay = (day / every + 1) * every, legacyDay = day, powerChoice = -1, powerDay = 0, flags = 0,
        strikes = 0, killed = 0;
    if (version >= 3) {
        storyDay = getInt("story_day");
        legacyDay = getInt("legacy_day");
        powerChoice = getInt("power_choice");
        powerDay = getInt("power_day");
        flags = getInt("flags");
        strikes = getInt("strikes");
        killed = getInt("killed");
    }

    if (!ok) return false;
    if (powerChoice < -1 || powerChoice > 2 || strikes < 0 || storyDay < 1) return false;
    if (day < 1 || morning < 0 || morning > static_cast<int>(Morning::Release)) return false;
    if (prevPair < -1 || prevPair >= pairCount()) return false;
    if (rating < balance.minRating || rating > balance.maxRating) return false;

    rng_.state = rngState;
    day_ = day;
    rating_ = rating;
    prisoner_ = prisoner;
    morning_ = static_cast<Morning>(morning); // исход утра берём из файла, без новой проверки
    numberConfirmed_ = numberConfirmed != 0;
    forceRelease_ = forceRelease != 0;
    prevPair_ = prevPair;
    daySeed_ = daySeed;
    storyDay_ = storyDay;
    legacyDay_ = legacyDay;
    powerChoice_ = powerChoice;
    powerChoiceDay_ = powerDay;
    flags_ = flags;
    strikes_ = strikes;
    killed_ = killed != 0;

    taskCount_ = count;
    legacyBlock_ = legacyBlock;
    scenarioUses_ = uses;
    block_ = block;
    buildDay(false); // зерно и банк дня сохранены
    for (int i = 0; i < taskCount_; ++i) {
        tasks_[i].confirmed = taskConfirmed[i];
        tasks_[i].chosenId = taskChosen[i];
    }
    if (shift_.kind != ShiftKind::None) {
        shift_.done = shiftDone;
        shift_.action = shiftAction;
    }
    return true;
}

namespace {

uint8_t keyByte(uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return static_cast<uint8_t>(s >> 24);
}

unsigned checksum(const std::string& s) {
    unsigned sum = 0;
    for (unsigned char c : s) sum = (sum * 31u + c) & 0xFFFFu;
    return sum;
}

const char kMagic[] = "NORMA1:";

} // namespace

std::string GameState::pack(const std::string& plain) {
    static const char* const hex = "0123456789abcdef";
    char head[8];
    std::snprintf(head, sizeof(head), "%04x", checksum(plain));
    std::string out = std::string(kMagic) + head + ":";
    uint32_t key = 0x5EEDu;
    for (unsigned char c : plain) {
        const uint8_t x = static_cast<uint8_t>(c ^ keyByte(key));
        out.push_back(hex[x >> 4]);
        out.push_back(hex[x & 15]);
    }
    return out;
}

bool GameState::unpack(const std::string& packed, std::string* plain) {
    const std::string magic = kMagic;
    if (packed.compare(0, magic.size(), magic) != 0) return false;
    if (packed.size() < magic.size() + 5) return false;
    const std::string sumText = packed.substr(magic.size(), 4);
    size_t pos = magic.size() + 5;

    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };

    std::string out;
    uint32_t key = 0x5EEDu;
    while (pos + 1 < packed.size()) {
        const int hi = nibble(packed[pos]);
        const int lo = nibble(packed[pos + 1]);
        if (hi < 0 || lo < 0) break; // хвостовые переводы строк и пробелы
        out.push_back(static_cast<char>(static_cast<uint8_t>(hi * 16 + lo) ^ keyByte(key)));
        pos += 2;
    }
    char expect[8];
    std::snprintf(expect, sizeof(expect), "%04x", checksum(out));
    if (sumText != expect) return false;
    *plain = out;
    return true;
}

int GameState::dread() const {
    int tier = 0;
    if (day_ >= balance.dreadDay1) tier = 1;
    if (day_ >= balance.dreadDay2) tier = 2;
    if (day_ >= balance.dreadDay3) tier = 3;
    if (powerChoice_ == kPowerCut && day_ > powerChoiceDay_) ++tier;
    return std::min(tier, 3);
}

} // namespace core
