#pragma once
// How a Bitzkey is drawn: an inner dot in its mind word's colour, sized by its body, inside a
// ring in its body word's colour.

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

#include "core/Genome.hpp"
#include "ui/Canvas.hpp"

namespace bitzkey::ui {

constexpr int RING_WIDTH = 2;
constexpr Color CROSS{225, 55, 55};  // the red cross through a dead Bitzkey
constexpr Color OUTLINE{190, 190, 190};  // the thin light grey outline around a species icon
constexpr int DOT_RADIUS_SMALLEST = 1;
constexpr int DOT_RADIUS_LARGEST = 5;  // bigger cells raise the top
constexpr int ICON_MIN_RADIUS = 3;     // a dot this big or bigger carries its species' icon
// The world: light grey, each row tinted by its temperature now, from hot to very cold: reddish
// brown, green, white and light blue.
constexpr Color WORLD_GREY{196, 198, 196};
constexpr std::array<Color, 4> ZONE_TINTS = {{{150, 85, 55}, {110, 170, 90}, {255, 255, 255}, {170, 210, 250}}};
constexpr double ZONE_TINT = 0.45;  // how far toward its tint a zone's grey goes
constexpr Color GRASS{62, 122, 52};
// The sea: its row's temperature tint drawn this far toward deep blue, so the climate's bands show through, and its
// grass, sea grass, in kelp green.
constexpr Color SEA{38, 84, 140};
constexpr double SEA_TINT = 0.6;
constexpr Color SEA_GRASS{58, 150, 120};
constexpr Color NIGHT{10, 16, 40, 90};  // the shadow over the night's half of the map
constexpr Color GRID{140, 146, 142};
constexpr Color SELECTED{25, 32, 32};     // the ring round the selected Bitzkey and those picked on the colour graph
constexpr Color EXPORTING{205, 120, 30};  // the ring round Bitzkeys on the export list

// The world's grey tinted for a temperature.
Color zone_colour(double temperature);  // part way between two tints while the weather turns
Color sea_colour(double temperature);   // the same under the sea

// Colour-blind safe colours (F8): genome colours with the red-green differences a deuteranope or protanope loses moved
// into lightness and blue-yellow, where they can be seen (a "daltonize" correction).
inline bool COLOUR_BLIND_SAFE = false;

inline Color to_color(const Rgb& rgb) {
    double r = rgb.r, g = rgb.g, b = rgb.b;
    if (COLOUR_BLIND_SAFE) {
        const double seen_r = 0.625 * r + 0.375 * g, seen_g = 0.7 * r + 0.3 * g, seen_b = 0.3 * g + 0.7 * b;  // as a deuteranope sees it
        const double lost_r = r - seen_r, lost_g = g - seen_g, lost_b = b - seen_b;
        g += 0.7 * lost_r + lost_g;
        b += 0.7 * lost_r + lost_b;
    }
    const auto channel = [](double value) { return static_cast<std::uint8_t>(std::clamp(value, 0.0, 255.0) + 0.5); };
    return {channel(r), channel(g), channel(b)};
}

// The dot's radius shows the body's size: from the smallest at size 0 to `largest` at the biggest.
int dot_radius(int size, int largest = DOT_RADIUS_LARGEST, int smallest = DOT_RADIUS_SMALLEST);
// The smallest and largest dots on the map, zoomed with it: the largest body's dot, ring and all, fills
// a cell, and the smallest stays big enough for its icon, growing with the largest in proportion.
std::pair<int, int> map_dot_radii(double cell);

// Where a species icon is copied, in the outline colour, to outline it `width` pixels thick: a pixel
// each way, or around a circle when wider, so its corners are outlined too.
std::vector<std::pair<int, int>> outline_offsets(int width);

// The dot inside its ring. A dot big enough to hold its species' icon is black, with the icon drawn
// in the dot's colour inside a thin light grey outline; a smaller one is simply that colour. A dead Bitzkey is dimmed and crossed
// through in red. With `opacity` below 1, all of it is drawn that faint, as a decaying corpse
// fades away.
// The ring round a selected Bitzkey, like a target's sights: a white ring inside a black one, each two
// pixels, so it shows on light ground and dark, with a pip at north, east, south and west.
void draw_reticle(Canvas& canvas, int x, int y, int radius);

// `light`, 0 to LIGHT_WAYS - 1, is the way the sun lies on the screen, clockwise from the east, and its shine falls on
// that side, with no shadow painted below (the world casts it); -1, as in portraits, lights it from the top left with
// a soft shadow below to the right.
constexpr int LIGHT_WAYS = 8;
void draw_bitzkey(Canvas& canvas, Dna dna, int x, int y, int radius, int ring_width = RING_WIDTH,
                  bool alive = true, double opacity = 1.0, int light = -1);
int light_way(double screen_x, double screen_y);  // the LIGHT_WAYS way nearest a direction on the screen

// A Bitzkey drawn alone, centred on a clear square, to be blitted as faintly as wanted.
Surface bitzkey_layer(Dna dna, int radius, int ring_width = RING_WIDTH, bool alive = true, int light = -1);

// The sun. It stands over the middle of the day's half of the map, gliding west a day's width each DAY_LENGTH turns
// (`turn` may fall between turns), and over the equator in the mild seasons, south of it in the northern winter and
// north in the southern, up to SUN_TILT. Its way is given in the globe's frame: x east at the map's middle column, y
// toward the north pole, z out of the map's middle.
constexpr double SUN_TILT = 23.4 * 3.14159265358979323846 / 180;
struct Sun {
    double x = 0, y = 0, z = 1;
};
Sun sun_at(double turn, int width, int day_length, int year_length);
// The sun seen from a point of the map (in squares): the sine of its height (below 0 at night), and its way along the
// ground, toward the east and toward the north, as long as the cosine of its height.
struct SunLight {
    double rise = 1, east = 0, north = 0;
};
SunLight sun_light(const Sun& sun, double map_x, double map_y, int width, int height);
double daylight(double rise);  // 0 by night to 1 by day, through the twilight
double twilight(double rise);  // the glow of dawn and dusk, 0 to 1
// How long a shadow falls for each unit of height, the sun that high: long when low, at most SHADOW_LONGEST.
constexpr double SHADOW_LONGEST = 4.0;
double shadow_length(const SunLight& light);

// A Bitzkey is drawn as a poker chip: its coloured edge CHIP_EDGE of its radius (at least the ring's width), with
// CHIP_INSERTS lighter inserts round it. Each look drawn is kept, up to LOOKS_KEPT, the least recently drawn let go
// first: a look is its colours to within LOOK_SHADES of each channel, its species, size and whether it lives, so the
// nearly alike, as most of a world's Bitzkeys are, share one.
constexpr double CHIP_EDGE = 0.32;
constexpr int CHIP_INSERTS = 6;
constexpr std::size_t LOOKS_KEPT = 20000;
constexpr int LOOK_SHADES = 8;

// A tuft of grass the size of a square, or of kelp in the sea, kept once drawn.
SDL_Surface* grass_tuft(int width, int height, bool sea);
// A heap of meat or of fruit about (cx, cy), with how many portions it holds once there's room to read it.
void draw_pile(Canvas& canvas, bool meat, int count, int cx, int cy, int half);
void draw_gear(Canvas& canvas, int wields, int wears, int x, int y, int radius);  // a small shield at its lower left, a small tool at its lower right
void draw_hide(Canvas& canvas, int hide, int x, int y, int radius);  // the hide it wears, a pelt below it, coloured as the animal it came from
void draw_flag(Canvas& canvas, Color colour, int x, int y, int radius);  // its herd's flag at its upper right, in the herd's colour
Rect flag_box(int x, int y, int radius);  // where draw_flag draws, to click
void draw_wagon(Canvas& canvas, int x, int y, int size);  // a small wagon, centred at (x, y), about `size` across
constexpr int MAP_MARKS_RADIUS = 6;  // a dot on the map this big, in design pixels, shows its herd's flag and its leader
void draw_crown(Canvas& canvas, int x, int y, int radius, int rank = 1);  // a leader's: a small gold crown above it, a star over it for each rank
void draw_materials(Canvas& canvas, int stone, int bone, int wood, int cx, int cy, int half);  // small marks along the foot of a square

// Things on the ground, each drawn once for a size, `size` pixels square, and kept: a log cabin for a shelter, a stack
// of logs for a shelter's site, crossed bones, a few logs, a few stones, and a fire in one of FLAME_FRAMES flickers.
enum class Prop { Cabin, Site, Bones, Logs, Stones, Fire };
constexpr int FLAME_FRAMES = 4;
constexpr int PROP_DETAIL = 12;  // squares this many pixels across or more show things as pictures
constexpr std::uint32_t FLICKER_MS = 140;  // a fire's flicker, each frame this long
SDL_Surface* prop_sprite(Prop prop, int size, int frame = 0);
// Drawn centred on (cx, cy), `size` pixels across.
void draw_prop(Canvas& canvas, Prop prop, int cx, int cy, int size, int frame = 0);

// Where each of a square's Bitzkeys goes, as offsets from its centre, for their reaches (dot and ring) largest first:
// the largest at the centre, the rest in rings round it by size, `gap` pixels apart, so none covers another. Rings
// spill past the square when it is crowded.
std::vector<std::pair<double, double>> ring_places(const std::vector<int>& reaches, int gap = 1);
// Terrain standing on the globe, close up: a rock for a ridge, a bush for a thicket, `size` pixels across, its foot
// at (cx, cy + size / 2).
void draw_rock(Canvas& canvas, int cx, int cy, int size, int variant);
void draw_bush(Canvas& canvas, int cx, int cy, int size, int variant);

// The ground's texture, laid faintly over a square's colour: by its zone's usual temperature, or the sea.
enum class Ground { Sand, Meadow, Snow, Ice, Sea };
constexpr int GROUND_VARIANTS = 4;
constexpr int TEXTURE_FROM = 6;  // squares this many pixels across or more are textured, and their grass drawn as tufts
SDL_Surface* ground_tile(Ground ground, int width, int height, int variant);

}  // namespace bitzkey::ui
