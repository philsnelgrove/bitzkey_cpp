#pragma once
// The app's sounds, made here rather than read from files, mixed as they overlap.
//
// The sound of a button pressed: a quarter-second click and beep. Every button's label is drawn through
// Canvas::label, which notes where the button lies in the window's frame; a left press on any button of the frame
// last shown plays it, whichever screen is open.
//
// The Bitzkeys' calls: each of the five, and the alert, its own short voice, heard from the map when zoomed in close.

#include <span>
#include <vector>

#include <SDL.h>

#include "ui/Canvas.hpp"

namespace bitzkey::ui {

// Opens the sound and listens for presses; with no sound to be had, buttons and calls are silent.
void start_sounds();
void stop_sounds();
// The surface the window's frames are drawn on: only buttons drawn there are heard.
void window_frame(const SDL_Surface* frame);
// A button drawn on `target`, and the frame shown: its buttons are those a press is heard on, until the next.
void button_drawn(const SDL_Surface* target, const Rect& button);
void frame_shown();
// The click and beep, as samples at its rate, for the tests.
std::vector<float> click_sound(int rate);

// A call heard on the map: its sounds in the order made (each Brain.hpp's Call: the alert, or one of the five: its
// first word's, its second's, then its message's units'), how loud, 0 to 1, and where across the view it came from,
// -1 at its left edge to 1 at its right.
// Each species calls with the same five sounds in its own voice: grazers as they were, omnivores lower and fuller,
// like a moo, predators lower and rougher, like a growl.
// Its body size sets its pitch (the user's design): the sounds as made are a size-4 animal's; each size larger
// PITCH_STEP semitones lower and slower, each smaller as much higher and quicker.
constexpr double PITCH_SIZE = 4.0, PITCH_STEP = 2.0;
// How much quicker than as made a caller of this size sounds: 1 at PITCH_SIZE, below 1 larger, above 1 smaller.
double call_pitch(double size);
enum CallVoice { PlainVoice, MooVoice, GrowlVoice, CALL_VOICES };
struct HeardCall {
    std::vector<int> sounds;
    double loudness = 0.0;
    double pan = 0.0;
    int voice = PlainVoice;
    double size = PITCH_SIZE;  // the caller's body size as it is now, 0 to TRAIT_MAX: its pitch (see call_pitch)
};
// Played at once, the loudest first, as many as can sound together: each call's sounds one after another, short
// enough that both words and the units after them are heard within a turn.
void calls_heard(std::span<const HeardCall> calls);
// A call's sound, as samples at a rate, at full loudness; none for silence. For the tests.
std::vector<float> call_sound(int call, int rate, int voice = PlainVoice);

// The disasters' sounds (see DROUGHT_YEARS), heard wherever the view is: a tremor's low rumble, and the crash of rocks
// as a crevasse opens or the land closes.
enum QuakeSound { RumbleSound, RocksSound, QUAKE_SOUNDS };
void quake_heard(int sound);
// Its samples at a rate, for the tests.
std::vector<float> quake_sound(int sound, int rate);

}  // namespace bitzkey::ui
