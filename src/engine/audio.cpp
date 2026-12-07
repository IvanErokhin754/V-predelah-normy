#include "audio.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

namespace audio {

namespace {

const int kRate = 44100;
const float kTau = 6.2831853f;

struct Noise {
    uint32_t s;
    explicit Noise(uint32_t seed) : s(seed) {}
    float next() { // белый шум в [-1, 1]
        s = s * 1664525u + 1013904223u;
        return ((s >> 8) & 0xFFFF) / 32768.0f - 1.0f;
    }
};

std::vector<float> silence(float seconds) {
    return std::vector<float>(static_cast<size_t>(seconds * kRate), 0.0f);
}

float timeOf(size_t i) { return static_cast<float>(i) / kRate; }

// Делает шумовой буфер бесшовным: хвост плавно перетекает в начало.
void makeSeamless(std::vector<float>& b, size_t fade) {
    const size_t n = b.size() - fade;
    for (size_t i = 0; i < fade; ++i) {
        const float t = static_cast<float>(i) / fade;
        b[i] = b[i] * t + b[n + i] * (1 - t);
    }
    b.resize(n);
}

void addThump(std::vector<float>& b, float start, float freq, float decay, float amp) {
    const size_t i0 = static_cast<size_t>(start * kRate);
    for (size_t i = i0; i < b.size(); ++i) {
        const float t = timeOf(i - i0);
        const float env = std::exp(-t / decay);
        if (env < 0.001f) break;
        b[i] += amp * env * std::sin(kTau * freq * t * (1.0f + 0.4f * env));
    }
}

void addClick(std::vector<float>& b, float start, float decay, float amp, uint32_t seed) {
    Noise n(seed);
    const size_t i0 = static_cast<size_t>(start * kRate);
    for (size_t i = i0; i < b.size(); ++i) {
        const float env = std::exp(-timeOf(i - i0) / decay);
        if (env < 0.001f) break;
        b[i] += amp * env * n.next();
    }
}

void addRing(std::vector<float>& b, float start, float freq, float decay, float amp) {
    const size_t i0 = static_cast<size_t>(start * kRate);
    for (size_t i = i0; i < b.size(); ++i) {
        const float t = timeOf(i - i0);
        const float env = std::exp(-t / decay);
        if (env < 0.001f) break;
        b[i] += amp * env * std::sin(kTau * freq * t);
    }
}

std::vector<float> genLampHum() {
    auto b = silence(2.0f);
    Noise n(1);
    float crackle = 0;
    for (size_t i = 0; i < b.size(); ++i) {
        const float t = timeOf(i);
        const float base = std::sin(kTau * 100 * t);
        float v = 0.20f * base + 0.10f * std::sin(kTau * 200 * t) + 0.05f * std::sin(kTau * 300 * t);
        v += 0.10f * std::tanh(4.0f * base); // жужжание дросселя
        crackle = crackle * 0.9f + 0.1f * n.next();
        v += 0.05f * crackle * (0.5f + 0.5f * std::sin(kTau * 3.5f * t));
        b[i] = v;
    }
    return b;
}

std::vector<float> genMonitorHum() {
    auto b = silence(2.0f);
    for (size_t i = 0; i < b.size(); ++i) {
        const float t = timeOf(i);
        b[i] = 0.10f * std::sin(kTau * 50 * t) + 0.05f * std::sin(kTau * 150 * t) +
               0.030f * std::sin(kTau * 7800 * t) + 0.012f * std::sin(kTau * 11700 * t);
    }
    return b;
}

std::vector<float> genWind() {
    const size_t fade = kRate / 2;
    std::vector<float> b(static_cast<size_t>(6.0f * kRate) + fade);
    Noise n(3);
    float slow = 0.0f, air = 0.0f;
    for (size_t i = 0; i < b.size(); ++i) {
        const float t = timeOf(i);
        air += 0.07f * (n.next() - air);
        slow += 0.012f * (air - slow);
        const float gust = 0.65f + 0.22f * std::sin(kTau * 0.11f * t) +
                           0.13f * std::sin(kTau * 0.27f * t);
        b[i] = 0.38f * (air - slow * 0.90f) * gust;
    }
    makeSeamless(b, fade);
    return b;
}

std::vector<float> genKnock() {
    auto b = silence(1.0f);
    for (float start : {0.0f, 0.34f}) {
        addThump(b, start, 150, 0.045f, 1.0f);
        addRing(b, start, 247, 0.06f, 0.4f);
        addClick(b, start, 0.004f, 0.5f, 61);
    }
    return b;
}

std::vector<float> genBlip(float frequency, float seconds, float amplitude) {
    auto b = silence(seconds);
    for (size_t i = 0; i < b.size(); ++i) {
        const float t = timeOf(i);
        const float env = smooth01(t / 0.012f) * std::exp(-t / (seconds * 0.24f)) *
                          smooth01((seconds - t) / 0.024f);
        b[i] = amplitude * env * std::sin(kTau * frequency * t);
    }
    return b;
}

std::vector<float> genStatic() {
    auto b = silence(0.55f);
    Noise n(81);
    float low = 0.0f;
    for (size_t i = 0; i < b.size(); ++i) {
        const float t = timeOf(i);
        low += 0.13f * (n.next() - low);
        b[i] = low * 0.45f * smooth01(t / 0.03f) * std::exp(-t / 0.14f);
    }
    return b;
}

// Петля без щелчка на стыке: хвост плавно перетекает в начало.
void makeLoopable(std::vector<float>& b, float fadeSeconds) {
    const size_t fade = static_cast<size_t>(fadeSeconds * kRate);
    if (b.size() < fade * 2) return;
    const size_t n = b.size() - fade;
    for (size_t i = 0; i < fade; ++i) {
        const float k = static_cast<float>(i) / static_cast<float>(fade);
        b[i] = b[i] * k + b[n + i] * (1.0f - k);
    }
    b.resize(n);
}

// Вентиляция: низкий шум и гудение мотора.
std::vector<float> genVent() {
    auto b = silence(6.0f);
    Noise n(151);
    float lp1 = 0, lp2 = 0;
    for (size_t i = 0; i < b.size(); ++i) {
        const float t = timeOf(i);
        lp1 += 0.02f * (n.next() - lp1);
        lp2 += 0.08f * (lp1 - lp2);
        const float flutter = 1.0f + 0.25f * std::sin(kTau * 0.4f * t) * std::sin(kTau * 3.1f * t);
        b[i] = lp2 * 2.6f * flutter + 0.05f * std::sin(kTau * 47.0f * t) + 0.025f * std::sin(kTau * 94.0f * t);
    }
    makeLoopable(b, 0.5f);
    return b;
}

// Аварийные лампы: гудящий дроссель с редким треском.
std::vector<float> genBuzz() {
    auto b = silence(3.0f);
    Noise n(171);
    for (size_t i = 0; i < b.size(); ++i) {
        const float t = timeOf(i);
        float v = 0.10f * std::tanh(4.0f * std::sin(kTau * 100.0f * t)) + 0.03f * std::sin(kTau * 300.0f * t);
        if (std::fmod(t, 1.37f) < 0.03f) v += 0.2f * n.next(); // треск
        b[i] = v;
    }
    makeLoopable(b, 0.2f);
    return b;
}

// Отключение питания: гул затихает вслед за приводом.
std::vector<float> genPowerDown() {
    auto b = silence(1.25f);
    Noise noise(142);
    float low = 0.0f;
    float phase = 0.0f;
    for (size_t i = 0; i < b.size(); ++i) {
        const float t = timeOf(i);
        low += 0.025f * (noise.next() - low);
        phase += kTau * (42.0f + 38.0f * std::exp(-t * 4.0f)) / kRate;
        const float env = smooth01(t / 0.02f) * std::exp(-t * 4.2f);
        b[i] = env * (0.12f * std::sin(phase) + 0.37f * low);
    }
    return b;
}

// Монитор пульса: три коротких сигнала, затем ровный тон.
std::vector<float> genFlatline() {
    auto b = silence(3.0f);
    for (size_t i = 0; i < b.size(); ++i) {
        const float t = timeOf(i);
        float amp = 0;
        for (float beat : {0.0f, 0.62f, 1.18f}) {
            const float u = t - beat;
            if (u >= 0 && u < 0.11f) amp = smooth01(u / 0.012f) * smooth01((0.11f - u) / 0.045f);
        }
        if (t > 1.7f) amp = smooth01((t - 1.7f) / 0.08f) * smooth01((3.0f - t) / 0.22f) * 0.63f;
        b[i] = 0.17f * amp * std::sin(kTau * 740.0f * t);
    }
    return b;
}

} // namespace

bool Audio::init() {
    buffers_[LampHum] = genLampHum();
    buffers_[MonitorHum] = genMonitorHum();
    buffers_[Wind] = genWind();
    buffers_[Knock] = genKnock();
    buffers_[PaChime] = genBlip(410, 0.26f, 0.29f);
    buffers_[Static] = genStatic();
    buffers_[ReaderBeep] = genBlip(970, 0.50f, 0.23f);
    buffers_[Alarm] = genBlip(288, 0.37f, 0.32f);
    buffers_[Vent] = genVent();
    buffers_[Buzz] = genBuzz();
    buffers_[PowerDown] = genPowerDown();
    buffers_[Flatline] = genFlatline();
    buffers_[RadioCarrier] = buffers_[Static];

    SDL_AudioSpec want{};
    want.freq = kRate;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = &Audio::callback;
    want.userdata = this;
    SDL_AudioSpec have{};
    device_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (device_ == 0) return false;
    SDL_PauseAudioDevice(device_, 0);
    return true;
}

void Audio::shutdown() {
    if (device_ != 0) SDL_CloseAudioDevice(device_);
    device_ = 0;
}

void Audio::setMasterVolume(float v) {
    if (device_ != 0) SDL_LockAudioDevice(device_);
    master_ = std::clamp(v, 0.0f, 1.0f);
    if (device_ != 0) SDL_UnlockAudioDevice(device_);
}

void Audio::setListener(const Vec3& pos, float yaw) {
    listenerPos_ = pos;
    listenerYaw_ = yaw;
}

void Audio::spatial(const Vec3& pos, float gain, float* left, float* right) const {
    const Vec3 d = pos - listenerPos_;
    const float dist = length(d);
    const float att = gain / (1.0f + (dist / 2.5f) * (dist / 2.5f));
    // Панорама: проекция направления на «правое ухо» слушателя.
    const Vec3 rightVec{std::cos(listenerYaw_), 0, std::sin(listenerYaw_)};
    const float pan = dist > 0.01f ? dot(d, rightVec) / dist : 0.0f;
    *left = att * (1.0f - 0.6f * std::max(pan, 0.0f));
    *right = att * (1.0f - 0.6f * std::max(-pan, 0.0f));
}

void Audio::oneShot(Sound s, float left, float right, float lowpass) {
    if (device_ == 0) return;
    SDL_LockAudioDevice(device_);
    const std::vector<float>* clip = &buffers_[s];
    if (s >= StepRobot && s <= StepPlayer) {
        const int kind = s - StepRobot;
        const auto& takes = footstepTakes_[kind];
        if (!takes.empty()) clip = &takes[nextFootstep_[kind]++ % takes.size()];
    }
    if (!clip->empty()) {
        for (Channel& v : voices_) {
            if (v.buf != nullptr) continue;
            v = Channel{clip, 0, left, right, lowpass, 0.0f};
            break;
        }
    }
    SDL_UnlockAudioDevice(device_);
}

void Audio::play(Sound s, float gain) {
    oneShot(s, gain, gain, 1.0f);
}

void Audio::playAt(Sound s, const Vec3& pos, float gain, float muffle) {
    float l = 0, r = 0;
    muffle = std::clamp(muffle, 0.0f, 1.0f);
    spatial(pos, gain * (1.0f - 0.65f * muffle), &l, &r);
    oneShot(s, l, r, 1.0f - 0.93f * muffle);
}

void Audio::loop(Sound s, float gain) {
    if (device_ == 0 || s >= kLoopCount) return;
    SDL_LockAudioDevice(device_);
    loops_[s].targetLeft = loops_[s].targetRight = gain;
    SDL_UnlockAudioDevice(device_);
}

void Audio::loopAt(Sound s, const Vec3& pos, float gain, float muffle) {
    if (device_ == 0 || s >= kLoopCount) return;
    float l = 0, r = 0;
    muffle = std::clamp(muffle, 0.0f, 1.0f);
    spatial(pos, gain * (1.0f - 0.65f * muffle), &l, &r);
    SDL_LockAudioDevice(device_);
    loops_[s].targetLeft = l;
    loops_[s].targetRight = r;
    loops_[s].targetLowpass = 1.0f - 0.93f * muffle;
    SDL_UnlockAudioDevice(device_);
}

void Audio::setMusic(float gain, int slot) {
    if (device_ == 0 || slot < 0 || slot >= kMusicSlots) return;
    SDL_LockAudioDevice(device_);
    musicTarget_[slot] = std::max(0.0f, gain);
    SDL_UnlockAudioDevice(device_);
}

namespace {

uint32_t le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24); }
uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

