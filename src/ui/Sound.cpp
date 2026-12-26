#include "ui/Sound.hpp"

#include "core/Genome.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <mutex>
#include <vector>

#include "core/Brain.hpp"

namespace bitzkey::ui {

namespace {

constexpr int RATE = 44100;
constexpr double LENGTH = 0.25;   // seconds
constexpr double PITCH = 1600.0;  // the beep's, in hertz
constexpr std::size_t VOICES = 12;  // calls sounding at once at most, beside the click
constexpr double SHORTENED = 6.0;  // each of the five sounds a sixth as long as it was, so a whole call fits a turn
constexpr double GAP = 0.012;  // seconds between one sound of a call and the next

SDL_AudioDeviceID device = 0;
std::vector<float> click;
std::array<std::array<std::vector<float>, CALL_OPTIONS>, CALL_VOICES> calls;  // each voice's sound of each call, none for silence
const SDL_Surface* frame = nullptr;
std::vector<Rect> drawing, shown;  // the buttons of the frame being drawn, and of the one last shown
std::mutex buttons;                // presses are heard as events arrive

// A sound being played: how far through it is, and how loud in each ear.
struct Voice {
    const std::vector<float>* samples;
    std::size_t at = 0;
    float left = 1.0f, right = 1.0f;
    std::size_t wait = 0;  // samples still to wait before it starts, its call's sounds before it
    int call = -1;         // which heard call it is a sound of, to count the calls sounding
    double step = 1.0;     // samples read per sample played: above 1 higher and quicker, below 1 lower and slower
    double place = 0.0;    // how far through, read between samples when its step isn't 1
};
std::vector<Voice> voices;  // guarded by the device's lock, as the mixer reads them

void SDLCALL mix(void*, Uint8* stream, int bytes) {
    float* out = reinterpret_cast<float*>(stream);
    const std::size_t frames = static_cast<std::size_t>(bytes) / (2 * sizeof(float));
    std::fill(out, out + 2 * frames, 0.0f);
    for (Voice& voice : voices) {
        const std::vector<float>& samples = *voice.samples;
        const std::size_t waited = std::min(voice.wait, frames);
        voice.wait -= waited;
        for (std::size_t index = waited; index < frames && voice.at < samples.size(); ++index) {
            const std::size_t next = std::min(voice.at + 1, samples.size() - 1);
            const float between = static_cast<float>(voice.place - static_cast<double>(voice.at));
            const float sample = samples[voice.at] + (samples[next] - samples[voice.at]) * between;
            out[2 * index] += sample * voice.left;
            out[2 * index + 1] += sample * voice.right;
            voice.place += voice.step;
            voice.at = static_cast<std::size_t>(voice.place);
        }
    }
    std::erase_if(voices, [](const Voice& voice) { return voice.at >= voice.samples->size(); });
    for (std::size_t index = 0; index < 2 * frames; ++index) out[index] = std::clamp(out[index], -1.0f, 1.0f);
}

int SDLCALL heard(void*, SDL_Event* event) {
    if (event->type != SDL_MOUSEBUTTONDOWN || event->button.button != SDL_BUTTON_LEFT || !device) return 0;
    {
        const std::lock_guard lock(buttons);
        const bool on_button = std::any_of(shown.begin(), shown.end(), [&](const Rect& button) {
            return button.contains(event->button.x, event->button.y);
        });
        if (!on_button) return 0;
    }
    SDL_LockAudioDevice(device);
    std::erase_if(voices, [](const Voice& voice) { return voice.samples == &click; });  // a quick second press starts it afresh
    voices.push_back({&click});
    SDL_UnlockAudioDevice(device);
    return 0;
}

// The calls' voices, each a few tenths of a second, rising in at once and fading to nothing so none pops: a frequency
// at each moment, a tone (pure, or with its harmonics), a beat, and an envelope.
double sweep(double from, double to, double share) { return from * std::pow(to / from, share); }

}  // namespace

std::vector<float> click_sound(int rate) {
    // A click, a few milliseconds of a sharp falling edge with a little noise, under a beep that sounds at once and
    // dies away, the whole fading to nothing by its end so it doesn't pop.
    const int count = static_cast<int>(LENGTH * rate);
    std::vector<float> samples(static_cast<std::size_t>(count));
    std::uint32_t noise = 0x9E3779B9u;
    for (int index = 0; index < count; ++index) {
        const double time = static_cast<double>(index) / rate;
        noise = noise * 1664525u + 1013904223u;
        const double hiss = static_cast<double>(noise >> 8) / (1u << 24) * 2 - 1;
        const double click = std::exp(-time / 0.0015) * (0.7 + 0.3 * hiss);
        const double attack = std::min(1.0, time / 0.002);
        const double beep = attack * std::exp(-time / 0.045) * std::sin(2 * std::numbers::pi * PITCH * time);
        const double fade = std::min(1.0, (LENGTH - time) / 0.02);
        samples[static_cast<std::size_t>(index)] = static_cast<float>(0.3 * (0.6 * click + beep) * fade);
    }
    return samples;
}

double call_pitch(double size) {
    return std::pow(2.0, (PITCH_SIZE - std::clamp(size, 0.0, static_cast<double>(TRAIT_MAX))) * PITCH_STEP / 12.0);
}

std::vector<float> call_sound(int call, int rate, int voice) {
    if (call <= Silent || call >= CALL_OPTIONS) return {};
    // The alert, a sharp double yelp; then the five: a rising chirp, a low hoot, a warbling trill, a croak, and a
    // falling whistle.
    constexpr std::array<double, CALL_OPTIONS> lengths = {0.0, 0.26, 0.14, 0.32, 0.26, 0.16, 0.22};
    // The five, a sixth as long, each a quick blip of the same shape (`time` below runs on its old, longer clock);
    // the alert, sounded on its own, as long as it was.
    const double slower = call == AlertCall ? 1.0 : SHORTENED;
    const double length = lengths[static_cast<std::size_t>(call)];
    const int count = static_cast<int>(length / slower * rate);
    std::vector<float> samples(static_cast<std::size_t>(count));
    double phase = 0.0;
    std::uint32_t noise = 0x2545F491u + static_cast<std::uint32_t>(call);
    for (int index = 0; index < count; ++index) {
        const double time = static_cast<double>(index) * slower / rate, share = time / length;
        double pitch = 0.0, envelope = 1.0, harmonics = 0.0, rasp = 0.0;
        switch (call) {
            case AlertCall: {  // two quick falling yelps
                const double half = share < 0.5 ? share * 2 : share * 2 - 1;
                pitch = sweep(2200.0, 1300.0, half);
                envelope = std::sin(std::numbers::pi * half);
                harmonics = 0.25;
                break;
            }
            case FirstCall:  // a chirp, rising
                pitch = sweep(1200.0, 2600.0, share);
                envelope = std::sin(std::numbers::pi * share);
                break;
            case FirstCall + 1:  // a hoot, low and wavering
                pitch = 380.0 * (1 + 0.03 * std::sin(2 * std::numbers::pi * 6 * time));
                envelope = std::min(1.0, time / 0.04) * std::exp(-3 * share);
                harmonics = 0.15;
                break;
            case FirstCall + 2:  // a trill, warbling quickly
                pitch = 1800.0 * (1 + 0.06 * std::sin(2 * std::numbers::pi * 28 * time));
                envelope = std::sin(std::numbers::pi * share) * (0.55 + 0.45 * std::sin(2 * std::numbers::pi * 28 * time));
                break;
            case FirstCall + 3:  // a croak, rough and low
                pitch = sweep(260.0, 200.0, share);
                envelope = std::min(1.0, time / 0.01) * std::exp(-2.5 * share);
                harmonics = 0.6;
                rasp = 0.35;
                break;
            default:  // a whistle, falling
                pitch = sweep(2600.0, 1300.0, share);
                envelope = std::sin(std::numbers::pi * share);
                break;
        }
        if (voice == MooVoice) {  // the same sound, low, full and swelling, as a moo
            pitch = std::max(110.0, pitch * 0.4) * (1 + 0.12 * std::sin(std::numbers::pi * share));
            envelope = std::sqrt(std::max(0.0, envelope));
            harmonics = std::max(harmonics, 0.5) + 0.3;
            rasp *= 0.3;
        } else if (voice == GrowlVoice) {  // the same sound, low, rough and fluttering, as a growl
            pitch = std::max(90.0, pitch * 0.5);
            envelope *= 0.65 + 0.35 * std::sin(2 * std::numbers::pi * 32 * time);
            harmonics = std::max(harmonics, 0.6) + 0.4;
            rasp = std::max(rasp, 0.45);
        }
        phase += 2 * std::numbers::pi * pitch / rate;  // its pitch as it was: only its length is shortened
        noise = noise * 1664525u + 1013904223u;
        const double hiss = static_cast<double>(noise >> 8) / (1u << 24) * 2 - 1;
        double tone = std::sin(phase) + harmonics * (std::sin(2 * phase) / 2 + std::sin(3 * phase) / 3);
        tone = tone / (1 + harmonics) * (1 - rasp) + rasp * hiss * std::abs(std::sin(phase));
        const double fade = std::min({1.0, time / 0.003, (length - time) / 0.01});
        samples[static_cast<std::size_t>(index)] = static_cast<float>(0.5 * tone * envelope * std::max(0.0, fade));
    }
    return samples;
}

std::vector<float> quake_sound(int sound, int rate) {
    // A rumble: four seconds of deep noise, smoothed until only its lowest notes are left, under a 38 Hz tone that
    // wavers, swelling in and dying away. Rocks: two and a half seconds of falling stone, cracks of noise, each
    // smoothed by how large its stone is, dying away, thinning out as the fall ends, over a low thud.
    if (sound < 0 || sound >= QUAKE_SOUNDS) return {};
    const double length = sound == RumbleSound ? 4.0 : 2.5;
    const int count = static_cast<int>(length * rate);
    std::vector<float> samples(static_cast<std::size_t>(count));
    std::uint32_t noise = 0x7F4A7C15u + static_cast<std::uint32_t>(sound);
    const auto hiss = [&] {
        noise = noise * 1664525u + 1013904223u;
        return static_cast<double>(noise >> 8) / (1u << 24) * 2 - 1;
    };
    double low = 0.0, lower = 0.0, phase = 0.0;
    struct Crack { int start; double size; };
    std::vector<Crack> cracks;
    if (sound == RocksSound) {
        for (double time = 0.0; time < length - 0.3;) {
            cracks.push_back({static_cast<int>(time * rate), 0.3 + 0.7 * std::abs(hiss())});
            time += 0.01 + 0.12 * std::abs(hiss()) * (0.4 + time / length);  // thinning out
        }
    }
    double peak = 0.0;
    for (int index = 0; index < count; ++index) {
        const double time = static_cast<double>(index) / rate, share = time / length;
        double value = 0.0;
        if (sound == RumbleSound) {
            low += (hiss() - low) * (60.0 / rate);  // two smoothings: only the lowest notes are left
            lower += (low - lower) * (90.0 / rate);
            phase += 2 * std::numbers::pi * 38.0 * (1 + 0.08 * std::sin(2 * std::numbers::pi * 0.7 * time)) / rate;
            const double swell = std::min(1.0, time / 0.8) * std::pow(1 - share, 1.5) * (0.75 + 0.25 * std::sin(2 * std::numbers::pi * 2.3 * time));
            value = swell * (40 * lower + 0.35 * std::sin(phase));
        } else {
            const double grit = hiss();
            for (const Crack& crack : cracks) {
                if (index < crack.start) break;
                const double since = static_cast<double>(index - crack.start) / rate;
                if (since > 0.25) continue;
                value += crack.size * std::exp(-since / (0.01 + 0.04 * crack.size)) * grit;
            }
            low += (value - low) * (2500.0 / rate);  // rock, not hiss
            phase += 2 * std::numbers::pi * 55.0 / rate;
            value = low + 0.5 * std::exp(-time / 0.4) * std::sin(phase) * std::min(1.0, time / 0.01);
        }
        const double fade = std::min({1.0, time / 0.01, (length - time) / 0.05});
        samples[static_cast<std::size_t>(index)] = static_cast<float>(value * std::max(0.0, fade));
        peak = std::max(peak, std::abs(value));
    }
    if (peak > 0) {
        for (float& sample : samples) sample = static_cast<float>(sample * 0.7 / peak);  // loud, but never clipped
    }
    return samples;
}

namespace {
std::array<std::vector<float>, QUAKE_SOUNDS> quakes;
}

void quake_heard(int sound) {
    if (!device || sound < 0 || sound >= QUAKE_SOUNDS) return;
    SDL_LockAudioDevice(device);
    voices.push_back({&quakes[static_cast<std::size_t>(sound)]});
    SDL_UnlockAudioDevice(device);
}

void start_sounds() {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return;
    SDL_AudioSpec wanted{};
    wanted.freq = RATE;
    wanted.format = AUDIO_F32SYS;
    wanted.channels = 2;
    wanted.samples = 512;
    wanted.callback = mix;
    device = SDL_OpenAudioDevice(nullptr, 0, &wanted, nullptr, 0);
    if (!device) return;
    click = click_sound(RATE);
    for (int sound = 0; sound < QUAKE_SOUNDS; ++sound) quakes[static_cast<std::size_t>(sound)] = quake_sound(sound, RATE);
    for (int voice = 0; voice < CALL_VOICES; ++voice) {
        for (int call = 0; call < CALL_OPTIONS; ++call) {
            calls[static_cast<std::size_t>(voice)][static_cast<std::size_t>(call)] = call_sound(call, RATE, voice);
        }
    }
    SDL_PauseAudioDevice(device, 0);
    SDL_AddEventWatch(heard, nullptr);
}

void stop_sounds() {
    if (!device) return;
    SDL_DelEventWatch(heard, nullptr);
    SDL_CloseAudioDevice(device);
    device = 0;
    voices.clear();
}

void calls_heard(std::span<const HeardCall> heard_calls) {
    if (!device || heard_calls.empty()) return;
    std::vector<HeardCall> loudest(heard_calls.begin(), heard_calls.end());
    std::sort(loudest.begin(), loudest.end(), [](const HeardCall& a, const HeardCall& b) { return a.loudness > b.loudness; });
    SDL_LockAudioDevice(device);
    static int next_call = 0;
    std::vector<int> sounding;
    for (const Voice& voice : voices) {
        if (voice.call >= 0 && std::find(sounding.begin(), sounding.end(), voice.call) == sounding.end()) sounding.push_back(voice.call);
    }
    std::size_t calls_on = sounding.size();
    for (const HeardCall& call : loudest) {
        if (calls_on >= VOICES) break;
        if (call.sounds.empty() || call.loudness <= 0) continue;
        const double pan = std::clamp(call.pan, -1.0, 1.0), loudness = std::min(1.0, call.loudness);
        // Panned with equal power, so a call sounds as loud wherever it comes from; its sounds one after another.
        const double angle = (pan + 1) * std::numbers::pi / 4;
        const int which = next_call++;
        std::size_t wait = 0;
        for (const int sound : call.sounds) {
            if (sound <= Silent || sound >= CALL_OPTIONS) continue;
            const std::size_t voice = static_cast<std::size_t>(std::clamp(call.voice, 0, CALL_VOICES - 1));
            const std::vector<float>& samples = calls[voice][static_cast<std::size_t>(sound)];
            const double step = call_pitch(call.size);
            voices.push_back({&samples, 0, static_cast<float>(loudness * std::cos(angle)), static_cast<float>(loudness * std::sin(angle)), wait, which, step});
            wait += static_cast<std::size_t>(std::ceil(static_cast<double>(samples.size()) / step)) + static_cast<std::size_t>(GAP * RATE);
        }
        ++calls_on;
    }
    SDL_UnlockAudioDevice(device);
}

void window_frame(const SDL_Surface* surface) { frame = surface; }

void button_drawn(const SDL_Surface* target, const Rect& button) {
    if (target == frame && frame) drawing.push_back(button);
}

void frame_shown() {
    const std::lock_guard lock(buttons);
    shown.swap(drawing);
    drawing.clear();
}

}  // namespace bitzkey::ui
