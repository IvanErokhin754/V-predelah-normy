#include "terminal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace game {

namespace {

// Сетка экрана: символ 16x32 px (шрифт 8x16 с увеличением вдвое).
const float kScale = 2.0f;
float colX(int col) { return 32.0f + col * 16.0f; }
float rowY(int row) { return 16.0f + row * 32.0f; }

// Зелёный люминофор: #79FF8E и его приглушённый вариант.
const gfx::Rgba kBright{0.475f, 1.0f, 0.557f, 1.0f};
const gfx::Rgba kDim{0.26f, 0.60f, 0.33f, 1.0f};
const gfx::Rgba kFaint{0.14f, 0.34f, 0.19f, 1.0f};
const gfx::Rgba kInk{0.027f, 0.063f, 0.035f, 1.0f}; // цвет фона — для текста на подсветке

const float kCharsPerSecond = 40.0f; // ТЗ: 35–45 символов в секунду
const float kVoiceSeconds = 1.9f;
const float kFlatlineSeconds = 3.0f;

bool interactive(core::TaskKind kind) {
    return kind == core::TaskKind::Memory || kind == core::TaskKind::Routing ||
           kind == core::TaskKind::Sorting;
}

constexpr float actionLeft(int slot) { return 36.0f + slot * 248.0f; }
constexpr float kActionTop = 530.0f;

// Первые n символов строки UTF-8.
std::string prefix(const std::string& s, int n) {
    size_t i = 0;
    int count = 0;
    while (i < s.size()) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) {
            if (count == n) break;
            ++count;
        }
        ++i;
    }
    return s.substr(0, i);
}

// Печатает текст с учётом «бюджета» посимвольной печати: всё, что рисуется
// через put(), появляется на экране по порядку вызовов.
struct Printer {
    gfx::Renderer& r;
    int budget;
    int count = 0;

    bool open() const { return count < budget; }

    void put(int col, int row, const std::string& s, const gfx::Rgba& c) {
        const int n = font::length(s);
        const int visible = std::clamp(budget - count, 0, n);
        if (visible > 0) r.text(colX(col), rowY(row), kScale, c, visible == n ? s : prefix(s, visible));
        count += n;
    }
};

void separator(gfx::Renderer& r, int row) { r.rect(32, rowY(row) + 15, 960, 2, kFaint); }

void drawCards(gfx::Renderer& r, Printer& p, const core::Task& t) {
    p.put(0, 5, "В двух секторах обнаружены карточки с одним номером.", kDim);
    for (int i = 0; i < 2; ++i) {
        const int col = 1 + i * 30;
        if (p.open()) r.frame(colX(col) - 12, rowY(7) - 8, 28 * 16 + 8, 6 * 32 + 16, 2, kDim);
        p.put(col, 7, i == 0 ? "КАРТОЧКА ПЛЕННОГО · А" : "КАРТОЧКА ПЛЕННОГО · Б", kDim);
        p.put(col, 9, "НОМЕР   " + t.cardNumber, kBright);
        p.put(col, 10, "СЕКТОР  " + t.cardSector[i], kBright);
        p.put(col, 11, "ЗАПИСЬ  " + t.cardDate[i], kBright);
        p.put(col, 12, "СТАТУС  АКТИВНА", kBright);
    }
}

void drawScenarioEvidence(gfx::Renderer& r, const core::Task& task) {
    constexpr gfx::Rgba background{0.04f, 0.09f, 0.05f, 1};
    if (task.kind == core::TaskKind::Gauge) {
        constexpr float x0 = 52, y0 = 390, width = 896, height = 88;
        r.rect(x0, y0, width, height, background);
        r.frame(x0, y0, width, height, 2, kFaint);
        for (int i = 0; i <= 10; ++i) {
            const float x = x0 + 40 + i * 81;
            r.line(x, y0 + 28, x, y0 + 54, 2, kDim);
            r.textCentered(x, y0 + 59, 1, kDim, std::to_string(i * 10));
        }
        const float needle = x0 + 40 + task.gaugeNeedle * 8.1f;
        r.line(needle, y0 + 9, needle, y0 + 53, 4, kBright);
    } else if (task.kind == core::TaskKind::Headcount && task.scenario < 4) {
        static constexpr const char* frames[] = {"PPPP", "PKPKP", "PP|OO", "PP|PKP"};
        constexpr float x0 = 52, y0 = 344, width = 896, height = 134;
        r.rect(x0, y0, width, height, background);
        r.frame(x0, y0, width, height, 2, kFaint);
        r.text(x0 + 12, y0 + 7, 1, kDim, "REC / CAM-07");
        r.line(x0 + 22, y0 + 91, x0 + width - 22, y0 + 91, 2, kFaint);
        float x = 140;
        for (const char* mark = frames[task.scenario]; *mark; ++mark, x += 140) {
            if (*mark == '|') {
                r.line(x, y0 + 13, x, y0 + height - 9, 3, kBright);
                continue;
            }
            const auto shade = *mark == 'O' ? kFaint : kDim;
            r.rect(x - 12, y0 + 28, 24, 23, shade);
            r.rect(x - 18, y0 + 53, 36, 40, shade);
            r.rect(x - 16, y0 + 93, 12, 20, shade);
            r.rect(x + 4, y0 + 93, 12, 20, shade);
            if (*mark == 'K') {
                r.rect(x - 6, y0 + 35, 12, 3, kBright);
                r.textCentered(x, y0 + 115, 1, kBright, "К");
            }
        }
    }
}