bool fail(std::string* error, const std::string& what) {
    if (error) *error = what;
    return false;
}

bool decodeWav(const std::string& path, std::vector<int16_t>& out, std::string* error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return fail(error, "нет файла " + path);
    const std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (data.size() < 12 || std::memcmp(data.data(), "RIFF", 4) != 0 || std::memcmp(data.data() + 8, "WAVE", 4) != 0)
        return fail(error, "не WAV-файл: " + path);

    int format = 0, channels = 0, bits = 0;
    uint32_t rate = 0;
    const uint8_t* samples = nullptr;
    size_t sampleBytes = 0;
    size_t at = 12;
    while (at + 8 <= data.size()) {
        const uint8_t* chunk = data.data() + at;
        const uint32_t size = le32(chunk + 4);
        const size_t body = at + 8;
        if (size > data.size() - body) return fail(error, "повреждённый блок WAV: " + path);
        const size_t avail = size;
        if (std::memcmp(chunk, "fmt ", 4) == 0 && avail >= 16) {
            format = le16(chunk + 8);
            channels = le16(chunk + 10);
            rate = le32(chunk + 12);
            bits = le16(chunk + 22);
            if (format == 0xFFFE && avail >= 26) format = le16(chunk + 8 + 24); // WAVE_FORMAT_EXTENSIBLE
        } else if (std::memcmp(chunk, "data", 4) == 0) {
            samples = data.data() + body;
            sampleBytes = avail;
        }
        at = body + size + (size & 1);
    }
    const bool pcm = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
    const bool flt = format == 3 && bits == 32;
    if (!samples || channels < 1 || rate < 8000 || (!pcm && !flt))
        return fail(error, "формат WAV не поддерживается (нужен PCM 8/16/24/32 бит или float): " + path);

    const int bytes = bits / 8;
    const size_t frames = sampleBytes / (static_cast<size_t>(bytes) * channels);
    if (frames < 2) return fail(error, "в WAV нет звука: " + path);
    auto read = [&](size_t frame, int ch) -> float {
        const uint8_t* p = samples + (frame * channels + std::min(ch, channels - 1)) * bytes;
        if (flt) {
            float v;
            std::memcpy(&v, p, 4);
            return std::isfinite(v) ? v : 0.0f;
        }
        switch (bits) {
            case 8: return (p[0] - 128) / 128.0f;
            case 16: return static_cast<int16_t>(le16(p)) / 32768.0f;
            case 24: {
                const uint32_t v = (static_cast<uint32_t>(p[0]) << 8) |
                                   (static_cast<uint32_t>(p[1]) << 16) |
                                   (static_cast<uint32_t>(p[2]) << 24);
                return static_cast<float>(static_cast<int32_t>(v)) / 2147483648.0f;
            }
            default: return static_cast<float>(static_cast<int32_t>(le32(p))) / 2147483648.0f;
        }
    };

    // Пересчёт в 44100 Гц линейной интерполяцией.
    const double step = static_cast<double>(rate) / kRate;
    const size_t outFrames = static_cast<size_t>((frames - 1) / step);
    out.resize(outFrames * 2);
    for (size_t i = 0; i < outFrames; ++i) {
        const double src = i * step;
        const size_t i0 = static_cast<size_t>(src);
        const float k = static_cast<float>(src - i0);
        for (int ch = 0; ch < 2; ++ch) {
            const float v = read(i0, ch) * (1 - k) + read(i0 + 1, ch) * k;
            out[i * 2 + ch] = static_cast<int16_t>(std::clamp(v, -1.0f, 1.0f) * 32767.0f);
        }
    }
    return true;
}

