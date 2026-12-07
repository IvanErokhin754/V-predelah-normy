// Звуковые записи и сигналы сводятся в обратном вызове SDL.
#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>

#include "math3d.h"
#include "sdl_min.h"

namespace audio {

enum Sound {
    // зацикленные
    LampHum,    // гул лампы в камере
    MonitorHum, // гул монитора
    Wind,       // ветер снаружи (хорошая концовка)
    Vent,       // вентиляция шахты атриума
    Buzz,       // зуммер аварийных ламп Д-4
    kLoopCount,
    // разовые
    LockClick = kLoopCount, // щелчок замка
    DoorSlide,
    DoorClose,
    HeavyDoor,
    HeavyDoorClose,
    StepRobot,              // шаг конвоира
    StepRobotHeavy,         // тяжёлый шаг конвоира (плохая концовка)
    StepPlayer,
    Knock,      // двойной стук из пустого крыла
    Voice,      // человеческий голос в записи
    PaChime,    // сигнал громкой связи
    PaVoice,    // реплика конвоира
    Static,     // обрыв связи
    KeyTick,    // печать символа на терминале
    UiSelect,
    UiConfirm,
    Button,     // нажатие физической кнопки
    ReaderBeep, // считыватель пломб
    Alarm,      // предупреждение конвоира
    Screech,    // скример
    Lever,      // рубильник
    PowerDown,  // гул обесточенного сектора
    Flatline,   // датчик пульса: три удара и ровный тон
    Servo,      // привод: короткий вой мотора
    Exhale,     // выдох, кашель сквозь металл
    Thump,      // глухой удар по телу/корпусу
    Drill,      // сверло и шлифовка
    SectorSpeech,
    RadioCarrier,
    kSoundCount
};

class Audio {
public:
    bool init();
    void shutdown();

    void setMasterVolume(float v);
    void setSpeechVolume(float v) { speech_ = v; }
    void pause(bool paused);
    void loadVoices(const std::string& dir);
    void loadEffects(const std::string& dir);
    float speak(const std::string& text, const Vec3* source, float muffle);
    void stopSpeech();
    void setListener(const Vec3& pos, float yaw);

    // Разовый звук без позиции (интерфейс, громкая связь).
    void play(Sound s, float gain = 1.0f);
    // Разовый звук в точке сцены: громкость и панорама — по положению слушателя.
    // muffle 0..1 — звук за стеной: тише и глуше (фильтр низких частот).
    void playAt(Sound s, const Vec3& pos, float gain = 1.0f, float muffle = 0.0f);

    // Зацикленные звуки: вызывается каждый кадр, громкость плавно догоняет цель.
    void loop(Sound s, float gain);
    void loopAt(Sound s, const Vec3& pos, float gain, float muffle = 0.0f);

    // Фоновая музыка (эмбиент) из WAV-файла: PCM 8/16/24/32 бит или float,
    // моно или стерео, любая частота. Возвращает false, если файла нет или
    // формат не поддерживается; тогда игра идёт без музыки.
    // Слотов два: 0 — основной эмбиент, 1 — слой тревоги поверх него.
    bool loadMusic(const std::string& path, std::string* error = nullptr, int slot = 0);
    bool hasMusic(int slot = 0) const { return !music_[slot].empty(); }
    void setMusic(float gain, int slot = 0); // громкость плавно догоняет цель

    // Для отладки: каждый основной эффект — в отдельный WAV (dir/NN.wav).
    int dumpSounds(const std::string& dir) const;

    // «Звук обрывается»: мгновенная тишина.
    void cutAll();

private:
    static void SDLCALL callback(void* userdata, Uint8* stream, int len);
    void mix(Sint16* out, int frames);
    void spatial(const Vec3& pos, float gain, float* left, float* right) const;
    void oneShot(Sound s, float left, float right, float lowpass);

    struct Channel {
        const std::vector<float>* buf = nullptr;
        size_t pos = 0;
        float left = 0, right = 0;
        float lowpass = 1; // 1 — без фильтра; меньше — глуше
        float lp = 0;
    };
    struct Loop {
        size_t pos = 0;
        float left = 0, right = 0;             // текущая громкость
        float targetLeft = 0, targetRight = 0; // к чему стремимся
        float lowpass = 1, targetLowpass = 1;
        float lp = 0;
    };

    static const int kVoices = 24;
    std::unordered_map<std::string, std::vector<std::vector<float>>> dialogue_;
    std::vector<float> digits_[10];
    std::vector<float> dialogueBuffer_;
    Channel speechChannel_;
    float speech_ = 0.85f;
    SDL_AudioDeviceID device_ = 0;
    std::vector<float> buffers_[kSoundCount];
    static constexpr int kFootstepKinds = StepPlayer - StepRobot + 1;
    std::vector<std::vector<float>> footstepTakes_[kFootstepKinds];
    size_t nextFootstep_[kFootstepKinds]{};
    Channel voices_[kVoices];
    Loop loops_[kLoopCount];
    float master_ = 0.8f;
    static const int kMusicSlots = 2;
    std::vector<int16_t> music_[kMusicSlots]; // стерео, чередование L R, 44100 Гц
    size_t musicPos_[kMusicSlots] = {0, 0};
    float musicGain_[kMusicSlots] = {0, 0}, musicTarget_[kMusicSlots] = {0, 0};
    Vec3 listenerPos_;
    float listenerYaw_ = 0;
};

} // namespace audio