void drawGauge(gfx::Renderer& r, Printer& p, const core::Task& t) {
    p.put(0, 5, "Фото прибора и запись в журнале смены.", kDim);

    // «Фотография» прибора: шкала 0–100 на 270 градусов и стрелка.
    if (p.open()) {
        const float cx = 224, cy = 356, radius = 128;
        r.rect(64, 200, 320, 292, gfx::Rgba{0.05f, 0.11f, 0.065f, 1});
        r.frame(64, 200, 320, 292, 2, kDim);
        r.text(72, 204, 1, kDim, "ФОТО ПРИБОРА");
        auto point = [&](float value, float rad, float* x, float* y) {
            const float angle = (225.0f - value * 2.7f) * kPi / 180.0f;
            *x = cx + rad * std::cos(angle);
            *y = cy - rad * std::sin(angle);
        };
        for (int v = 0; v < 100; v += 2) { // дуга шкалы
            float x0, y0, x1, y1;
            point(static_cast<float>(v), radius, &x0, &y0);
            point(static_cast<float>(v + 2), radius, &x1, &y1);
            r.line(x0, y0, x1, y1, 3, kDim);
        }
        for (int v = 0; v <= 100; v += 5) { // деления
            float x0, y0, x1, y1;
            const bool major = v % 10 == 0;
            point(static_cast<float>(v), radius, &x0, &y0);
            point(static_cast<float>(v), radius * (major ? 0.82f : 0.90f), &x1, &y1);
            r.line(x0, y0, x1, y1, major ? 3.0f : 2.0f, major ? kBright : kDim);
            if (v % 20 == 0) {
                float tx, ty;
                point(static_cast<float>(v), radius * 0.64f, &tx, &ty);
                r.textCentered(tx, ty - 8, 1, kBright, std::to_string(v));
            }
        }
        float nx, ny;
        point(static_cast<float>(t.gaugeNeedle), radius * 0.78f, &nx, &ny);
        r.line(cx, cy, nx, ny, 5, kBright);
        r.rect(cx - 7, cy - 7, 14, 14, kBright);
        r.textCentered(cx, cy + 62, 1, kDim, t.gaugeUnit);
    }

    p.put(24, 7, t.gaugeDevice, kBright);
    p.put(24, 8, t.gaugeArea, kDim);
    if (p.open()) r.frame(colX(24) - 12, rowY(10) - 8, 34 * 16, 2 * 32 + 20, 2, kDim);
    p.put(24, 10, "ЖУРНАЛ СМЕНЫ", kDim);
    p.put(24, 11, "Показание: " + std::to_string(t.gaugeJournal) + " " + t.gaugeUnit, kBright);
    p.put(24, 13, "Запись внесена оператором.", kDim);
}

// Г. Журнал выдачи пайков и фото лотка у двери камеры.
void drawRations(gfx::Renderer& r, Printer& p, const core::Task& t) {
    p.put(0, 5, "КАМЕРА " + std::to_string(t.rationCell) + " · ЖУРНАЛ ВЫДАЧИ ПАЙКОВ", kDim);
    for (int d = 0; d < t.rationDays; ++d) {
        const std::string day = "ДЕНЬ -" + std::to_string(t.rationDays - d);
        p.put(0, 7 + d, day + "   ВЫДАН 06:00", kBright);
    }
    p.put(0, 7 + t.rationDays + 1, "Посл. открытие двери:", kDim);
    p.put(0, 8 + t.rationDays + 1, t.rationLastDoor, kDim);
    if (p.open()) {
        // «Фото» лотка: все пайки на месте, обёртки целы.
        const float x0 = 560, y0 = 200, w = 400, h = 270;
        r.rect(x0, y0, w, h, gfx::Rgba{0.05f, 0.11f, 0.065f, 1});
        r.frame(x0, y0, w, h, 2, kDim);
        r.text(x0 + 8, y0 + 4, 1, kDim, "ФОТО ЛОТКА · КАМЕРА " + std::to_string(t.rationCell));
        r.frame(x0 + 40, y0 + 60, w - 80, h - 90, 3, kDim); // лоток
        for (int i = 0; i < t.rationDays; ++i) {
            const float bx = x0 + 60 + (i % 3) * 100, by = y0 + 80 + (i / 3) * 80;
            r.rect(bx, by, 80, 56, kDim);
            r.frame(bx, by, 80, 56, 2, kBright);
            r.line(bx, by + 28, bx + 80, by + 28, 2, kFaint); // целая обёртка
        }
    }
    p.put(36, 14, "Лоток: не тронут", kBright);
}