std::vector<float> readClip(const std::string& path) {
    std::vector<int16_t> stereo;
    if (!decodeWav(path, stereo, nullptr)) return {};
    std::vector<float> mono(stereo.size() / 2);
    for (size_t i = 0; i < mono.size(); ++i)
        mono[i] = (stereo[i * 2] + stereo[i * 2 + 1]) / 65536.0f;
    return mono;
}

} // namespace

bool Audio::loadMusic(const std::string& path, std::string* error, int slot) {
    if (slot < 0 || slot >= kMusicSlots) return fail(error, "нет такого слота музыки");
    std::vector<int16_t> out;
    if (!decodeWav(path, out, error)) return false;
    if (device_ != 0) SDL_LockAudioDevice(device_);
    music_[slot].swap(out);
    musicPos_[slot] = 0;
    if (device_ != 0) SDL_UnlockAudioDevice(device_);
    return true;
}

void Audio::loadEffects(const std::string& dir) {
    static constexpr struct { Sound sound; const char* name; } files[] = {
        {LockClick, "lock"}, {DoorSlide, "door_open"}, {DoorClose, "door_close"},
        {HeavyDoor, "heavy_open"}, {HeavyDoorClose, "heavy_close"}, {Knock, "knock"},
        {Exhale, "exhale"}, {Servo, "servo"}, {Thump, "impact"}, {Drill, "motor"},
        {Screech, "break"}, {KeyTick, "key"}, {Button, "button"},
        {UiSelect, "select"}, {UiConfirm, "confirm"}, {Lever, "lever"},
    };
    // Вызывается при старте, пока игра ещё не передаёт эффекты в микшер.
    for (const auto& file : files) {
        auto clip = readClip(dir + "/" + file.name + ".wav");
        if (!clip.empty()) buffers_[file.sound] = std::move(clip);
        else std::fprintf(stderr, "Звук: отсутствует или повреждён %s.wav\n", file.name);
    }
    static constexpr const char* steps[] = {"guard", "guard_heavy", "player"};
    for (int kind = 0; kind < kFootstepKinds; ++kind) {
        for (int take = 1; take <= 5; ++take) {
            auto clip = readClip(dir + "/" + steps[kind] + "_" + std::to_string(take) + ".wav");
            if (!clip.empty()) footstepTakes_[kind].push_back(std::move(clip));
        }
        if (footstepTakes_[kind].empty()) std::fprintf(stderr, "Звук: нет шагов %s\n", steps[kind]);
    }
}

