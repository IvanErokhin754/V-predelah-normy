// Сцены плохих концовок. Пленного не убивают — его «переводят».
//
// «Непригоден» (рейтинг 0–20): пленный становится терминалом помещения для
// тестов. Камера — за стеклом экрана, взгляд едва поворачивается; любая
// клавиша — только писк терминала. Другой пленный приходит на проверку и
// набирает ответы — каждое нажатие отдаётся толчком.
//
// «Угроза» (80–100): пленный становится конвоиром. Шаги — те самые, что он
// слышал каждый день; вместо слов из него выходят приказы; другой пленный
// его боится. Потом тело перестаёт слушаться и само ведёт по маршруту.
#include "game.h"

#include <algorithm>
#include <cmath>

#include "../engine/sdl_min.h"

namespace game {

namespace {

const char* const kPa = "ГРОМКАЯ СВЯЗЬ";
const char* const kRobot = "КОНВОИР";
const char* const kPrisoner = "ПЛЕННЫЙ";
const char* const kSpeaker = "ДИНАМИК";
const Vec3 kMonitorPos{12.5f, 0.95f, -14.5f};
const float kRobotEye = 1.80f;       // глаза конвоира выше человеческих
const float kRobotSpeed = 1.25f;
const Vec3 kTerminalStand{12.5f, 0, -13.12f}; // где стоит пленный у терминала

float approach(float v, float target, float rate, float dt) {
    return v + (target - v) * std::min(1.0f, rate * dt);
}

bool isActionKey(int sc) {
    switch (sc) {
        case SDL_SCANCODE_W: case SDL_SCANCODE_A: case SDL_SCANCODE_S: case SDL_SCANCODE_D:
        case SDL_SCANCODE_UP: case SDL_SCANCODE_DOWN: case SDL_SCANCODE_LEFT: case SDL_SCANCODE_RIGHT:
        case SDL_SCANCODE_E: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER:
        case SDL_SCANCODE_1: case SDL_SCANCODE_2: case SDL_SCANCODE_3: case SDL_SCANCODE_R:
            return true;
        default: return false;
    }
}

} // namespace

// ------------------------------------------------------------ темнота

// После закрытой двери — несколько секунд темноты, в которой слышно, что
// с пленным делают. Смерти не будет: в конце — сигнал загрузки.
void Game::updateTransfer() {
    const float t = phaseTime_;
    struct Cue {
        float at;
        int sound;
        float gain;
    };
    static const Cue cues[] = {
        {0.6f, audio::Thump, 0.58f}, {2.0f, audio::Drill, 0.52f},
        {4.9f, audio::Exhale, 0.45f}, {6.1f, audio::Flatline, 0.48f},
    };
    const int count = static_cast<int>(sizeof(cues) / sizeof(cues[0]));
    while (phaseStep_ < count && t > cues[phaseStep_].at) {
        audio_.play(static_cast<audio::Sound>(cues[phaseStep_].sound), cues[phaseStep_].gain);
        ++phaseStep_;
    }
    if (phaseStep_ == count && t > 9.0f) {
        audio_.cutAll(); // тон обрывается: тишина
        phaseStep_ = count + 1;
    }
    if (phaseStep_ == count + 1 && t > 10.6f) {
        audio_.play(audio::UiConfirm, 0.8f); // сигнал включения
        audio_.play(audio::Static, 0.35f);
        startAfter(state_.morning() == core::Morning::BadLow);
    }
}

void Game::startAfter(bool low) {
    enterPhase(low ? Phase::AfterLow : Phase::AfterHigh);
    silent_ = false;
    clearLines();
    fade_ = 1;
    fadeTarget_ = 0;
    fadeSpeed_ = 0.33f;
    glitch_ = 1.0f;
    dayCard_ = 0;
    for (Door& d : level_.doors) d.open = d.target = 0;
    afterNumber_ = 1000 + (state_.prisonerNumber() * 7 + 2213) % 8999;
    presses_ = 0;
    servoCooldown_ = 0;
    noticed_ = false;
    noticeTime_ = -1;
    keystrokes_ = 0;
    keyTimer_ = 0;
    afterDim_ = 1;
    afterMark_ = 0;
    spoke_ = false;
    speech_ = 0;
    autopilot_ = false;
    autoPath_.clear();
    autoNext_ = 0;
    selfStep_ = 0;
    glowBoost_ = 0;
    recoiled_ = false;
    trail_.clear();
    prisonerPath_.clear();
    prisonerNext_ = 0;
    shake_ = 0;
    monitorMode_ = false;
    monitorBlend_ = 0;
    terminal_.setAnomaly(0, 0);

    if (low) {
        // Камера — в корпусе монитора, смотрит в помещение.
        eyeOverride_ = true;
        eyePos_ = spot::kMonitorEye;
        playerPos_ = {spot::kMonitorEye.x, 0, spot::kMonitorEye.z};
        centerYaw_ = kPi;
        centerPitch_ = 0.28f;
        yaw_ = lookYaw_ = centerYaw_;
        pitch_ = lookPitch_ = centerPitch_;
        escortMode_ = EscortMode::Normal;
        escort_ = Escort{};
        escort_.pos = {12.5f, 0, -5.6f}; // за шлюзом, пока закрыто
        escort_.yaw = kPi;
        prisonerVisible_ = false;
        prisonerPos_ = {12.5f, 0, -4.4f};
    } else {
        // Камера — в голове конвоира у двери камеры.
        eyeOverride_ = true;
        playerPos_ = spot::kEscortAtCell;
        eyePos_ = playerPos_ + Vec3{0, kRobotEye, 0};
        yaw_ = lookYaw_ = -2.47f; // на дверь камеры
        pitch_ = lookPitch_ = -0.06f;
        escortMode_ = EscortMode::Normal;
        escort_ = Escort{};
        escort_.pos = playerPos_;
        prisonerVisible_ = true;
        prisonerPos_ = {6.5f, 0, 12.1f};
        prisonerYaw_ = 0;
        prisonerBow_ = bowTarget_ = 0.15f;
        prisonerLean_ = leanTarget_ = 0;
    }
}

bool Game::movePrisoner(float dt, float speed) {
    if (prisonerNext_ >= prisonerPath_.size()) return true;
    Vec3 d = prisonerPath_[prisonerNext_] - prisonerPos_;
    d.y = 0;
    const float dist = length(d);
    const float step = speed * dt;
    if (dist <= step) {
        prisonerPos_ = prisonerPath_[prisonerNext_];
        ++prisonerNext_;
    } else {
        prisonerPos_ += d * (step / dist);
        prisonerYaw_ = std::atan2(d.x, -d.z);
    }
    return prisonerNext_ >= prisonerPath_.size();
}

// --------------------------------------------- «непригоден»: терминал

// Одно нажатие клавиши пленным у терминала — толчок для того, кто внутри.
void Game::keystroke(bool hard) {
    if (hard) audio_.play(audio::Thump, 0.55f);
    else audio_.playAt(audio::KeyTick, kMonitorPos, 0.46f);
    shake_ = std::max(shake_, hard ? 0.4f : 0.22f);
    glitch_ = std::max(glitch_, hard ? 0.35f : 0.16f);
    prisonerLean_ = std::min(1.0f, prisonerLean_ + 0.08f);
    ++keystrokes_;
}

void Game::updateAfterLow(float dt) {
    const float t = phaseTime_;
    // Взгляд: тяжёлый, с запаздыванием, в узком окне.
    yaw_ = approach(yaw_, lookYaw_, 1.6f, dt);
    pitch_ = approach(pitch_, lookPitch_, 1.6f, dt);
    // Ответы пленного: по шесть-семь знаков, затем «ответ принят».
    static const int kAnswerLen[3] = {11, 9, 10};
    const int answer = std::min(2, keystrokes_ <= 11 ? 0 : (keystrokes_ <= 20 ? 1 : 2));
    int typedInAnswer = keystrokes_ - (answer == 0 ? 0 : (answer == 1 ? 11 : 20));
    if (phaseStep_ >= 2 && phaseStep_ <= 3) terminal_.setForeign(afterNumber_, typedInAnswer, answer, 0);

    switch (phaseStep_) {
        case 0:
            if (t > 4.0f) {
                // Шлюз открывается: конвоир ведёт другого пленного.
                setDoor(DoorGate, true);
                setEscortPath({spot::kTestNeck, {12.5f, 0, -10.4f}, spot::kEscortPost}, false);
                prisonerVisible_ = true;
                prisonerPath_ = {{12.5f, 0, -8.6f}, {12.5f, 0, -10.4f}, kTerminalStand};
                prisonerNext_ = 0;
                bowTarget_ = 0.6f;
                phaseStep_ = 1;
            }
            break;
        case 1:
            if (level_.doors[DoorGate].open > 0.6f && movePrisoner(dt, 1.0f)) {
                prisonerYaw_ = 0; // к экрану — лицом к тому, кто внутри
                bowTarget_ = 0.45f;
                say(kRobot, "Займите место у терминала.", 3.0f, audio::PaVoice);
                terminal_.setForeign(afterNumber_, 0, 0, 0);
                keyTimer_ = 3.2f;
                afterMark_ = t;
                phaseStep_ = 2;
            }
            break;
        case 2: {
            // Если тот, кто внутри, подал сигнал, — пленный замирает и прислушивается.
            if (!noticed_ && presses_ > 0 && t - afterMark_ > 1.0f) {
                noticed_ = true;
                noticeTime_ = t;
                say(kPrisoner, "...Тут кто-то есть?", 2.6f, audio::Voice);
                bowTarget_ = 0.05f;
                leanTarget_ = 0.85f; // наклоняется к самому экрану
            }
            if (noticed_ && noticeTime_ > 0) {
                const float since = t - noticeTime_;
                if (since > 4.4f && since - dt <= 4.4f)
                    say(kRobot, "Продолжайте.", 2.0f, audio::PaVoice);
                if (since > 5.6f) {
                    bowTarget_ = 0.45f;
                    leanTarget_ = 0.0f;
                    noticeTime_ = -1; // дальше печатает — и сильнее
                }
                break;
            }
            keyTimer_ -= dt;
            if (keyTimer_ <= 0) {
                static const float gaps[] = {0.55f, 0.3f, 0.8f, 0.25f, 0.35f, 1.2f, 0.4f, 0.3f, 0.7f, 0.28f, 0.5f};
                keystroke(noticed_ || keystrokes_ % 5 == 3);
                keyTimer_ = gaps[keystrokes_ % 11];
                const bool endOfAnswer = keystrokes_ == 11 || keystrokes_ == 20 || keystrokes_ == 30;
                if (endOfAnswer) {
                    audio_.playAt(audio::UiConfirm, kMonitorPos, 1.4f, 0.0f);
                    terminal_.setForeign(afterNumber_, kAnswerLen[answer], answer, 1.0f);
                    keyTimer_ = 1.8f;
                    phaseStep_ = keystrokes_ == 30 ? 4 : 3;
                    afterMark_ = t;
                }
            }
            break;
        }
        case 3:
            terminal_.setForeign(afterNumber_, kAnswerLen[answer], std::max(0, answer - 1), 1.0f);
            if (t - afterMark_ > 1.4f) phaseStep_ = 2;
            break;
        case 4:
            terminal_.setForeign(afterNumber_, 10, 2, 1.0f);
            if (t - afterMark_ > 1.6f && lines_.empty()) {
                say(kSpeaker, "Задания дня приняты. Возвращайтесь в камеру.", 3.8f, audio::PaChime);
                phaseStep_ = 5;
                afterMark_ = t;
            }
            break;
        case 5:
            if (t - afterMark_ > 3.0f) {
                terminal_.setForeign(0, 0, 0, 0);
                setEscortPath({{12.5f, 0, -10.4f}, spot::kTestNeck, {12.5f, 0, -5.6f}}, false);
                prisonerPath_ = {{12.5f, 0, -10.4f}, {12.5f, 0, -8.6f}, {12.5f, 0, -4.4f}};
                prisonerNext_ = 0;
                bowTarget_ = 0.7f;
                leanTarget_ = 0;
                phaseStep_ = 6;
            }
            break;
        case 6:
            if (movePrisoner(dt, 1.0f) && escort_.next >= escort_.path.size()) {
                setDoor(DoorGate, false);
                phaseStep_ = 7;
                afterMark_ = t;
            }
            break;
        case 7: {
            // Один. Свет гаснет, остаётся экран.
            const float since = t - afterMark_;
            if (since > 2.0f) afterDim_ = approach(afterDim_, 0.1f, 0.9f, dt);
            if (since > 2.0f && since - dt <= 2.0f) audio_.playAt(audio::PowerDown, {12.5f, 2.6f, -12.0f}, 1.2f, 0.0f);
            if (since > 6.0f && since - dt <= 6.0f) say(kPa, "Терминал 3 исправен.", 3.0f, audio::PaChime);
            if (since > 13.0f && fadeTarget_ < 1.0f) {
                fadeTarget_ = 1.0f;
                fadeSpeed_ = 0.35f;
            }
            if (since > 16.5f) finishRun(Ending::BadLow);
            break;
        }
        default: break;
    }
    prisonerBow_ = approach(prisonerBow_, bowTarget_, 2.0f, dt);
    prisonerLean_ = approach(prisonerLean_, leanTarget_, noticed_ ? 1.4f : 3.0f, dt);
}

// ------------------------------------------------- «угроза»: конвоир

void Game::updateAfterHigh(float dt) {
    const float t = phaseTime_;
    const std::string other = std::to_string(afterNumber_);
    servoCooldown_ = std::max(0.0f, servoCooldown_ - dt);
    glowBoost_ = std::max(0.0f, glowBoost_ - dt * 0.4f);

    // --- движение тела ---
    Vec3 forward{std::sin(yaw_), 0, -std::cos(yaw_)};
    const Vec3 right{std::cos(yaw_), 0, std::sin(yaw_)};
    Vec3 move{0, 0, 0};
    if (autopilot_) {
        // Тело идёт само. Взгляд — по ходу, чуть в сторону можно.
        if (autoNext_ < autoPath_.size()) {
            Vec3 d = autoPath_[autoNext_] - playerPos_;
            d.y = 0;
            const float dist = length(d);
            if (dist < 0.05f) {
                ++autoNext_;
            } else {
                move = d * (1.0f / dist);
                const float want = std::atan2(d.x, -d.z);
                centerYaw_ += std::clamp(angleDiff(want, centerYaw_), -1.6f * dt, 1.6f * dt);
                if (dist < kRobotSpeed * dt) // последний шаг — ровно в точку
                    move = d * (1.0f / (std::max(dt, 1e-4f) * kRobotSpeed));
            }
        }
        lookYaw_ = centerYaw_ + std::clamp(angleDiff(lookYaw_, centerYaw_), -0.3f, 0.3f);
    } else {
        Vec3 wish{0, 0, 0};
        if (keys_[SDL_SCANCODE_W] || keys_[SDL_SCANCODE_UP]) wish += forward;
        if (keys_[SDL_SCANCODE_S] || keys_[SDL_SCANCODE_DOWN]) wish += forward * -0.6f;
        if (keys_[SDL_SCANCODE_D]) wish += right * 0.7f;
        if (keys_[SDL_SCANCODE_A]) wish += right * -0.7f;
        if (length(wish) > 0.01f) move = wish * (1.0f / std::max(1.0f, length(wish)));
    }
    // Голова поворачивается тяжело — с приводом.
    yaw_ += std::clamp(angleDiff(lookYaw_, yaw_), -1.7f * dt, 1.7f * dt);
    pitch_ = approach(pitch_, lookPitch_, 4.0f, dt);

    bool moving = false;
    if (length(move) > 0.01f) {
        const float oldX = playerPos_.x, oldZ = playerPos_.z;
        level_.moveWithCollision(&playerPos_.x, &playerPos_.z, move.x * kRobotSpeed * dt,
                                 move.z * kRobotSpeed * dt, 0.3f);
        // Конвой в камеры не заходит.
        if (playerPos_.z > 10.05f && playerPos_.x > 4.8f && playerPos_.x < 8.2f) {
            playerPos_.x = oldX;
            playerPos_.z = oldZ;
        }
        // и сквозь пленного не проходит
        Vec3 gap = playerPos_ - prisonerPos_;
        gap.y = 0;
        if (prisonerVisible_ && length(gap) < 0.7f) {
            playerPos_.x = oldX;
            playerPos_.z = oldZ;
        }
        moving = std::hypot(playerPos_.x - oldX, playerPos_.z - oldZ) > 0.0005f;
    }
    if (moving) {
        selfStep_ -= dt;
        if (selfStep_ <= 0) {
            audio_.play(audio::StepRobot, 0.39f); // те самые шаги
            selfStep_ = 0.42f;
        }
        bobPhase_ += dt * 8.0f;
        if (trail_.empty() || length(trail_.back() - playerPos_) > 0.25f) trail_.push_back(playerPos_);
        if (trail_.size() > 200) trail_.pop_front();
    }
    const float bob = moving ? 0.018f * std::fabs(std::sin(bobPhase_)) : 0.0f;
    eyePos_ = playerPos_ + Vec3{0, kRobotEye + bob, 0};
    escort_.pos = playerPos_; // приказы звучат отсюда
    forward = {std::sin(yaw_), 0, -std::cos(yaw_)};
    level_.placeRobot(playerPos_ - forward * 0.26f, yaw_, bob, 1.35f + glowBoost_, 1.0f + 0.2f * std::min(glowBoost_, 1.0f));

    // --- пленный ---
    Vec3 toMe = playerPos_ - prisonerPos_;
    toMe.y = 0;
    const float distMe = length(toMe);
    if (phaseStep_ >= 4 && prisonerNext_ >= prisonerPath_.size() && phaseStep_ < 7) {
        if (distMe < 1.2f) {
            // Конвоир подошёл вплотную — пленный пятится.
            const Vec3 away = toMe * (-1.0f / std::max(distMe, 0.01f));
            level_.moveWithCollision(&prisonerPos_.x, &prisonerPos_.z, away.x * 1.6f * dt, away.z * 1.6f * dt, 0.25f);
            prisonerYaw_ = std::atan2(toMe.x, -toMe.z);
            bowTarget_ = 0.0f; // смотрит на него
            if (!recoiled_ && lines_.empty()) {
                say(kPrisoner, "Иду. Иду...", 1.8f, audio::Voice);
                recoiled_ = true;
            }
        } else if (distMe > 1.7f && !trail_.empty()) {
            // Идёт следом по его следам, держит дистанцию.
            while (trail_.size() > 1 && length(trail_.front() - prisonerPos_) < 0.3f) trail_.pop_front();
            Vec3 d = trail_.front() - prisonerPos_;
            d.y = 0;
            const float dl = length(d);
            if (dl > 0.05f) {
                const float sp = std::min(1.3f, dl / std::max(dt, 1e-4f));
                prisonerPos_ += d * (sp * dt / dl);
                prisonerYaw_ = std::atan2(d.x, -d.z);
            }
            bowTarget_ = 0.65f;
        } else {
            bowTarget_ = 0.55f;
        }
    }

    // --- сюжет ---
    switch (phaseStep_) {
        case 0:
            if (t > 3.0f) {
                say(kPa, "Номер " + other + ". Подъём. К двери.", 3.0f, audio::PaChime);
                phaseStep_ = 1;
            }
            break;
        case 1:
            if (t > 6.6f) {
                playWorld(audio::LockClick, {6.5f, 1.2f, 10.5f}, 0.65f);
                setDoor(DoorCell, true);
                afterMark_ = t;
                phaseStep_ = 2;
            }
            break;
        case 2:
            // Не заговорил сам — заговорит тело.
            if (!spoke_ && t - afterMark_ > 9.0f && lines_.empty()) {
                audio_.play(audio::Servo, 0.4f);
                say(kRobot, "Номер " + other + ". На проверку.", 2.8f, audio::PaVoice);
                spoke_ = true;
            }
            if (spoke_ && level_.doors[DoorCell].open > 0.9f && lines_.empty()) {
                prisonerPath_ = {{6.5f, 0, 11.0f}, {6.5f, 0, 9.4f}};
                prisonerNext_ = 0;
                bowTarget_ = 0.6f;
                phaseStep_ = 3;
            }
            break;
        case 3:
            if (movePrisoner(dt, 0.9f)) {
                trail_.clear();
                trail_.push_back(playerPos_);
                afterMark_ = t;
                phaseStep_ = 4;
            }
            break;
        case 4:
            // Несколько секунд он ещё ходит сам. Потом — маршрут.
            if (t - afterMark_ > 6.0f || t > 40.0f) {
                autopilot_ = true;
                autoPath_.clear();
                if (playerPos_.x < 11.0f) autoPath_.push_back({playerPos_.x, 0, 9.0f});
                autoPath_.push_back(spot::kFork);
                autoPath_.push_back({12.5f, 0, 7.75f});
                autoNext_ = 0;
                centerYaw_ = yaw_;
                audio_.play(audio::Servo, 0.7f);
                glitch_ = std::max(glitch_, 0.3f);
                phaseStep_ = 5;
            }
            break;
        case 5: {
            Vec3 d = level_.doors[DoorGallery].base - playerPos_;
            d.y = 0;
            if (length(d) < 2.4f) setDoor(DoorGallery, true);
            if (autoNext_ >= autoPath_.size()) {
                // Дошёл. Поворачивается к тому, кого привёл.
                afterMark_ = t;
                phaseStep_ = 6;
            }
            break;
        }
        case 6: {
            const float since = t - afterMark_;
            const float want = std::atan2(prisonerPos_.x - playerPos_.x, -(prisonerPos_.z - playerPos_.z));
            centerYaw_ += std::clamp(angleDiff(want, centerYaw_), -1.4f * dt, 1.4f * dt);
            lookPitch_ = approach(lookPitch_, -0.12f, 1.0f, dt);
            if (since > 1.4f && since - dt <= 1.4f) {
                glowBoost_ = 2.6f; // глаз разгорается — у пленного на лице красный свет
                audio_.play(audio::Servo, 0.5f);
            }
            if (since > 3.0f && since - dt <= 3.0f)
                say(kPa, "Номер " + other + " доставлен. Конвоир номер " + std::to_string(state_.prisonerNumber()) +
                             ": нарушений нет.", 4.6f, audio::PaChime);
            if (since > 9.5f) {
                phaseStep_ = 7;
                afterMark_ = t;
                fadeTarget_ = 1.0f;
                fadeSpeed_ = 0.35f;
            }
            break;
        }
        case 7:
            if (t - afterMark_ > 3.4f) finishRun(Ending::BadHigh);
            break;
        default: break;
    }
    prisonerBow_ = approach(prisonerBow_, bowTarget_, 2.0f, dt);
    prisonerLean_ = approach(prisonerLean_, leanTarget_, 2.0f, dt);
}

// ------------------------------------------------------------ ввод

void Game::afterKey(int sc) {
    if (!isActionKey(sc)) return;
    ++presses_;
    if (phase_ == Phase::AfterLow) {
        // Вместо шага или слова — писк терминала. Его слышно в помещении.
        audio_.playAt(audio::UiSelect, kMonitorPos, 1.6f, 0.0f);
        glitch_ = std::max(glitch_, 0.12f);
        if (noticed_ && noticeTime_ > 0 && phaseTime_ - noticeTime_ > 0.8f) {
            // Второй сигнал — пленный отшатывается от экрана.
            leanTarget_ = -0.4f;
            bowTarget_ = 0.0f;
        }
        return;
    }
    // Конвоир. Попытка что-то сказать — выходит приказ.
    const bool speak = sc == SDL_SCANCODE_E || sc == SDL_SCANCODE_SPACE || sc == SDL_SCANCODE_RETURN ||
                       sc == SDL_SCANCODE_KP_ENTER;
    if (speak && lines_.empty() && phaseStep_ >= 1) {
        static const char* const orders[] = {"Следуйте за конвоиром.", "Не отставайте.", "На проверку.",
                                             "Соблюдайте дистанцию."};
        std::string text = orders[speech_ % 4];
        if (speech_ == 0) text = "Номер " + std::to_string(afterNumber_) + ". " + text;
        say(kRobot, text, 2.4f, audio::PaVoice);
        ++speech_;
        spoke_ = true;
    } else if (autopilot_ && servoCooldown_ <= 0) {
        // Тело не слушается: привод только натужно воет.
        audio_.play(audio::Servo, 0.45f);
        shake_ = std::max(shake_, 0.15f);
        servoCooldown_ = 0.8f;
    }
}

void Game::afterMouse(float dx, float dy) {
    const float k = 0.0022f * settings_.mouse;
    if (phase_ == Phase::AfterLow) {
        // Камера терминала: несколько градусов в стороны, с воем привода.
        lookYaw_ = centerYaw_ + std::clamp(angleDiff(lookYaw_ + dx * k * 0.35f, centerYaw_), -0.2f, 0.2f);
        lookPitch_ = std::clamp(lookPitch_ - dy * k * 0.35f, centerPitch_ - 0.16f, centerPitch_ + 0.2f);
    } else {
        lookYaw_ += dx * k;
        lookPitch_ = std::clamp(lookPitch_ - dy * k, -1.25f, 0.6f);
        if (autopilot_) lookYaw_ = centerYaw_ + std::clamp(angleDiff(lookYaw_, centerYaw_), -0.3f, 0.3f);
    }
}

// ------------------------------------------------------------ звук и картинка

void Game::drawAfterOverlay(int width, int height) {
    if (phase_ != Phase::AfterLow) return;
    const float w = static_cast<float>(width), h = static_cast<float>(height);
    // Изнутри экрана: зеркальный текст терминала поверх всего и тёмная рамка корпуса.
    renderer_.blit(screenTarget_.color, w, 0, -w, h, 0.13f, true);
    renderer_.begin2D(width, height);
    const float b = w * 0.035f;
    const gfx::Rgba frame{0.01f, 0.012f, 0.01f, 0.92f};
    renderer_.rect(0, 0, w, b, frame);
    renderer_.rect(0, h - b, w, b, frame);
    renderer_.rect(0, 0, b, h, frame);
    renderer_.rect(w - b, 0, b, h, frame);
    renderer_.rect(0, 0, w, h, gfx::Rgba{0.1f, 0.5f, 0.2f, 0.025f}); // зелёный отсвет экрана
    renderer_.end2D();
}

} // namespace game