// Д. Снимок камеры наблюдения: людей на одного больше, чем в списке.
void drawPhoto(gfx::Renderer& r, Printer& p, const core::Task& t) {
    p.put(0, 5, t.photoCamera + " · " + t.photoTime + " · СПИСОК: " + std::to_string(t.photoListed) + " ЧЕЛ.", kDim);
    if (p.open()) {
        const float x0 = 48, y0 = 218, w = 640, h = 258;
        r.rect(x0, y0, w, h, gfx::Rgba{0.04f, 0.09f, 0.05f, 1});
        r.frame(x0, y0, w, h, 2, kDim);
        const float wallY = y0 + 140; // линия, где стена встречается с полом
        r.rect(x0 + 2, y0 + 2, w - 4, wallY - y0 - 2, gfx::Rgba{0.06f, 0.13f, 0.075f, 1});
        r.line(x0, wallY, x0 + w, wallY, 2, kFaint);
        for (int i = 0; i < 6; ++i) r.line(x0 + 60 + i * 104, wallY, x0 + 20 + i * 120, y0 + h, 1, kFaint);
        r.text(x0 + 8, y0 + 6, 1, kDim, "REC " + t.photoTime);
        const float gap = (w - 80) / static_cast<float>(t.photoPeople);
        for (int i = 0; i < t.photoPeople; ++i) {
            const bool extra = i == t.photoExtra;
            const float cx = x0 + 40 + gap * (i + 0.5f);
            // Лишний стоит вплотную к стене, спиной к камере: мельче и без лица.
            const float k = extra ? 0.72f : 1.0f;
            const float feet = extra ? wallY + 6 : y0 + h - 30 - (i % 2) * 14;
            const gfx::Rgba body = extra ? kFaint : kDim;
            r.rect(cx - 16 * k, feet - 70 * k, 32 * k, 48 * k, body);           // туловище
            r.rect(cx - 13 * k, feet - 22 * k, 10 * k, 22 * k, body);           // ноги
            r.rect(cx + 3 * k, feet - 22 * k, 10 * k, 22 * k, body);
            r.rect(cx - 11 * k, feet - 94 * k, 22 * k, 22 * k, extra ? kDim : kBright); // голова
            if (!extra) {
                r.rect(cx - 6, feet - 87, 3, 3, kInk); // глаза
                r.rect(cx + 3, feet - 87, 3, 3, kInk);
            }
        }
    }
    if (p.open()) r.frame(colX(44) - 8, rowY(6) - 8, 15 * 16 + 16, 8 * 32 + 8, 2, kDim);
    p.put(44, 6, "СПИСОК", kDim);
    // Номера в списке — из времени снимка, чтобы не менялись между кадрами.
    uint32_t seed = 0;
    for (char c : t.photoTime + t.photoCamera) seed = seed * 31 + static_cast<unsigned char>(c);
    for (int i = 0; i < t.photoListed; ++i) {
        seed = seed * 1103515245u + 12345u;
        const int number = 1000 + ((seed >> 8) & 0x7FFF) % 9000;
        p.put(44, 8 + i, std::to_string(i + 1) + ". № " + std::to_string(number), kBright);
    }
}