void Audio::loadVoices(const std::string& dir) {
    std::ifstream index(dir + "/lines.tsv");
    std::string line;
    while (std::getline(index, line)) {
        const size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        const std::string key = line.substr(0, tab);
        const std::string base = dir + "/" + line.substr(tab + 1);
        const int count = 1 + std::count(key.begin(), key.end(), '#');
        std::vector<std::vector<float>> parts;
        for (int i = 0; i < count; ++i) parts.push_back(readClip(base + "_" + std::to_string(i) + ".wav"));
        if (!parts.front().empty()) dialogue_.emplace(key, std::move(parts));
    }
    for (int i = 0; i < 10; ++i) digits_[i] = readClip(dir + "/digit_" + std::to_string(i) + ".wav");
    auto carrier = readClip(dir + "/carrier.wav");
    auto whisper = readClip(dir + "/sector_whisper.wav");
    if (device_ != 0) SDL_LockAudioDevice(device_);
    if (!carrier.empty()) buffers_[RadioCarrier] = std::move(carrier);
    if (!whisper.empty()) buffers_[SectorSpeech] = std::move(whisper);
    if (device_ != 0) SDL_UnlockAudioDevice(device_);
}

float Audio::speak(const std::string& text, const Vec3* source, float muffle) {
    std::string key;
    std::vector<std::string> numbers;
    for (size_t i = 0; i < text.size();) {
        if (text[i] < '0' || text[i] > '9') {
            key += text[i++];
        } else {
            const size_t start = i++;
            while (i < text.size() && text[i] >= '0' && text[i] <= '9') ++i;
            key += '#';
            numbers.push_back(text.substr(start, i - start));
        }
    }
    std::string warning;
    for (const char* suffix : {" Последнее предупреждение.", " Предупреждение."}) {
        const std::string label(suffix);
        if (key.size() > label.size() && key.compare(key.size() - label.size(), label.size(), label) == 0) {
            key.resize(key.size() - label.size());
            warning = label.substr(1);
            break;
        }
    }
    auto found = dialogue_.find(key);
    std::vector<float> speech;
    if (found != dialogue_.end()) {
        auto append = [&](const std::vector<float>& part) {
            if (part.empty()) return;
            if (!speech.empty()) speech.resize(speech.size() + kRate / 32, 0.0f);
            speech.insert(speech.end(), part.begin(), part.end());
        };
        for (size_t i = 0; i < found->second.size(); ++i) {
            append(found->second[i]);
            if (i < numbers.size())
                for (char digit : numbers[i]) append(digits_[digit - '0']);
        }
        auto ending = dialogue_.find(warning);
        if (ending != dialogue_.end()) append(ending->second.front());
    }
    float left = speech_ * 0.70f, right = left;
    if (source) {
        spatial(*source, speech_ * 1.25f, &left, &right);
        muffle *= 0.5f;
    }
    if (device_ != 0) SDL_LockAudioDevice(device_);
    dialogueBuffer_.swap(speech);
    speechChannel_ = dialogueBuffer_.empty() ? Channel{} :
                     Channel{&dialogueBuffer_, 0, left, right, 1.0f - 0.85f * muffle, 0.0f};
    if (device_ != 0) SDL_UnlockAudioDevice(device_);
    return static_cast<float>(dialogueBuffer_.size()) / kRate;
}