// Е. Лента датчика пульса: удары, потом прямая.
void drawVitals(gfx::Renderer& r, Printer& p, const core::Task& t, float replay) {
    p.put(0, 5, "ПЛЕННЫЙ № " + std::to_string(t.vitalsPrisoner) + " · ДАТЧИК ПУЛЬСА", kDim);
    if (p.open()) {
        const float x0 = 48, y0 = 208, w = 928, h = 150, mid = y0 + 90;
        r.rect(x0, y0, w, h, gfx::Rgba{0.04f, 0.09f, 0.05f, 1});
        r.frame(x0, y0, w, h, 2, kFaint);
        for (int gx = 1; gx < 16; ++gx) r.line(x0 + gx * 58, y0, x0 + gx * 58, y0 + h, 1, kFaint);
        const float flatX = x0 + w * t.vitalsFlatAt / 100.0f;
        float px = x0, py = mid;
        for (float x = x0; x < x0 + w; x += 4) {
            float y = mid;
            if (x < flatX) {
                const float local = std::fmod(x - x0, 72.0f);
                if (local > 30 && local < 34) y = mid - 58;
                else if (local >= 34 && local < 38) y = mid + 26;
                else if (local > 46 && local < 56) y = mid - 10;
            }
            const bool lit = replay >= 0 && (x - x0) / w <= replay;
            r.line(px, py, x, y, 3, lit ? kBright : kDim);
            px = x;
            py = y;
        }
        r.line(flatX, y0 + 6, flatX, y0 + h - 6, 1, kDim);
        r.text(flatX + 6, y0 + 6, 1, kBright, t.vitalsFlatTime);
    }
    if (p.open()) r.frame(colX(0) - 12, rowY(11) - 8, 44 * 16, 2 * 32 + 20, 2, kDim);
    p.put(0, 11, "ЖУРНАЛ " + t.vitalsJournalTime + "  Состояние: стабильно", kBright);
    p.put(0, 12, "Запись внесена автоматически.", kDim);
}

// Ж. Записка из камеры: листок, неровные строки.
void drawNote(gfx::Renderer& r, Printer& p, const core::Task& t) {
    p.put(0, 5, "КАМЕРА " + std::to_string(t.noteCell) + " · НАЙДЕНО ПРИ ОБЫСКЕ", kDim);
    if (p.open()) {
        const float x0 = 112, y0 = 212, w = 800, h = 236;
        r.rect(x0, y0, w, h, gfx::Rgba{0.06f, 0.13f, 0.075f, 1});
        // Рваный нижний край.
        for (int i = 0; i < 20; ++i) {
            const float x = x0 + i * 40;
            r.line(x, y0 + h, x + 20, y0 + h - 10, 2, kFaint);
            r.line(x + 20, y0 + h - 10, x + 40, y0 + h, 2, kFaint);
        }
        r.frame(x0, y0, w, h, 2, kFaint);
        r.text(x0 + w - 150, y0 + 8, 1, kFaint, "ДЕНЬ " + std::to_string(t.noteDay));
    }
    const std::vector<std::string> lines = font::wrap(t.noteText, 42);
    for (size_t i = 0; i < lines.size() && i < 4; ++i)
        p.put(9 + static_cast<int>(i % 2), 8 + static_cast<int>(i) * 2 - static_cast<int>(i / 2), lines[i], kBright);
}

} // namespace

void Terminal::reset() {
    typed_ = 0;
    total_ = 1 << 20;
    selected_ = -1;
    shownTask_ = -1;
    input_ = 0;
    memoryReveal_ = 0;
    flash_ = 0;
    voiceTimer_ = 0;
    confirmEvent_ = false;
    testDoneShown_ = false;
}

bool Terminal::acceptsInput(const core::GameState& game) const {
    return enabled_ && flash_ <= 0 && !game.testDone() && shownTask_ == game.currentTask();
}

void Terminal::update(float dt, const core::GameState& game, const Settings& settings, bool enabled,
                      bool active) {
    enabled_ = enabled;
    if (flash_ > 0) flash_ -= dt;
    if (anomalyFlash_ > 0) anomalyFlash_ -= dt;
    if (voiceTimer_ > 0) voiceTimer_ -= dt;

    // Сменилось задание — начинаем печать нового экрана.
    if (flash_ <= 0 && shownTask_ != game.currentTask()) {
        shownTask_ = game.currentTask();
        typed_ = 0;
        total_ = 1 << 20;
        selected_ = -1;
        input_ = 0;
        memoryReveal_ = 0;
        voiceTimer_ = 0;
    }
    if (enabled && active && memoryReveal_ > 0) memoryReveal_ = std::max(0.0f, memoryReveal_ - dt);

    if (!enabled || !active || flash_ > 0 || typingDone()) return;
    if (!settings.typewriter) {
        typed_ = static_cast<float>(total_);
        return;
    }
    typed_ += kCharsPerSecond * dt;

}

void Terminal::moveCursor(float dx, float dy) {
    cursorX_ = std::clamp(cursorX_ + dx, 8.0f, kWidth - 8.0f);
    cursorY_ = std::clamp(cursorY_ + dy, 8.0f, kHeight - 8.0f);
}

void Terminal::pressNumber(int slot, const core::GameState& game, audio::Audio& sound) {
    if (!acceptsInput(game) || !typingDone() || slot < 0 || slot > 3) return;
    const auto kind = game.task(shownTask_).kind;
    if (kind == core::TaskKind::Routing) {
        input_ ^= 1 << slot;
    } else if (slot == 3) {
        return;
    } else if (interactive(kind)) {
        if (input_ >= 100 || memoryReveal_ > 0) return;
        input_ = input_ * 10 + slot + 1;
    } else {
        if (selected_ == slot) return;
        selected_ = slot;
    }
    sound.play(audio::UiSelect, core::methodOf(kind) == core::Method::Interview ? 0.23f : 0.6f);
}

void Terminal::pressEnter(core::GameState& game, audio::Audio& sound) {
    if (!enabled_ || flash_ > 0) return;
    if (!typingDone()) {
        typed_ = static_cast<float>(total_);
        return;
    }
    if (!acceptsInput(game)) return;
    const auto kind = game.task(shownTask_).kind;
    bool confirmed = false;
    if (interactive(kind)) {
        if (kind == core::TaskKind::Memory && memoryReveal_ > 0) {
            memoryReveal_ = 0;
            return;
        }
        if (kind == core::TaskKind::Routing ? input_ != 0 : input_ >= 100)
            confirmed = game.confirmInteraction(shownTask_, input_);
    } else if (selected_ >= 0) {
        confirmed = game.confirmAnswer(shownTask_, selected_);
    }
    if (confirmed) {
        if (core::methodOf(kind) != core::Method::Interview) sound.play(audio::UiConfirm, 0.7f);
        flash_ = 0.7f;
        confirmEvent_ = true;
        selected_ = -1;
    }
}

void Terminal::click(const core::GameState& game, audio::Audio& sound) {
    if (!acceptsInput(game) || !typingDone()) return;
    if (replayVisible_ && cursorX_ >= replayBox_[0] && cursorX_ <= replayBox_[0] + replayBox_[2] &&
        cursorY_ >= replayBox_[1] && cursorY_ <= replayBox_[1] + replayBox_[3]) {
        pressReplay(game, sound);
        return;
    }
    if (interactive(game.task(shownTask_).kind)) {
        if (cursorY_ < kActionTop || cursorY_ > kActionTop + 52) return;
        for (int i = 0; i < 4; ++i)
            if (cursorX_ >= actionLeft(i) && cursorX_ <= actionLeft(i) + 205) {
                pressNumber(i, game, sound);
                return;
            }
        return;
    }
    for (int i = 0; i < 3; ++i)
        if (cursorY_ >= optionY_[i] && cursorY_ <= optionY_[i] + optionH_) {
            pressNumber(i, game, sound);
            return;
        }
}

void Terminal::pressReplay(const core::GameState& game, audio::Audio& sound) {
    if (!acceptsInput(game) || !typingDone()) return;
    const core::Task& task = game.task(shownTask_);
    if (task.kind == core::TaskKind::Memory && input_ == 0) {
        memoryReveal_ = 4.0f;
        sound.play(audio::UiSelect, 0.5f);
    } else if (task.kind == core::TaskKind::Sector) {
        static constexpr audio::Sound sectorSounds[] = {
            audio::SectorSpeech, audio::RadioCarrier, audio::Knock, audio::ReaderBeep, audio::Exhale, audio::DoorClose
        };
        sound.play(sectorSounds[task.recording], 0.8f);
        voiceTimer_ = kVoiceSeconds;
    } else if (task.kind == core::TaskKind::Vitals) {
        sound.play(audio::Flatline, 0.8f);
        voiceTimer_ = kFlatlineSeconds;
    }
}

bool Terminal::takeConfirmEvent() {
    const bool e = confirmEvent_;
    confirmEvent_ = false;
    return e;
}