void Audio::stopSpeech() {
    if (device_ != 0) SDL_LockAudioDevice(device_);
    speechChannel_.buf = nullptr;
    if (device_ != 0) SDL_UnlockAudioDevice(device_);
}

void Audio::pause(bool paused) {
    if (device_ != 0) SDL_PauseAudioDevice(device_, paused ? 1 : 0);
}

int Audio::dumpSounds(const std::string& dir) const {
    int written = 0;
    for (int i = 0; i < kSoundCount; ++i) {
        const std::vector<float>& b = buffers_[i];
        if (b.empty()) continue;
        char name[32];
        std::snprintf(name, sizeof(name), "%02d.wav", i);
        std::ofstream f(dir + "/" + name, std::ios::binary);
        if (!f) continue;
        auto u32 = [&](uint32_t v) { f.put(char(v)); f.put(char(v >> 8)); f.put(char(v >> 16)); f.put(char(v >> 24)); };
        auto u16 = [&](uint16_t v) { f.put(char(v)); f.put(char(v >> 8)); };
        const uint32_t bytes = static_cast<uint32_t>(b.size() * 2);
        f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8);
        u32(16); u16(1); u16(1); u32(kRate); u32(kRate * 2); u16(2); u16(16);
        f.write("data", 4); u32(bytes);
        for (float v : b) {
            const int16_t q = static_cast<int16_t>(std::clamp(v, -1.0f, 1.0f) * 32767.0f);
            u16(static_cast<uint16_t>(q));
        }
        ++written;
    }
    return written;
}