void Terminal::draw(gfx::Renderer& r, const core::GameState& game, const Settings& settings,
                    float time, bool enabled, bool active) {
    r.crtBackground(time, settings.ripple);
    r.begin2D(kWidth, kHeight);
    replayVisible_ = false;

    // Заголовок виден всегда.
    char head[64];
    std::snprintf(head, sizeof(head), "ДЕНЬ %03d", game.day());
    r.text(colX(0), rowY(0), kScale, kDim, "КОМПЛЕКС-7 · СВЕРКА ЗАПИСЕЙ");
    r.text(colX(60 - font::length(head)), rowY(0), kScale, kDim, head);
    separator(r, 1);

    Printer p{r, static_cast<int>(typed_)};
    const int taskIndex = shownTask_;

    if (foreignNumber_ > 0) {
        // Чужой сеанс: другой пленный отвечает на вопросы.
        static const char* const orders[] = {"Подтвердите, что вы номер " , "Подтвердите отсутствие жалоб.",
                                             "Подтвердите, что вам не страшно."};
        static const char* const answers[] = {"ПОДТВЕРЖДАЮ", "ЖАЛОБ НЕТ", "НЕ СТРАШНО"};
        const int a = std::clamp(foreignAnswer_, 0, 2);
        std::string order = orders[a];
        if (a == 0) order += std::to_string(foreignNumber_) + ".";
        char num[32];
        std::snprintf(num, sizeof(num), "ВОПРОС %d/3", a + 1);
        r.text(colX(60 - font::length(num)), rowY(2), kScale, kDim, num);
        r.text(colX(0), rowY(2), kScale, kDim, "РАСПОРЯЖЕНИЕ:");
        r.text(colX(0), rowY(3), kScale, kBright, "> " + order);
        separator(r, 4);
        if (foreignAccepted_ > 0) {
            r.frame(kWidth * 0.5f - 200, rowY(9) - 16, 400, 64, 2, kBright);
            r.textCentered(kWidth * 0.5f, rowY(9), kScale, kBright, "ОТВЕТ ПРИНЯТ");
        } else {
            const std::string full = answers[a];
            const int n = std::clamp(foreignTyped_, 0, font::length(full));
            std::string shown;
            int count = 0;
            for (size_t i = 0; i < full.size() && count < n; ++count) { // по символам UTF-8
                size_t len = 1;
                const unsigned char c = static_cast<unsigned char>(full[i]);
                if (c >= 0xF0) len = 4;
                else if (c >= 0xE0) len = 3;
                else if (c >= 0xC0) len = 2;
                shown += full.substr(i, len);
                i += len;
            }
            r.text(colX(0), rowY(8), kScale, kDim, "ОТВЕТ:");
            r.text(colX(7), rowY(8), kScale, kBright, shown);
            if (std::fmod(time, 1.0f) < 0.5f) r.rect(colX(7 + n), rowY(8) + 4, 14, 26, kBright);
        }
        r.end2D();
        return;
    }

    if (!enabled) {
        // Терминал не ждёт игрока: дежурный экран.
        r.textCentered(kWidth * 0.5f, rowY(9), kScale, kDim, "ТЕРМИНАЛ ЗАБЛОКИРОВАН");
        r.textCentered(kWidth * 0.5f, rowY(11), kScale, kFaint, "Ожидайте вызова");
    } else if (flash_ > 0) {
        const bool interview = taskIndex >= 0 && taskIndex < game.taskCount() &&
                               core::methodOf(game.task(taskIndex).kind) == core::Method::Interview;
        if (interview) {
            r.textCentered(kWidth * 0.5f, rowY(9), kScale, kBright, "ЗАПИСЬ ПРИОБЩЕНА К ДЕЛУ");
            r.textCentered(kWidth * 0.5f, rowY(11), kScale, kDim, "ДОСТУП К ИСПРАВЛЕНИЯМ ЗАКРЫТ");
        } else {
            r.frame(kWidth * 0.5f - 200, rowY(9) - 16, 400, 64, 2, kBright);
            r.textCentered(kWidth * 0.5f, rowY(9), kScale, kBright, "ОТВЕТ ПРИНЯТ");
        }
    } else if (taskIndex >= game.taskCount() || taskIndex < 0) {
        if (anomalyFlash_ > 0 && std::fmod(time, 0.18f) < 0.11f) {
            r.textCentered(kWidth * 0.5f, rowY(10), kScale * 2, kBright, "НЕ УХОДИ");
            r.end2D();
            return;
        }
        p.put(0, 8, "Ответы приняты.", kBright);
        p.put(0, 10, "Ожидайте следующего вызова.", kBright);
        if (anomaly_ >= 1) p.put(0, 14, "Т-3 · температура корпуса 36,6", kDim);
        if (anomaly_ >= 2) p.put(0, 15, "Т-3 · пульс корпуса 112", kDim);
        total_ = p.count;
        if (typingDone() && std::fmod(time, 1.0f) < 0.5f) r.rect(colX(27), rowY(10) + 4, 14, 26, kBright);
        if (active) r.text(colX(0), rowY(22), kScale, kFaint, "[Esc] отойти от терминала");
    } else {
        const core::Task& t = game.task(taskIndex);
        char num[32];
        std::snprintf(num, sizeof(num), "ЗАДАНИЕ %d/%d", taskIndex + 1, game.taskCount());
        r.text(colX(60 - font::length(num)), rowY(2), kScale, kDim, num);

        // Приказ виден над материалами до подтверждения ответа.
        const bool interview = core::methodOf(t.kind) == core::Method::Interview;
        p.put(0, 2, interview ? "ОПРОС ПЛЕННОГО № " + std::to_string(game.prisonerNumber()) : "РАСПОРЯЖЕНИЕ:", kDim);
        p.put(0, 3, "> " + t.order, kBright);
        separator(r, 4);

        auto replayButton = [&](int col, int row, const std::string& label) {
            if (p.open()) {
                replayBox_[0] = colX(col) - 10;
                replayBox_[1] = rowY(row) - 4;
                replayBox_[2] = font::length(label) * 16 + 20;
                replayBox_[3] = 40;
                replayVisible_ = true;
                const bool hover = active && cursorX_ >= replayBox_[0] && cursorX_ <= replayBox_[0] + replayBox_[2] &&
                                   cursorY_ >= replayBox_[1] && cursorY_ <= replayBox_[1] + replayBox_[3];
                r.frame(replayBox_[0], replayBox_[1], replayBox_[2], replayBox_[3], 2, hover ? kBright : kDim);
            }
            p.put(col, row, label, voiceTimer_ > 0 ? kBright : kDim);
        };
        if (t.scenario >= 0) {
            static const char* const familyNames[] = {
                "КАРТОЧКИ ДОПУСКА", "АНАЛОГОВЫЙ ПРИБОР", "ПУСТОЙ СЕКТОР", "ВЕДОМОСТЬ ПАЙКОВ",
                "КАМЕРА НАБЛЮДЕНИЯ", "ДАТЧИК ПУЛЬСА", "ЗАПИСКА", "ПАМЯТЬ",
                "МАРШРУТИЗАЦИЯ ПИТАНИЯ", "СОРТИРОВКА",
                "САМООТЧЁТ", "СВИДЕТЕЛЬСТВО", "ОПРОС О ПОВЕДЕНИИ"
            };
            p.put(0, 5, familyNames[static_cast<int>(t.kind)], kDim);
            for (int i = 0; i < 4; ++i) {
                if (i == 0 && t.kind == core::TaskKind::Memory) {
                    r.text(colX(0), rowY(7), kScale, kBright,
                           memoryReveal_ > 0 ? t.materials[0] : "— — —");
                } else {
                    p.put(0, 7 + i, t.materials[i], kBright);
                }
            }
            if (p.open() || typingDone()) drawScenarioEvidence(r, t);
            if (t.kind == core::TaskKind::Sector || (t.kind == core::TaskKind::Vitals && t.scenario == 0))
                replayButton(0, 13, "[R] ПРОСЛУШАТЬ ЗАПИСЬ");
            if (t.kind == core::TaskKind::Memory)
                replayButton(0, 13, "[R] ПОКАЗАТЬ НА 4 СЕКУНДЫ");
        } else if (t.kind == core::TaskKind::Cards) {
            drawCards(r, p, t);
        } else if (t.kind == core::TaskKind::Gauge) {
            drawGauge(r, p, t);
        } else if (t.kind == core::TaskKind::Rations) {
            drawRations(r, p, t);
        } else if (t.kind == core::TaskKind::Headcount) {
            drawPhoto(r, p, t);
        } else if (t.kind == core::TaskKind::Vitals) {
            const float progress = voiceTimer_ > 0 ? 1.0f - voiceTimer_ / kFlatlineSeconds : -1.0f;
            drawVitals(r, p, t, progress);
            replayButton(38, 14, "[R] ЗВУК ДАТЧИКА");
        } else if (t.kind == core::TaskKind::Note) {
            drawNote(r, p, t);
        } else {
            p.put(0, 5, "СЕКТОР " + t.sectorCode, kBright);
            p.put(22, 5, "СТАТУС: ПУСТ", kBright);
            p.put(0, 7, "ЖУРНАЛ ДВЕРЕЙ    " + t.sectorDoorTime + "  дверь открыта", kDim);
            p.put(0, 8, "ЗАПИСЬ ИЗ СЕКТОРА " + t.sectorRecTime + "  длительность 00:02", kDim);
            if (p.open()) {
                // Осциллограмма записи. Высота столбиков — псевдослучайная, но
                // «слоги» читаются: это речь, а не ровный шум.
                const float x0 = 64, y0 = 384;
                r.frame(48, 316, 688, 136, 2, kFaint);
                const float progress = voiceTimer_ > 0 ? 1.0f - voiceTimer_ / kVoiceSeconds : -1.0f;
                for (int i = 0; i < 82; ++i) {
                    const float u = i / 82.0f;
                    const float syllable = std::fabs(std::sin(u * kPi * 7.0f));
                    const float jitter = 0.55f + 0.45f * std::sin(i * 12.9898f) * std::sin(i * 4.1f);
                    const float h = 6 + 52 * syllable * std::fabs(jitter);
                    const bool played = progress >= 0 && u <= progress;
                    r.rect(x0 + i * 8, y0 - h, 5, h * 2, played ? kBright : kDim);
                }
            }
            p.put(0, 14, "«Разборчивый голос»", kBright);
            if (p.open()) {
                replayBox_[0] = colX(25) - 10;
                replayBox_[1] = rowY(14) - 4;
                replayBox_[2] = 18 * 16 + 20;
                replayBox_[3] = 40;
                replayVisible_ = true;
                const bool hover = active && cursorX_ >= replayBox_[0] &&
                                   cursorX_ <= replayBox_[0] + replayBox_[2] &&
                                   cursorY_ >= replayBox_[1] && cursorY_ <= replayBox_[1] + replayBox_[3];
                r.frame(replayBox_[0], replayBox_[1], replayBox_[2], replayBox_[3], 2, hover ? kBright : kDim);
            }
            p.put(25, 14, "[R] ПОВТОР ЗАПИСИ", voiceTimer_ > 0 ? kBright : kDim);
        }
        separator(r, 15);

        if (interactive(t.kind)) {
            if (p.open() || typingDone()) {
                const bool wiring = t.kind == core::TaskKind::Routing;
                if (wiring) {
                    float last = -1;
                    for (int i = 0; i < 4; ++i) {
                        if (!(input_ & (1 << i))) continue;
                        const float x = actionLeft(i) + 102.5f;
                        r.line(x, kActionTop - 17, x, kActionTop, 3, kBright);
                        if (last >= 0) r.line(last, kActionTop - 17, x, kActionTop - 17, 3, kBright);
                        last = x;
                    }
                }
                for (int i = 0; i < (wiring ? 4 : 3); ++i) {
                    const float x = actionLeft(i);
                    const bool selected = wiring && (input_ & (1 << i));
                    const bool hover = active && cursorX_ >= x && cursorX_ <= x + 205 &&
                                       cursorY_ >= kActionTop && cursorY_ <= kActionTop + 52;
                    if (selected) r.rect(x, kActionTop, 205, 52, kBright);
                    else r.frame(x, kActionTop, 205, 52, 2, hover ? kBright : kDim);
                    r.textCentered(x + 102.5f, kActionTop + 10, kScale, selected ? kInk : kBright, std::to_string(i + 1));
                }
                std::string value;
                if (wiring) {
                    for (int i = 0; i < 4; ++i)
                        if ((input_ & (1 << i)) != 0) value += (value.empty() ? "" : " — ") + std::to_string(i + 1);
                } else if (input_ > 0) {
                    for (char digit : std::to_string(input_)) {
                        value += digit;
                        value += ' ';
                    }
                }
                r.text(colX(0), rowY(19), kScale, kBright, "ВВОД: " + value);
            }
        } else {
            // Три варианта ответа. Выбранный отмечается сплошным фоном.
            optionH_ = 44;
            for (int i = 0; i < 3; ++i) {
                const int row = 16 + i * 2;
                optionY_[i] = rowY(row) - 6;
                const bool chosen = selected_ == i;
                const bool hover = active && typingDone() && cursorY_ >= optionY_[i] &&
                                   cursorY_ <= optionY_[i] + optionH_;
                if (chosen) r.rect(24, optionY_[i], 976, optionH_, kBright);
                else if (hover && p.open() == false) r.frame(24, optionY_[i], 976, optionH_, 2, kFaint);
                const std::string line = "[" + std::to_string(i + 1) + "] " + t.answers[i].text;
                p.put(0, row, line, chosen ? kInk : kBright);
            }
        }
        total_ = p.count;

        if (typingDone()) {
            r.text(colX(0), rowY(22), kScale, kFaint,
                   interactive(t.kind) ? "[Enter] отправить   [Backspace] сброс   [Esc] отойти"
                   : selected_ < 0 ? "[1][2][3] выбор   [Esc] отойти"
                                   : "[Enter] подтвердить   [1][2][3] выбор   [Esc] отойти");
        } else {
            r.text(colX(0), rowY(22), kScale, kFaint, "[Enter] показать текст целиком");
        }
    }

    // Курсор мыши — только когда игрок за монитором.
    if (active && enabled) {
        const float x = cursorX_, y = cursorY_;
        r.line(x, y, x, y + 20, 3, kBright);
        r.line(x, y, x + 14, y + 14, 3, kBright);
        r.line(x, y + 20, x + 6, y + 14, 3, kBright);
        r.line(x + 6, y + 14, x + 14, y + 14, 3, kBright);
    }
    r.end2D();
}

} // namespace game