void Audio::cutAll() {
    if (device_ == 0) return;
    SDL_LockAudioDevice(device_);
    for (Channel& v : voices_) v.buf = nullptr;
    speechChannel_.buf = nullptr;
    for (Loop& l : loops_) l.left = l.right = l.targetLeft = l.targetRight = 0;
    for (int m = 0; m < kMusicSlots; ++m) musicGain_[m] = musicTarget_[m] = 0;
    SDL_UnlockAudioDevice(device_);
}

void SDLCALL Audio::callback(void* userdata, Uint8* stream, int len) {
    static_cast<Audio*>(userdata)->mix(reinterpret_cast<Sint16*>(stream), len / 4);
}

void Audio::mix(Sint16* out, int frames) {
    for (int i = 0; i < frames; ++i) {
        float l = 0, r = 0;
        for (int s = 0; s < kLoopCount; ++s) {
            Loop& lp = loops_[s];
            lp.left += (lp.targetLeft - lp.left) * 0.0008f;
            lp.right += (lp.targetRight - lp.right) * 0.0008f;
            lp.lowpass += (lp.targetLowpass - lp.lowpass) * 0.0008f;
            const std::vector<float>& b = buffers_[s];
            if (b.empty()) continue;
            lp.lp += lp.lowpass * (b[lp.pos] - lp.lp);
            const float v = lp.lp;
            if (++lp.pos >= b.size()) lp.pos = 0;
            l += v * lp.left;
            r += v * lp.right;
        }
        auto mixVoice = [&](Channel& v) {
            if (v.buf == nullptr || v.buf->empty()) return;
            v.lp += v.lowpass * ((*v.buf)[v.pos] - v.lp);
            const float sample = v.lp;
            l += sample * v.left;
            r += sample * v.right;
            if (++v.pos >= v.buf->size()) v.buf = nullptr;
        };
        for (Channel& v : voices_) mixVoice(v);
        mixVoice(speechChannel_);
        for (int m = 0; m < kMusicSlots; ++m) {
            const std::vector<int16_t>& mu = music_[m];
            if (mu.empty()) continue;
            // плавно: около секунды на подъём, тише — медленнее
            musicGain_[m] += (musicTarget_[m] - musicGain_[m]) * 0.00005f;
            if (musicGain_[m] > 0.0001f) {
                l += mu[musicPos_[m]] / 32768.0f * musicGain_[m];
                r += mu[musicPos_[m] + 1] / 32768.0f * musicGain_[m];
            }
            musicPos_[m] += 2;
            if (musicPos_[m] >= mu.size()) musicPos_[m] = 0;
        }
        // Мягкое ограничение вместо хрипа при перегрузке.
        out[i * 2 + 0] = static_cast<Sint16>(std::tanh(l * master_) * 32000.0f);
        out[i * 2 + 1] = static_cast<Sint16>(std::tanh(r * master_) * 32000.0f);
    }
}

} // namespace audio
