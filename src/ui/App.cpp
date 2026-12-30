#include "ui/App.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <execution>
#include <functional>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <set>
#include <unordered_map>

#include "core/About.hpp"
#include "core/Exchange.hpp"
#include "core/Insights.hpp"
#include "core/PyFormat.hpp"
#include "core/Catalog.hpp"
#include "core/WorldFile.hpp"
#include "ui/Advanced.hpp"
#include "ui/CatalogScreen.hpp"
#include "ui/WorkersScreen.hpp"
#include "ui/Inspector.hpp"
#include "ui/Language.hpp"
#include "ui/Look.hpp"
#include "ui/Platform.hpp"
#include "ui/Sound.hpp"

namespace bitzkey::ui {

namespace {

// What an exemplar card can show: the living animal that stands out most by a statistic, highest, or
// lowest where `lowest`. A Mind statistic is an inborn temperament trait, a Body one a body trait, Home
// its home temperature, and a State one what it is now.
enum class StatKind { Mind, Body, Home, State };
enum StateStat { Age, Children, Generation, Hunger, Health, Lifespan, Burn, Stomach, Neurons, Herd, Changed };
struct ExemplarStat {
    const char* title;
    StatKind kind;
    int index;  // the trait, or the StateStat
    bool lowest;
};
constexpr std::array<ExemplarStat, 50> EXEMPLAR_STATS = {{
    {"SMARTEST", StatKind::Mind, Intellect, false}, {"MOST AGGRESSIVE", StatKind::Mind, Aggression, false},
    {"MOST AMOROUS", StatKind::Mind, Libido, false}, {"MOST SOCIABLE", StatKind::Mind, Sociability, false},
    {"MOST CURIOUS", StatKind::Mind, Curiosity, false}, {"MOST FEARFUL", StatKind::Mind, Fear, false},
    {"GREATEST APPETITE", StatKind::Mind, Appetite, false}, {"MOST PATIENT", StatKind::Mind, Patience, false},
    {"MOST EMPATHETIC", StatKind::Mind, Empathy, false}, {"MOST TOLERANT", StatKind::Mind, Tolerance, false},
    {"BEST MEMORY", StatKind::Mind, Memory, false}, {"MOST RESILIENT", StatKind::Mind, Resilience, false},
    {"MOODIEST", StatKind::Mind, Moodiness, false}, {"MOST LOYAL", StatKind::Mind, Loyalty, false},
    {"MOST DOMINANT", StatKind::Mind, Dominance, false}, {"MOST TRUSTING", StatKind::Mind, Trust, false},
    {"MOST CLANNISH", StatKind::Mind, Kinship, false},
    {"SIMPLEST", StatKind::Mind, Intellect, true}, {"GENTLEST", StatKind::Mind, Aggression, true},
    {"BRAVEST", StatKind::Mind, Fear, true}, {"MOST SOLITARY", StatKind::Mind, Sociability, true},
    {"LARGEST", StatKind::Body, Size, false}, {"SMALLEST", StatKind::Body, Size, true},
    {"STRONGEST", StatKind::Body, Strength, false}, {"BEST ARMOURED", StatKind::Body, Armour, false},
    {"BEST ARMED", StatKind::Body, Weapons, false}, {"FASTEST", StatKind::Body, Speed, false},
    {"SLOWEST", StatKind::Body, Speed, true}, {"SHARPEST-EYED", StatKind::Body, Sight, false},
    {"MOST FERTILE", StatKind::Body, Fertility, false}, {"BIGGEST LITTERS", StatKind::Body, Litter, false},
    {"BEST SCAVENGER", StatKind::Body, Carrion, false},
    {"HOTTEST HOME", StatKind::Home, 0, true}, {"COLDEST HOME", StatKind::Home, 0, false},
    {"OLDEST", StatKind::State, Age, false}, {"YOUNGEST", StatKind::State, Age, true},
    {"MOST CHILDREN", StatKind::State, Children, false}, {"LATEST GENERATION", StatKind::State, Generation, false},
    {"BEST FED", StatKind::State, Hunger, true}, {"HUNGRIEST", StatKind::State, Hunger, false},
    {"HEALTHIEST", StatKind::State, Health, false}, {"MOST WOUNDED", StatKind::State, Health, true},
    {"LONGEST LIFESPAN", StatKind::State, Lifespan, false}, {"SHORTEST LIFESPAN", StatKind::State, Lifespan, true},
    {"FASTEST METABOLISM", StatKind::State, Burn, false}, {"SLOWEST METABOLISM", StatKind::State, Burn, true},
    {"BIGGEST STOMACH", StatKind::State, Stomach, false}, {"MOST NEURONS", StatKind::State, Neurons, false},
    {"MOST HERD-MINDED", StatKind::State, Herd, false}, {"MOST CHANGED BY EXPERIENCE", StatKind::State, Changed, false},
}};
// The statistic each card shows, left column then right, top to bottom; changed from a card's title,
// and kept for the rest of the session.
// SMARTEST, LARGEST, OLDEST, MOST CHILDREN, LATEST GENERATION; STRONGEST, FASTEST, BEST ARMOURED, MOST FERTILE, BEST FED
std::array<int, 10> exemplar_choices = {0, 21, 34, 36, 37, 23, 26, 24, 29, 38};
constexpr std::array<const char*, 4> HOMES = {"hot", "medium", "cold", "very cold"};
constexpr int MENU_ROW = 20, MENU_COLUMN = 200;  // an exemplar menu's rows and columns, in design pixels

double exemplar_value(const Bitzkey& agent, const ExemplarStat& stat) {
    switch (stat.kind) {
        case StatKind::Mind: return agent.inborn[stat.index];
        case StatKind::Body: return agent.body[stat.index];
        case StatKind::Home: return decode_climate(agent.dna).temperature;
        case StatKind::State: break;
    }
    switch (stat.index) {
        case Age: return agent.age;
        case Children: return agent.children;
        case Generation: return agent.generation;
        case Hunger: return agent.hunger;
        case Health: return agent.health / agent.max_health;
        case Lifespan: return agent.lifespan;
        case Burn: return agent.burn;
        case Stomach: return agent.stomach;
        case Neurons: return agent.brain ? agent.brain->depth() * agent.brain->width() : 0;  // in its hidden layers
        case Herd: return agent.herd_instinct();
        default: {  // how far experience has moved its temperament from what it was born with
            std::vector<double> shifts;
            for (int trait = 0; trait < TEMPERAMENT_COUNT; ++trait) shifts.push_back(std::abs(agent.mind[trait] - agent.inborn[trait]));
            return py_sum(shifts);
        }
    }
}

std::string decimals(const char* pattern, double value) {
    char text[48];
    std::snprintf(text, sizeof text, pattern, value);
    return text;
}

std::string exemplar_text(const Bitzkey& agent, const ExemplarStat& stat) {
    const double value = exemplar_value(agent, stat);
    const int whole = static_cast<int>(value);
    switch (stat.kind) {
        case StatKind::Mind: return std::string(TEMPERAMENT[static_cast<std::size_t>(stat.index)]) + " " + std::to_string(whole);
        case StatKind::Body: return std::string(BODY_TRAITS[static_cast<std::size_t>(stat.index)]) + " " + std::to_string(whole);
        case StatKind::Home: return std::string("home ") + HOMES[static_cast<std::size_t>(whole)];
        case StatKind::State: break;
    }
    switch (stat.index) {
        case Age: return "age " + std::to_string(whole);
        case Children: return std::to_string(whole) + " children";
        case Generation: return "generation " + std::to_string(whole);
        case Hunger: return "hunger " + std::to_string(whole) + "%";
        case Health: return "health " + std::to_string(static_cast<int>(value * 100)) + "%";
        case Lifespan: return "lifespan " + std::to_string(whole) + " turns";
        case Burn: return decimals("burn %.2f", value);
        case Stomach: return decimals("stomach %.2f", value);
        case Neurons: return std::to_string(whole) + " neurons";
        case Herd: return decimals("herd instinct %.2f", value);
        default: return decimals("changed %.1f", value);
    }
}
constexpr int EXEMPLAR_WIDTH = 170;
constexpr int MAP_DRAG_THRESHOLD = 5;  // design pixels a press must move on the map to draw a marquee rather than click  // each column of exemplars, in design pixels

}  // namespace

namespace {

// Seconds between turns at each speed; 0 runs as many turns as fit in a frame.
// Each speed twice the last; MAX is 128x, as fast as the turns can be simulated, 25 ms a frame at most.
constexpr std::array<double, 8> TURN_INTERVALS = {0.24, 0.12, 0.06, 0.03, 0.015, 0.0075, 0.00375, 0.001875};
constexpr std::array<const char*, 8> SPEED_LABELS = {"1x", "2x", "4x", "8x", "16x", "32x", "64x", "MAX"};
constexpr Uint32 FRAME_MS = 33;      // about 30 frames a second
constexpr Uint32 MAX_TURN_MS = 25;   // at full speed, the most of a frame spent simulating
constexpr int INSIGHTS_TOP = 290;    // the insights panel's top, in design pixels: below the population
constexpr double MAP_ZOOM_STEP = 1.25;  // each wheel notch zooms the map in (or out) by this much
constexpr double MAP_ZOOM_MAX = 12.0;   // the closest the map zooms in, times its whole-map size
// The Bitzkeys' calls are heard zoomed in this close or closer, quietly at first, louder closer still, and the
// larger the caller, the louder: CALL_VOLUME the loudest, from the largest, zoomed in all the way.
constexpr double CALL_HEARING_ZOOM = 4.0;
constexpr double CALL_VOLUME = 0.35;
// The globe: its radius this share of the view's smaller side at no zoom, zooming in to GLOBE_ZOOM_MAX times; the map
// drawn onto it from a picture about GLOBE_TEXTURE pixels across; and a stack's Bitzkeys each STACK_SPACING of the
// one below's radius above it, so its face shows.
constexpr double GLOBE_SHARE = 0.46;
constexpr double GLOBE_ZOOM_MAX = 8.0;
constexpr int GLOBE_TEXTURE = 1600;
constexpr double GLOBE_HEARING_ZOOM = 3.0;  // the globe zoomed in this far or more, calls are heard
// Sunlight (see sun_at): by night the land keeps NIGHT_LIGHT of its light on the globe, and on the map is veiled
// NIGHT_DARK (of 255) in NIGHT_TINT, its blue; dawn and dusk warm it up to TWILIGHT_GLOW. Shadows fall SHADOW_ALPHA dark
// in full day; a ridge stands RIDGE_TALL of a square high and a thicket THICKET_TALL. A fire lights the ground round it
// by night, FIRE_GLOW squares out, FIRE_GLOW_STRENGTH at most, in FIRELIGHT.
constexpr double NIGHT_LIGHT = 0.3, NIGHT_DARK = 150, TWILIGHT_GLOW = 46, SHADOW_ALPHA = 105, RIDGE_TALL = 0.6, THICKET_TALL = 0.3;
constexpr Color NIGHT_TINT{10, 16, 46};
constexpr double FIRE_GLOW = 2.5, FIRE_GLOW_STRENGTH = 0.5;
constexpr Color FIRELIGHT{255, 150, 60};

namespace {

// A shadow's outline: from a foot at (x0, y0) to (x1, y1), `half` wide each side, rounded at both ends.
std::vector<std::pair<int, int>> capsule(double x0, double y0, double x1, double y1, double half) {
    const double base = (x1 != x0 || y1 != y0) ? std::atan2(y1 - y0, x1 - x0) : 0.0;
    std::vector<std::pair<int, int>> corners;
    for (const auto& [x, y, from] : {std::tuple{x1, y1, base - std::numbers::pi / 2}, std::tuple{x0, y0, base + std::numbers::pi / 2}}) {
        for (int step = 0; step <= 6; ++step) {
            const double angle = from + std::numbers::pi * step / 6;
            corners.push_back({static_cast<int>(std::lround(x + half * std::cos(angle))), static_cast<int>(std::lround(y + half * std::sin(angle)))});
        }
    }
    return corners;
}

// A square block's shadow: the square, `half` each way from its middle, swept along (way_x, way_y).
std::vector<std::pair<int, int>> swept_square(double mid_x, double mid_y, double half, double way_x, double way_y) {
    std::vector<std::pair<double, double>> points;
    for (const double shift : {0.0, 1.0}) {
        for (const auto& [sx, sy] : {std::pair{-1, -1}, std::pair{1, -1}, std::pair{1, 1}, std::pair{-1, 1}}) points.push_back({mid_x + sx * half + way_x * shift, mid_y + sy * half + way_y * shift});
    }
    std::sort(points.begin(), points.end());
    const auto turn = [](const auto& o, const auto& a, const auto& b) { return (a.first - o.first) * (b.second - o.second) - (a.second - o.second) * (b.first - o.first); };
    std::vector<std::pair<double, double>> hull;
    for (int pass = 0; pass < 2; ++pass) {  // the lower and upper halves of its outline
        const std::size_t start = hull.size();
        for (const auto& point : points) {
            while (hull.size() >= start + 2 && turn(hull[hull.size() - 2], hull.back(), point) <= 0) hull.pop_back();
            hull.push_back(point);
        }
        hull.pop_back();
        std::reverse(points.begin(), points.end());
    }
    std::vector<std::pair<int, int>> corners;
    for (const auto& [x, y] : hull) corners.push_back({static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y))});
    return corners;
}

// A picture drawn on a cleared surface (premultiplied), dimmed and cooled toward night as the daylight there.
void dim_picture(SDL_Surface* picture, double day) {
    if (day >= 0.999) return;
    const double keep = NIGHT_LIGHT + (1 - NIGHT_LIGHT) * day, blue = std::min(1.0, keep + (1 - keep) * 0.35);
    SDL_LockSurface(picture);
    for (int y = 0; y < picture->h; ++y) {
        auto* row = reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(picture->pixels) + y * picture->pitch);
        for (int x = 0; x < picture->w; ++x) {
            const std::uint32_t pixel = row[x];
            if (!(pixel >> 24)) continue;
            const auto part = [&](int shift, double by) { return static_cast<std::uint32_t>(((pixel >> shift) & 0xFF) * by); };
            row[x] = (pixel & 0xFF000000u) | (part(16, keep) << 16) | (part(8, keep) << 8) | part(0, blue);
        }
    }
    SDL_UnlockSurface(picture);
}

}  // namespace
constexpr double STACK_SPACING = 0.7;
// The level of detail: zoomed out all the way, only the largest Bitzkeys (size 7) are drawn, and each step in shows
// the next size down, until from ALL_SIZES_AT of the way in (on the wheel's scale) every size shows. The one chosen,
// those picked and those to export are drawn whatever their size.
constexpr double ALL_SIZES_AT = 0.85;
constexpr const char* TOO_FAR = "Zoomed out too far to see anybody";

// The smallest size drawn at `zoom`, between `least` (all the way out) and `most` (all the way in).
int smallest_shown(double zoom, double least, double most) {
    const double inward = std::log(zoom / least) / std::log(most / least);  // 0 all the way out, 1 all the way in
    return std::clamp(static_cast<int>(std::ceil(TRAIT_MAX * (1 - inward / ALL_SIZES_AT) - 1e-9)), 0, TRAIT_MAX);
}
constexpr double TRAIL_OPACITY = 0.5;   // how faintly a Bitzkey shows on each cell it passed through this turn

std::string format(const char* pattern, auto... values) {
    char buffer[512];
    std::snprintf(buffer, sizeof buffer, pattern, values...);
    return buffer;
}

std::string upper(std::string_view text) {
    std::string result(text);
    for (char& c : result) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return result;
}

std::string plural(std::size_t count, const char* word = "Bitzkey") {
    return std::to_string(count) + " " + word + (count != 1 ? "s" : "");
}

nlohmann::ordered_json genome_only(Dna dna) { return genome_record(dna); }

}  // namespace

App::App(Window& window, Simulation::Settings settings, net::Pool& pool, net::Worker& worker, std::unique_ptr<Simulation> loaded,
         net::ProbeServer* probe)
    : window_(window), settings_(std::move(settings)), pool_(pool), worker_(worker), probe_(probe) {
    if (loaded) {
        simulation_ = std::move(loaded);
        pool_.adopt(*simulation_);
        if (probe_) probe_->attach(*simulation_);
    } else {
        new_world();
    }
}

App::~App() {
    if (probe_) probe_->detach();  // looks waiting fail, as the world goes
}

// How large the selected Bitzkeys' sights are now: from their size to twice it and back, every RETICLE_PULSE_MS,
// paused or not.
double reticle_pulse() {
    constexpr double RETICLE_PULSE_MS = 2000;
    return 1.5 - 0.5 * std::cos(2 * 3.14159265358979323846 * SDL_GetTicks() / RETICLE_PULSE_MS);
}

void App::new_world() {
    if (probe_) probe_->detach();  // from the world before, if there was one
    simulation_ = std::make_unique<Simulation>(settings_);
    pool_.adopt(*simulation_);  // its brains shared with the workers, if any are listed
    if (probe_) probe_->attach(*simulation_);
}

App::Result App::run() {
    Uint32 last = SDL_GetTicks();
    while (true) {
        const Uint32 frame_start = SDL_GetTicks();
        const double seconds = (frame_start - last) / 1000.0;
        last = frame_start;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            window_.handle(event);
            if (event.type == SDL_QUIT) return Result::Quit;
            if (report_) {
                if (report_->handle(event, window_.width(), window_.height())) {
                    report_.reset();
                    if (report_resumes_ && !simulation_->ended()) playing_ = true;  // paused only to look
                    report_resumes_ = false;
                }
            } else if (dialog_) {
                if (const auto choice = dialog_->handle(event, window_.width(), window_.height())) {
                    Dialog current = *dialog_;
                    if (answer(*choice)) {
                        leave(std::move(current));
                        return Result::Configure;
                    }
                }
            } else if (!deploying_.empty() && !show_census_ && deploy_event(event)) {
                // deploying from the catalog
            } else if (!show_census_ && square_event(event)) {
                // a name in the square popup
            } else if (event.type == SDL_KEYDOWN) {
                const SDL_Keycode key = event.key.keysym.sym;
                if (key == SDLK_ESCAPE && exemplar_menu_) {
                    exemplar_menu_.reset();  // just closes the menu
                } else if (key == SDLK_ESCAPE) {
                    if (show_census_) {
                        if (leave_graph()) return Result::Configure;
                    } else {
                        ask_to_leave();
                    }
                } else if (key == SDLK_F8) {
                    COLOUR_BLIND_SAFE = !COLOUR_BLIND_SAFE;  // colour-blind safe genome colours
                } else if (key == SDLK_TAB && !show_census_) {
                    step_selection((SDL_GetModState() & KMOD_SHIFT) ? -1 : 1);  // the keyboard's way through the Bitzkeys
                } else if (key == SDLK_F9) {
                    UI.next_text_size();  // larger text: 100, 125, 150, 200%
                } else if (key == SDLK_F11) {
                    window_.toggle_fullscreen();
                } else if (key == SDLK_SPACE) {
                    if (simulation_->ended()) say(end_note());
                    else playing_ = !playing_;
                } else if (key == SDLK_RIGHT) {
                    playing_ = false;
                    simulation_->advance();
                } else if (key == SDLK_EQUALS || key == SDLK_PLUS || key == SDLK_KP_PLUS) {
                    speed_ = std::min(speed_ + 1, static_cast<int>(TURN_INTERVALS.size()) - 1);
                    say(std::string("Speed ") + SPEED_LABELS[static_cast<std::size_t>(speed_)] + ".");
                } else if (key == SDLK_MINUS || key == SDLK_KP_MINUS) {
                    speed_ = std::max(speed_ - 1, 0);
                    say(std::string("Speed ") + SPEED_LABELS[static_cast<std::size_t>(speed_)] + ".");
                } else if (key == SDLK_r) {
                    new_world();
                    selected_id_.reset();
                    graph_.reset();
                } else if (key == SDLK_i) {
                    show_insights_ = !show_insights_;
                } else if (key == SDLK_b) {
                    save_report();
                } else if (key == SDLK_g) {
                    if (!show_census_) show_census_ = true;
                    else if (leave_graph()) return Result::Configure;
                } else if (key == SDLK_TAB && show_census_) {
                    graph_.switch_part();
                } else if (key == SDLK_x && show_census_) {  // the graph begun afresh from now, the world running on
                    simulation_->restart_census();
                    graph_.reset();
                    say(format("Graph restarted from turn %d.", simulation_->turn()));
                } else if (key == SDLK_c) {
                    if (show_census_) export_graph(false);
                    else copy_selected();
                } else if (key == SDLK_s && show_census_) {
                    export_graph(true);
                } else if (key == SDLK_a && !show_census_) {
                    toggle_export();
                } else if (key == SDLK_e) {
                    open_export_dialog();
                } else if (key == SDLK_k) {
                    if (show_census_) catalog_picked();
                    else catalog_selected();
                } else if (key == SDLK_z && show_census_) {
                    graph_.unzoom();  // the whole run, its whole height
                } else if (key == SDLK_h) {
                    hud_hidden_ = !hud_hidden_;  // the map or globe alone, filling the window, or everything again
                } else if (key == SDLK_z && globe_) {
                    globe_zoom_ = 1.0;  // the whole globe again
                } else if (key == SDLK_z) {
                    map_zoom_ = 1.0;  // the whole map again
                    map_centre_.reset();
                }
            } else if (show_insights_ && !show_census_ && scroll_event(event)) {
                // the insights panel scrolled
            } else if (!show_census_ && map_event(event)) {
                // the map zoomed or panned
            } else if (show_census_ && (event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP ||
                                        event.type == SDL_MOUSEMOTION || event.type == SDL_MOUSEWHEEL)) {
                const ColourGraph::Action action = graph_.handle(event);
                if (action == ColourGraph::Action::Map) close_graph();  // at the run's end, to look over the map
                else if (action == ColourGraph::Action::Catalog) catalog_picked();
                else if (action == ColourGraph::Action::Open) browse_catalog();
                else if (action == ColourGraph::Action::Renew) {
                    if (renew()) return Result::Renew;
                }
                else if (action != ColourGraph::Action::None) export_graph(action == ColourGraph::Action::Save);
            } else if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
                Canvas canvas = window_.frame();
                if (language_menu_.click(event.button.x, event.button.y)) {
                    // the language menu opened, closed or chose
                } else if (!hud_hidden_ && !exemplar_menu_ && map_button_.contains(event.button.x, event.button.y)) {
                    globe_ = blind_ = false;
                } else if (!hud_hidden_ && !exemplar_menu_ && globe_button_.contains(event.button.x, event.button.y)) {
                    globe_ = true;
                    blind_ = false;
                } else if (!hud_hidden_ && !exemplar_menu_ && blind_button_.contains(event.button.x, event.button.y)) {
                    blind_ = true;
                    graph_.select_all({});  // nothing to pick from, and nothing picked
                    selected_id_.reset();
                } else if (!hud_hidden_ && !exemplar_menu_ && lod_button_.contains(event.button.x, event.button.y)) {
                    lod_ = !lod_;
                } else if (!hud_hidden_ && !exemplar_menu_ && lands_button_.contains(event.button.x, event.button.y)) {
                    lands_ = !lands_;
                } else if (!hud_hidden_ && !exemplar_menu_ && std::any_of(species_buttons_.begin(), species_buttons_.end(), [&](const Rect& button) {
                               return button.contains(event.button.x, event.button.y);
                           })) {
                    for (std::size_t kind = 0; kind < species_buttons_.size(); ++kind) {
                        if (species_buttons_[kind].contains(event.button.x, event.button.y)) species_shown_[kind] = !species_shown_[kind];
                    }
                } else if (!hud_hidden_ && !exemplar_menu_ && std::any_of(terrain_buttons_.begin(), terrain_buttons_.end(), [&](const Rect& button) {
                               return button.contains(event.button.x, event.button.y);
                           })) {
                    for (std::size_t kind = 0; kind < terrain_buttons_.size(); ++kind) {
                        if (terrain_buttons_[kind].contains(event.button.x, event.button.y)) terrain_shown_[kind] = !terrain_shown_[kind];
                    }
                } else if (globe_ && !blind_ && map_view(canvas).first.contains(event.button.x, event.button.y)) {
                    pick_on_globe(event.button.x, event.button.y);  // a click picks the Bitzkey there; the right button turns it
                } else if (!exemplar_menu_ && workers_button_.contains(event.button.x, event.button.y)) {
                    if (open_workers()) return Result::Worker;
                } else if (blind_ && map_view(canvas).first.contains(event.button.x, event.button.y)) {
                    // no map: nothing there to pick
                } else if (!exemplar_menu_ && map_view(canvas).first.contains(event.button.x, event.button.y)) {
                    marquee_from_ = std::tuple{event.button.x, event.button.y, (SDL_GetModState() & KMOD_CTRL) != 0};
                } else {
                    click(event.button.x, event.button.y);
                }
            } else if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT && marquee_from_) {
                const auto [start_x, start_y, adding] = *marquee_from_;
                marquee_from_.reset();
                pick_on_map(start_x, start_y, event.button.x, event.button.y, adding);
            }
        }
        tick(seconds);
        if (probe_) probe_->serve(*simulation_);  // between turns: the probe's looks at the world
        Canvas canvas = window_.frame();
        draw(canvas);
        window_.present();
        const Uint32 spent = SDL_GetTicks() - frame_start;
        if (spent < FRAME_MS) SDL_Delay(FRAME_MS - spent);
    }
}

void App::tick(double seconds) {
    // While playing, advance at the chosen speed, and stop to show the graph once the run has ended.
    elapsed_ = std::min(elapsed_ + seconds, TURN_INTERVALS.front() + 0.01);  // time paused isn't made up for
    pool_.tend(*simulation_);  // workers come and go, paused or not
    if (!playing_ || dialog_ || report_) return;
    if (simulation_->ended()) {
        finish();
        return;
    }
    const double interval = TURN_INTERVALS[static_cast<std::size_t>(speed_)];
    struct Glide {  // the sun's place between turns, once the turns due are taken
        App& app;
        double interval;
        ~Glide() { app.sun_fraction_ = interval > 0 ? std::clamp(app.elapsed_ / interval, 0.0, 1.0) : 0.0; }
    } glide{*this, interval};
    if (interval > 0) {
        // As many turns as the time since the last calls for (32x and 64x need several a frame), but
        // never more than MAX_TURN_MS of them: a world too big to keep up runs as fast as it can.
        const Uint32 start = SDL_GetTicks();
        while (elapsed_ >= interval && !simulation_->ended()) {
            elapsed_ -= interval;
            simulation_->advance();
            if (SDL_GetTicks() - start >= MAX_TURN_MS) {
                elapsed_ = 0;  // behind: start afresh rather than racing to catch up
                break;
            }
        }
    } else {
        const Uint32 start = SDL_GetTicks();
        do {
            simulation_->advance();
        } while (!simulation_->ended() && SDL_GetTicks() - start < MAX_TURN_MS);
    }
    if (simulation_->ended()) finish();
}

std::string App::end_note() const {
    const std::string cause = simulation_->end_reason() == EndReason::Extinct ? "every animal has died"
                                                                              : "the world is full, with no cell left free";
    return format("The simulation ended at turn %d: %s.", simulation_->turn(), cause.c_str());
}

void App::finish() {
    playing_ = false;
    show_census_ = true;
    say(end_note());
}

void App::click(int x, int y) {
    if (exemplar_menu_) {  // a click picks a statistic or closes the menu
        for (const auto& [item, stat] : menu_items_) {
            if (item.contains(x, y)) exemplar_choices[static_cast<std::size_t>(*exemplar_menu_)] = stat;
        }
        exemplar_menu_.reset();
        return;
    }
    for (std::size_t slot = 0; slot < exemplar_titles_.size(); ++slot) {
        if (exemplar_titles_[slot].contains(x, y)) {
            exemplar_menu_ = static_cast<int>(slot);
            return;
        }
    }
    for (const auto& [box, identifier] : herd_flags_) {
        if (box.contains(x, y)) {
            select_herd(identifier);
            return;
        }
    }
    for (const auto& [box, identifier] : leader_chips_) {
        if (box.contains(x, y)) {
            select(identifier);
            return;
        }
    }
    if (deaths_button_ && deaths_button_->contains(x, y)) {
        open_death_report();
    } else if (brains_button_ && brains_button_->contains(x, y)) {
        inspect_brains();
    } else if (add_button_ && add_button_->contains(x, y)) {
        toggle_export();
    } else if (catalog_button_ && catalog_button_->contains(x, y)) {
        catalog_selected();
    } else if (export_button_.contains(x, y)) {
        open_export_dialog();
    } else if (open_button_.contains(x, y)) {
        browse_catalog();
    } else if (advanced_button_.contains(x, y)) {
        edit_rules();
    } else if (save_button_.contains(x, y)) {
        if (save_world() && !simulation_->ended()) playing_ = true;  // saved: it plays on
    } else if (const auto card = std::find_if(exemplar_cards_.begin(), exemplar_cards_.end(),
                                              [&](const auto& entry) { return entry.first.contains(x, y); });
               card != exemplar_cards_.end()) {
        select(card->second);
    } else {
        Canvas canvas = window_.frame();
        if (map_view(canvas).first.contains(x, y)) {  // a click on the map, pressed and let go at once
            pick_on_map(x, y, x, y, (SDL_GetModState() & KMOD_CTRL) != 0);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Dialogs and the export list

void App::open(const std::string& kind, Dialog dialog) {
    dialog_kind_ = kind;
    dialog_.emplace(std::move(dialog));
}

bool App::answer(const std::string& choice) {
    const std::string kind = dialog_kind_;
    dialog_.reset();
    if (kind == "leave") {
        if (choice == "save") return save_world();  // saved first; if that's cancelled or fails, it stays
        return choice == "leave";
    }
    if (choice == "save" || choice == "copy") {
        export_chosen(choice == "save");
    } else if (choice == "catalog") {
        catalog_export_list();
    } else if (choice == "clear") {
        const std::size_t count = export_list_.size();
        export_list_.clear();
        say("Cleared " + plural(count) + " from the export list.");
    }
    return false;
}

void App::leave(Dialog dialog) {
    // Say that it's leaving, then let the world go.
    dialog.start("leave", "Leaving, please be patient", "Cleaning up messy neural networks...");
    dialog_.emplace(std::move(dialog));
    playing_ = false;
    Canvas canvas = window_.frame();
    draw(canvas);
    window_.present();
    SDL_PumpEvents();
    if (probe_) probe_->detach();
    simulation_.reset();
}

bool App::leave_graph() {
    if (!simulation_->ended()) {
        close_graph();
        return false;
    }
    if (!export_list_.empty()) {
        ask_to_leave();
        return false;
    }
    leave(Dialog("Leaving this simulation", {}, {{"leave", "LEAVE"}}, "leave"));
    return true;
}

void App::ask_to_leave() {
    std::vector<std::string> lines = {"You'll return to the configuration panel to set up a new world.",
                                      "This world won't be kept unless you save it."};
    if (!export_list_.empty()) {
        lines.push_back(plural(export_list_.size()) + " added to export will be lost unless exported first.");
    }
    open("leave", Dialog("Leave this simulation?", lines, {{"stay", "STAY"}, {"save", "SAVE AND LEAVE"}, {"leave", "LEAVE"}}, "stay"));
}

bool App::save_world() {
    playing_ = false;
    const auto path = choose_world_save(data_dir() / "worlds", format("world-turn-%05d", simulation_->turn()) + std::string(WORLD_SUFFIX));
    if (!path) return false;
    say("Saving the world, please be patient...");
    Canvas canvas = window_.frame();
    draw(canvas);
    window_.present();
    SDL_PumpEvents();
    try {
        WorldFile::save(*simulation_, *path);
    } catch (const std::exception& error) {
        say("Couldn't save the world to " + utf8_name(*path) + ": " + error.what());
        return false;
    }
    say(format("Saved the world at turn %d to ", simulation_->turn()) + utf8_name(*path));
    return true;
}

void App::open_export_dialog() {
    const std::size_t count = export_list_.size();
    if (!count) {
        open("export", Dialog("Export all selected",
                              {"Nothing has been added to export yet.", "Select a Bitzkey and press ADD TO EXPORT (or A)."},
                              {{"close", "CLOSE"}}, "close"));
        return;
    }
    const int gone = chosen_records().second;
    std::vector<std::string> lines = {plural(count) + " added to export.",
                                      "The living export as they are now, with what they have learned since."};
    if (gone) lines.push_back(std::to_string(gone) + (gone != 1 ? " have" : " has") + " died; they export as they were when added.");
    lines.emplace_back("Save them to a file in exports/, copy them to the clipboard, or add them to the catalog.");
    open("export", Dialog("Export all selected", lines,
                          {{"clear", "CLEAR LIST"}, {"cancel", "CANCEL"}, {"catalog", "CATALOG"}, {"copy", "COPY"}, {"save", "SAVE FILE"}},
                          "cancel"));
}

Bitzkey* App::selected() const {
    if (!selected_id_) return nullptr;
    for (const auto& agent : simulation_->agents()) {
        if (agent->identifier == *selected_id_) return agent.get();
    }
    return nullptr;
}

void App::toggle_export() {
    simulation_->sync_brains();  // the brains as they now are, when they think on the GPUs
    Bitzkey* agent = selected();
    if (!agent) {
        say("Select a Bitzkey first, then add it to export.");
        return;
    }
    const auto found = std::find_if(export_list_.begin(), export_list_.end(),
                                    [agent](const ExportEntry& entry) { return entry.identifier == agent->identifier; });
    if (found != export_list_.end()) {
        export_list_.erase(found);
        say(format("Removed #%03d from the export list (%zu on it).", agent->identifier, export_list_.size()));
    } else {
        export_list_.push_back({agent->identifier, agent->dna, bitzkey_record(*agent)});
        say(format("Added #%03d to the export list (%zu on it).", agent->identifier, export_list_.size()));
    }
}

std::pair<std::vector<nlohmann::ordered_json>, int> App::chosen_records() const {
    simulation_->sync_brains();  // the brains as they now are, when they think on the GPUs
    // The living as they are now, the dead as they were when added (their brain is gone).
    std::unordered_map<int, const Bitzkey*> agents;
    for (const auto& agent : simulation_->agents()) agents[agent->identifier] = agent.get();
    std::vector<nlohmann::ordered_json> records;
    int gone = 0;
    for (const ExportEntry& entry : export_list_) {
        const auto found = agents.find(entry.identifier);
        if (found != agents.end() && found->second->alive() && found->second->dna == entry.dna) {
            records.push_back(bitzkey_record(*found->second));
        } else {
            records.push_back(entry.saved);
            ++gone;
        }
    }
    return {records, gone};
}

void App::add_to_catalog(const std::vector<nlohmann::ordered_json>& entries, const std::string& what, const std::string& skipped) {
    int added = 0;
    try {
        added = catalog::add(entries, catalog_path());
    } catch (const std::exception& error) {
        say(std::string("Couldn't add to the catalog: ") + error.what());
        return;
    }
    const int already = static_cast<int>(entries.size()) - added;
    std::string note = added ? "Added " + what + " to the catalog"
                             : std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(what[0])))) + what.substr(1) +
                                   " already in the catalog";
    if (added && already) note += " (" + std::to_string(already) + " already there)";
    say(note + "." + (skipped.empty() ? "" : " " + skipped));
}

void App::catalog_selected() {
    simulation_->sync_brains();  // the brains as they now are, when they think on the GPUs
    const Bitzkey* agent = selected();
    if (!agent || !agent->alive()) {
        say("Select a living Bitzkey first, then add it to the catalog.");
        return;
    }
    char name[16];
    std::snprintf(name, sizeof name, "#%03d", agent->identifier);
    add_to_catalog({catalog::entry_for(*agent, simulation_->turn())}, name);
}

void App::catalog_picked() {
    simulation_->sync_brains();  // the brains as they now are, when they think on the GPUs
    if (graph_.selection().empty()) {
        say("Pick Bitzkeys on the graph first, then add them to the catalog.");
        return;
    }
    std::unordered_map<int, const Bitzkey*> living;
    for (const Bitzkey* agent : simulation_->living()) living[agent->identifier] = agent;
    std::vector<nlohmann::ordered_json> entries;
    for (const int identifier : graph_.selection()) {  // in order of identifier, as the set keeps them
        const auto found = living.find(identifier);
        if (found != living.end()) entries.push_back(catalog::entry_for(*found->second, simulation_->turn()));
    }
    const int dead = static_cast<int>(graph_.selection().size() - entries.size());
    const std::string skipped = dead ? std::to_string(dead) + " dead left out: their brains are gone." : "";
    if (entries.empty()) {
        say("Only living Bitzkeys can be catalogued, with their brains; " + skipped);
        return;
    }
    add_to_catalog(entries, plural(entries.size()), skipped);
}

void App::edit_rules() {
    // Applied, they hold from this world's next turn, and for its restarts. Closing the window from there closes
    // the program. The world waits meanwhile, and plays on afterwards if it was playing.
    const bool was_playing = playing_;
    playing_ = false;
    const auto [outcome, changed] = AdvancedScreen(window_, rules::current(), true).run();
    playing_ = was_playing && !simulation_->ended();
    if (outcome == AdvancedScreen::Outcome::Quit) {
        SDL_Event quit{};
        quit.type = SDL_QUIT;
        SDL_PushEvent(&quit);
    } else if (outcome == AdvancedScreen::Outcome::Apply && changed) {
        rules::apply(*changed);
        simulation_->rules_changed();
        say(format("This world now plays by %zu rule%s changed from the defaults.", changed->size(),
                   changed->size() != 1 ? "s" : ""));
    }
}

bool App::open_workers() {
    // The world waits meanwhile; workers still join, and the brains are shared out. Closing the window from there
    // closes the program.
    const WorkersScreen::Outcome outcome = WorkersScreen(window_, pool_, worker_, simulation_.get()).run();
    if (outcome == WorkersScreen::Outcome::Quit) {
        SDL_Event quit{};
        quit.type = SDL_QUIT;
        SDL_PushEvent(&quit);
    }
    return outcome == WorkersScreen::Outcome::Worker;
}

void App::browse_catalog() {
    // The world waits meanwhile. DEPLOY closes it to paint the Bitzkeys chosen onto the map. Closing the window from
    // there closes the program.
    const auto [outcome, entries] = CatalogScreen(window_, true).run();
    if (outcome == CatalogScreen::Outcome::Quit) {
        SDL_Event quit{};
        quit.type = SDL_QUIT;
        SDL_PushEvent(&quit);
    } else if (outcome == CatalogScreen::Outcome::Deploy && !entries.empty()) {
        std::vector<Imported> bitzkeys;
        for (const catalog::Entry& entry : entries) bitzkeys.push_back(catalog::imported(entry));
        start_deploying(std::move(bitzkeys));
    }
}

namespace {
SDL_Cursor* system_cursor(SDL_SystemCursor which) {
    static std::map<SDL_SystemCursor, SDL_Cursor*> made;  // kept for the program's life
    SDL_Cursor*& cursor = made[which];
    if (!cursor) cursor = SDL_CreateSystemCursor(which);
    return cursor;
}
}  // namespace

void App::start_deploying(std::vector<Imported> bitzkeys) {
    show_census_ = false;
    const std::size_t count = bitzkeys.size();
    deploying_ = std::move(bitzkeys);
    painted_.reset();
    SDL_SetCursor(system_cursor(SDL_SYSTEM_CURSOR_CROSSHAIR));
    say(format("DEPLOY: click or drag on the map to place %d of %s.  RIGHT-CLICK or ESC  stop", DEPLOY_GROUP,
               count == 1 ? "it" : format("each of the %zu", count).c_str()));
}

void App::stop_deploying() {
    deploying_.clear();
    painted_.reset();
    SDL_SetCursor(system_cursor(SDL_SYSTEM_CURSOR_ARROW));
    say("Deploying stopped.");
}

bool App::deploy_event(const SDL_Event& event) {
    // A left press on the map places a group, and holding it, the drag paints another every DEPLOY_GROUP cells; a
    // right-click or ESC stops.
    if ((event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE) ||
        (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_RIGHT)) {
        stop_deploying();
        return true;
    }
    if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
        painted_.reset();
        return true;
    }
    const bool pressed = event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT;
    const bool painting = event.type == SDL_MOUSEMOTION && painted_;
    if (!pressed && !painting) return false;
    const auto cell = pressed ? cell_at(event.button.x, event.button.y) : cell_at(event.motion.x, event.motion.y);
    if (!cell) return !pressed;  // a press off the map works the rest of the screen
    if (painting && std::max(std::abs(cell->first - painted_->first), std::abs(cell->second - painted_->second)) < DEPLOY_GROUP) return true;
    painted_ = cell;
    const auto placed = simulation_->deploy(deploying_, cell->first, cell->second);
    say(format("Deployed %zu at (%d, %d).  RIGHT-CLICK or ESC  stop", placed.size(), cell->first, cell->second));
    return true;
}

bool App::square_event(const SDL_Event& event) {
    if (event.type == SDL_MOUSEMOTION) {
        if (!(square_panel_ && square_panel_->contains(event.motion.x, event.motion.y))) {
            const bool quiet = event.motion.state == 0 && !exemplar_menu_ && deploying_.empty();
            const auto cell = quiet ? cell_at(event.motion.x, event.motion.y) : std::nullopt;
            if (cell != square_) square_since_ = SDL_GetTicks();
            square_ = cell;
        }
        return false;
    }
    if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT && square_panel_ &&
        square_panel_->contains(event.button.x, event.button.y)) {
        for (const auto& [row, identifier] : square_rows_)
            if (row.contains(event.button.x, event.button.y)) select(identifier);
        for (const auto& [row, realm] : square_lands_)
            if (row.contains(event.button.x, event.button.y)) select_group(realm);
        return true;
    }
    return false;
}

constexpr std::uint32_t SQUARE_DELAY = 400;  // milliseconds on a square before its popup

void App::draw_square(Canvas& canvas) {
    square_panel_.reset();
    square_rows_.clear();
    square_lands_.clear();
    if (!square_ || show_census_ || dialog_ || report_ || SDL_GetTicks() - square_since_ < SQUARE_DELAY) return;
    std::vector<const Bitzkey*> here;
    int used = 0;
    for (const Bitzkey* agent : simulation_->living())
        if (agent->x == square_->first && agent->y == square_->second) {
            here.push_back(agent);
            used += agent->space();
        }
    const int tile_x = square_->first, tile_y = square_->second;
    const int zone = std::clamp(static_cast<int>(std::lround(simulation_->temperature(tile_y))), 0, static_cast<int>(HOMES.size()) - 1);
    std::vector<std::string> notes{format("WEATHER: %s, %s", HOMES[static_cast<std::size_t>(zone)], std::string(SEASONS[static_cast<std::size_t>(season(simulation_->turn()))]).c_str())};
    if (simulation_->shelter_at(tile_x, tile_y)) notes.push_back(simulation_->ridge_at(tile_x, tile_y) ? "CAVE" : "SHELTER");
    if (simulation_->ridge_at(tile_x, tile_y)) notes.push_back("RIDGE");
    if (simulation_->thicket_at(tile_x, tile_y)) notes.push_back("THICKET");
    if (simulation_->road_at(tile_x, tile_y)) notes.push_back("ROAD");
    else if (simulation_->site_at(tile_x, tile_y)) notes.push_back(format("SHELTER SITE %d/%d", simulation_->site_at(tile_x, tile_y), SHELTER_UNITS));
    if (simulation_->fire_at(tile_x, tile_y) > simulation_->turn()) notes.push_back(format("FIRE: %d TURNS LEFT", simulation_->fire_at(tile_x, tile_y) - simulation_->turn()));
    const auto pile = [&](PileKind kind) { return simulation_->pile_at(tile_x, tile_y, kind); };
    const int cooked = pile(CookedMeatPile) + pile(CookedFruitPile), gear = pile(BoneAxePile) + pile(ClubPile) + pile(StoneAxePile) + pile(BoneArmourPile) + pile(WoodArmourPile) + pile(BowPile);
    if (pile(MeatPile) + pile(FruitPile) + cooked) notes.push_back(format("MEAT %d  FRUIT %d  COOKED %d", pile(MeatPile), pile(FruitPile), cooked));
    if (pile(StonePile) + pile(BonePile) + pile(WoodPile) + gear) notes.push_back(format("STONE %d  BONE %d  WOOD %d  GEAR %d", pile(StonePile), pile(BonePile), pile(WoodPile), gear));
    std::vector<int> claimants;  // the groups claiming its land, each a row with its colour, to pick the group by
    if (const LandClaims* land = simulation_->claims_at(tile_x, tile_y)) {
        for (const Claim& claim : *land) {
            if (claim.realm >= 0 && simulation_->realms().contains(claim.realm)) claimants.push_back(claim.realm);
        }
    }
    const int claimed = static_cast<int>(claimants.size()) + (claimants.size() > 1 ? 1 : 0);  // and WAR, contested
    const Board board = board_geometry(canvas);
    const int row = UI(MENU_ROW), width = UI(230), lines = static_cast<int>(notes.size()) + 1 + claimed;
    Rect panel{static_cast<int>(board.rect.x + (square_->first + 1) * board.cell_width),  // touching the square, to reach it
               static_cast<int>(board.rect.y + square_->second * board.cell_height), width,
               (static_cast<int>(here.size()) + lines) * row + UI(8)};
    if (panel.right() > canvas.width() - UI(4)) panel.x = static_cast<int>(board.rect.x + square_->first * board.cell_width) - width;
    panel.y = std::max(UI(4), std::min(canvas.height() - panel.h - UI(4), panel.y));
    canvas.rect(panel, {27, 37, 37}, 0, UI(5));
    canvas.rect(panel, {131, 205, 143}, 1, UI(5));
    int mouse_x = 0, mouse_y = 0;
    SDL_GetMouseState(&mouse_x, &mouse_y);
    TTF_Font* small = UI.font(Face::Sans, 12);
    canvas.text(small, format("%s (%d, %d)   %d/%d SPACES", simulation_->sea(square_->first, square_->second) ? "SEA" : "SQUARE",
                              square_->first, square_->second, used, CELL_SPACE * (simulation_->shelter_at(tile_x, tile_y) ? 2 : 1)),
                {144, 170, 151}, panel.x + UI(10), panel.y + UI(6));
    for (std::size_t index = 0; index < notes.size(); ++index) {
        canvas.text(small, notes[index], {144, 170, 151}, panel.x + UI(10), panel.y + UI(6) + static_cast<int>(index + 1) * row);
    }
    constexpr std::array<const char*, 4> GROUPS = {"PLANTS", "GRAZERS", "OMNIVORES", "PREDATORS"};
    for (std::size_t index = 0; index < claimants.size(); ++index) {
        const Realm& realm = simulation_->realms().at(claimants[index]);
        const Rect item{panel.x + UI(4), panel.y + UI(4) + static_cast<int>(notes.size() + 1 + index) * row, width - UI(8), row};
        if (item.contains(mouse_x, mouse_y)) canvas.rect(item, {44, 57, 52}, 0, UI(3));
        const Rgb rgb = color_from_word(realm.ring);
        const Rect chip{item.x + UI(6), item.y + (row - UI(10)) / 2, UI(10), UI(10)};
        canvas.rect(chip, Color{static_cast<std::uint8_t>(rgb.r), static_cast<std::uint8_t>(rgb.g), static_cast<std::uint8_t>(rgb.b)}, 0, UI(2));
        canvas.rect(chip, {220, 229, 211}, 1, UI(2));
        canvas.text(small, format("LAND OF %s: %d STRONG", GROUPS[static_cast<std::size_t>(realm.species)], realm.members), {220, 229, 211},
                    chip.right() + UI(6), item.y + UI(2));
        square_lands_.push_back({item, claimants[index]});
    }
    if (claimants.size() > 1) {
        canvas.text(UI.font(Face::Sans, 12, true), "WAR", {220, 36, 36}, panel.x + UI(10),
                    panel.y + UI(6) + static_cast<int>(notes.size() + 1 + claimants.size()) * row);
    }
    for (std::size_t index = 0; index < here.size(); ++index) {
        const Bitzkey& agent = *here[index];
        const Rect item{panel.x + UI(4), panel.y + UI(4) + (static_cast<int>(index) + lines) * row, width - UI(8), row};
        if (item.contains(mouse_x, mouse_y)) canvas.rect(item, {44, 57, 52}, 0, UI(3));
        canvas.text(small, format("#%03d  %s   size %d  ·  %d spaces", agent.identifier,
                                  upper(species_name(agent.species)).c_str(), agent.body[Size], agent.space()),
                    agent.identifier == selected_id_ ? Color{131, 205, 143} : Color{220, 229, 211}, item.x + UI(6), item.y + UI(2));
        square_rows_.push_back({item, agent.identifier});
    }
    square_panel_ = panel;
}

std::optional<std::pair<int, int>> App::cell_at(int x, int y) {
    Canvas canvas = window_.frame();
    if (!map_view(canvas).first.contains(x, y)) return std::nullopt;
    const Board board = board_geometry(canvas);
    const int cell_x = static_cast<int>(std::floor((x - board.rect.x) / board.cell_width));
    const int cell_y = static_cast<int>(std::floor((y - board.rect.y) / board.cell_height));
    if (cell_x < 0 || cell_x >= simulation_->width() || cell_y < 0 || cell_y >= simulation_->height()) return std::nullopt;
    return std::pair{cell_x, cell_y};
}

void App::catalog_export_list() {
    simulation_->sync_brains();  // the brains as they now are, when they think on the GPUs
    std::unordered_map<int, const Bitzkey*> agents;
    for (const auto& agent : simulation_->agents()) agents[agent->identifier] = agent.get();
    std::vector<nlohmann::ordered_json> entries;
    for (const ExportEntry& entry : export_list_) {
        const auto found = agents.find(entry.identifier);
        if (found != agents.end() && found->second->alive() && found->second->dna == entry.dna) {
            entries.push_back(catalog::entry_for(*found->second, simulation_->turn()));
        } else {
            nlohmann::ordered_json saved = entry.saved;
            saved["catalog"] = {{"identifier", entry.identifier}};
            entries.push_back(std::move(saved));
        }
    }
    add_to_catalog(entries, plural(entries.size()) + " from the export list");
}

std::string App::save_export(const std::string& name, const std::string& text) {
    write_file(data_dir() / "exports" / name, text + "\n");
    return name;
}

void App::export_chosen(bool to_file) {
    const auto [records, gone] = chosen_records();
    std::string what = plural(records.size()) + " from the export list";
    if (gone) what += format(" (%d as they were when added)", gone);
    const std::string text = format_records(records);
    if (!to_file) {
        copy(text, what);
        return;
    }
    try {
        const std::string name = save_export(format("bitzkeys-turn-%05d-chosen-%zu.json", simulation_->turn(), records.size()), text);
        say("Saved " + what + " to exports/" + name);
    } catch (const std::exception& error) {
        say(std::string("Couldn't save: ") + error.what());
    }
}

void App::export_graph(bool to_file) {
    simulation_->sync_brains();  // the brains as they now are, when they think on the GPUs
    // The Bitzkeys selected in the colour graph, or everyone alive if none are. The living go with
    // brain and temperament; the dead keep no brain, and the long dead only their genome.
    const std::set<int>& chosen = graph_.selection();
    std::unordered_map<int, const Bitzkey*> agents;
    for (const auto& agent : simulation_->agents()) agents[agent->identifier] = agent.get();
    std::vector<nlohmann::ordered_json> records;
    int dead = 0;
    if (!chosen.empty()) {
        for (const int identifier : chosen) {
            const auto found = agents.find(identifier);
            if (found != agents.end()) {
                records.push_back(bitzkey_record(*found->second));
                dead += !found->second->alive();
            } else if (simulation_->remembered(identifier)) {
                records.push_back(genome_only(simulation_->lineage(identifier)));
                ++dead;
            }
        }
    } else {
        for (const Bitzkey* agent : simulation_->living()) records.push_back(bitzkey_record(*agent));
    }
    if (records.empty()) {
        say("Nobody is alive to export.");
        return;
    }
    std::string what = std::to_string(records.size()) + " " + (chosen.empty() ? "" : "selected ") + "Bitzkey" + (records.size() != 1 ? "s" : "");
    if (dead) what += format(" (%d dead, so without a brain)", dead);
    const std::string text = format_records(records);
    if (!to_file) {
        copy(text, what);
        return;
    }
    try {
        const std::string name = save_export(format("bitzkeys-turn-%05d-%s-%zu.json", simulation_->turn(),
                                                    chosen.empty() ? "alive" : "selected", records.size()), text);
        say("Saved " + what + " to exports/" + name);
    } catch (const std::exception& error) {
        say(std::string("Couldn't save: ") + error.what());
    }
}

void App::close_graph() {
    // The sidebar then shows no one Bitzkey, unless the pick is just the one it was showing.
    show_census_ = false;
    graph_.close_menu();
    const auto& picked = graph_.selection();
    if (!picked.empty() && !(selected_id_ && picked.size() == 1 && picked.contains(*selected_id_))) selected_id_.reset();
}

std::optional<int> App::living_at(int x, int y) {
    Canvas canvas = window_.frame();
    const Board board = board_geometry(canvas);
    if (!map_hits_.empty()) {  // as drawn, in rings: the one under the pointer, the last drawn on top, else the nearest
        std::optional<int> nearest;
        double nearest_distance = std::max<double>(UI(9), std::min(board.cell_width, board.cell_height) * 1.6);
        for (auto hit = map_hits_.rbegin(); hit != map_hits_.rend(); ++hit) {
            const auto [hx, hy, reach, identifier] = *hit;
            const double distance = std::hypot(x - hx, y - hy);
            if (distance <= reach) return board.rect.contains(x, y) ? std::optional<int>(identifier) : std::nullopt;
            if (distance < nearest_distance) {
                nearest = identifier;
                nearest_distance = distance;
            }
        }
        if (nearest) return board.rect.contains(x, y) ? nearest : std::nullopt;
        // none drawn near: one too small to draw at this zoom, by its square, as before
    }
    const Bitzkey* nearest = nullptr;
    double nearest_distance = std::numeric_limits<double>::infinity();
    for (const Bitzkey* agent : simulation_->living()) {
        const double px = board.rect.x + (agent->x + 0.5) * board.cell_width;
        const double py = board.rect.y + (agent->y + 0.5) * board.cell_height;
        const double distance = std::hypot(x - px, y - py);
        if (distance < nearest_distance) {
            nearest = agent;
            nearest_distance = distance;
        }
    }
    if (nearest && board.rect.contains(x, y) &&
        nearest_distance < std::max<double>(UI(9), std::min(board.cell_width, board.cell_height) * 1.6)) {
        return nearest->identifier;
    }
    return std::nullopt;
}

void App::pick_on_map(int start_x, int start_y, int end_x, int end_y, bool adding) {
    std::set<int> picked;
    if (std::max(std::abs(end_x - start_x), std::abs(end_y - start_y)) < UI(MAP_DRAG_THRESHOLD)) {
        const std::optional<int> hit = living_at(start_x, start_y);
        if (adding) {
            picked = graph_.selection();
            if (hit && !picked.erase(*hit)) picked.insert(*hit);
        } else if (hit) {
            picked.insert(*hit);
        }
    } else {
        Canvas canvas = window_.frame();
        const Board board = board_geometry(canvas);
        const Rect box{std::min(start_x, end_x), std::min(start_y, end_y), std::abs(end_x - start_x) + 1, std::abs(end_y - start_y) + 1};
        if (adding) picked = graph_.selection();
        if (!map_hits_.empty()) {  // as drawn, in rings
            for (const auto& [hx, hy, reach, identifier] : map_hits_) {
                if (box.contains(hx, hy)) picked.insert(identifier);
            }
        } else {
            for (const Bitzkey* agent : simulation_->living()) {
                const int px = static_cast<int>(board.rect.x + (agent->x + 0.5) * board.cell_width);
                const int py = static_cast<int>(board.rect.y + (agent->y + 0.5) * board.cell_height);
                if (box.contains(px, py)) picked.insert(agent->identifier);
            }
        }
    }
    graph_.select_all(picked);  // the map and the graph share one selection
    if (picked.size() == 1) {   // one picked shows in the inspector
        selected_id_ = *picked.begin();
        show_insights_ = false;
    } else {
        selected_id_.reset();
    }
}

void App::step_selection(int way) {
    // The next living Bitzkey by identifier after the one selected, or before it, round to the first.
    const auto living = simulation_->living();
    if (living.empty()) return;
    std::vector<int> identifiers;
    for (const Bitzkey* agent : living) identifiers.push_back(agent->identifier);
    std::sort(identifiers.begin(), identifiers.end());
    auto next = identifiers.begin();
    if (selected_id_) {
        if (way > 0) {
            next = std::upper_bound(identifiers.begin(), identifiers.end(), *selected_id_);
            if (next == identifiers.end()) next = identifiers.begin();
        } else {
            next = std::lower_bound(identifiers.begin(), identifiers.end(), *selected_id_);
            next = next == identifiers.begin() ? identifiers.end() - 1 : next - 1;
        }
    }
    select(*next);
}

void App::select_group(int realm) {
    std::set<int> picked;
    for (const Bitzkey* agent : simulation_->living()) {
        if (agent->realm == realm) picked.insert(agent->identifier);
    }
    graph_.select_all(picked);  // the map and the graph share one selection
    selected_id_ = picked.size() == 1 ? std::optional<int>(*picked.begin()) : std::nullopt;
    show_insights_ = false;
}

PortraitMarks App::marks_of(const Bitzkey& agent, bool wagon) const {
    PortraitMarks marks;
    if (agent.species == Species::Plant || !agent.alive()) return marks;
    if (const auto realm = simulation_->realms().find(agent.realm); agent.realm >= 0 && realm != simulation_->realms().end()) {
        marks.herd = to_color(color_from_word(realm->second.ring));
    }
    if (agent.follows >= 0 && agent.follows != agent.identifier) {
        if (const Bitzkey* leader = simulation_->find_agent(agent.follows); leader && leader->alive()) marks.leader = leader;
    }
    marks.wagon = wagon && agent.wagon >= 0;
    return marks;
}

void App::select_herd(int identifier) {
    const Bitzkey* agent = simulation_->find_agent(identifier);
    if (!agent || agent->realm < 0) return;
    std::set<int> herd;
    for (const Bitzkey* other : simulation_->living()) {
        if (other->realm == agent->realm) herd.insert(other->identifier);
    }
    graph_.select_all(herd);  // the map and the graph share one selection
    selected_id_ = identifier;  // it stays in the inspector
    show_insights_ = false;
    say(format("Selected its herd: %zu.", herd.size()));
}

void App::select(int identifier) {
    selected_id_ = identifier;
    graph_.select_only(identifier);  // the map and the graph share one selection
    show_insights_ = false;          // selecting shows the inspector
}

bool App::renew() {
    simulation_->sync_brains();  // the brains as they now are, when they think on the GPUs
    std::vector<const Bitzkey*> chosen;
    for (const Bitzkey* agent : simulation_->living()) {
        if (graph_.selection().contains(agent->identifier)) chosen.push_back(agent);
    }
    std::sort(chosen.begin(), chosen.end(), [](const Bitzkey* a, const Bitzkey* b) { return a->identifier < b->identifier; });
    if (chosen.empty()) {
        say("Pick living Bitzkeys on the graph first, then start a new world with them.");
        return false;
    }
    renewal_ = export_bitzkeys(chosen);
    copy(renewal_, plural(chosen.size()));
    leave(Dialog("Starting a new world", {}, {{"leave", "LEAVE"}}, "leave"));
    return true;
}

std::vector<App::Exemplar> App::exemplars() const {
    std::vector<const Bitzkey*> animals;
    for (const Bitzkey* agent : simulation_->living()) {
        if (agent->species != Species::Plant) animals.push_back(agent);
    }
    std::vector<Exemplar> found;
    for (const int choice : exemplar_choices) {  // ties go to the oldest, then the first born
        const ExemplarStat& stat = EXEMPLAR_STATS[static_cast<std::size_t>(choice)];
        const double sign = stat.lowest ? -1 : 1;
        const Bitzkey* best = nullptr;
        for (const Bitzkey* agent : animals) {
            if (!best || std::tuple{sign * exemplar_value(*agent, stat), agent->age, -agent->identifier} >
                             std::tuple{sign * exemplar_value(*best, stat), best->age, -best->identifier}) {
                best = agent;
            }
        }
        found.push_back({stat.title, best, best ? exemplar_text(*best, stat) : "none alive"});
    }
    return found;
}

Rect App::board_area(const Canvas& canvas) const {
    return {0, UI(62), canvas.width() - sidebar_width(canvas), canvas.height() - UI(140)};
}

std::pair<Rect, Rect> App::exemplar_columns(const Canvas& canvas) const {
    const Rect area = board_area(canvas);
    const int width = UI(EXEMPLAR_WIDTH);
    return {Rect{area.x + UI(16), area.y + UI(21), width, area.h - UI(42)},
            Rect{area.right() - UI(16) - width, area.y + UI(21), width, area.h - UI(42)}};
}

void App::draw_exemplar_menu(Canvas& canvas) {
    // The open card's statistics, beneath its title, in as many columns as the screen needs.
    menu_items_.clear();
    if (!exemplar_menu_ || *exemplar_menu_ >= static_cast<int>(exemplar_titles_.size())) return;
    const Rect& heading = exemplar_titles_[static_cast<std::size_t>(*exemplar_menu_)];
    const int row = UI(MENU_ROW), column = UI(MENU_COLUMN), count = static_cast<int>(EXEMPLAR_STATS.size());
    const int top = heading.bottom() + UI(2);
    int rows = std::max(1, std::min(count, (canvas.height() - top - UI(12)) / row));
    const int columns = (count + rows - 1) / rows;
    rows = (count + columns - 1) / columns;  // as even as the columns allow
    const int width = columns * column + UI(8);
    int left = *exemplar_menu_ < 5 ? heading.x : heading.right() - width;  // toward the map
    left = std::max(UI(4), std::min(canvas.width() - width - UI(4), left));
    const Rect panel{left, top, width, rows * row + UI(8)};
    canvas.rect(panel, {27, 37, 37}, 0, UI(5));
    canvas.rect(panel, {131, 205, 143}, 1, UI(5));
    int mouse_x = 0, mouse_y = 0;
    SDL_GetMouseState(&mouse_x, &mouse_y);
    TTF_Font* small = UI.font(Face::Sans, 12);
    const int current = exemplar_choices[static_cast<std::size_t>(*exemplar_menu_)];
    for (int stat = 0; stat < count; ++stat) {
        const Rect item{panel.x + UI(4) + stat / rows * column, panel.y + UI(4) + stat % rows * row, column, row};
        if (item.contains(mouse_x, mouse_y)) canvas.rect(item, {44, 57, 52}, 0, UI(3));
        canvas.text(small, EXEMPLAR_STATS[static_cast<std::size_t>(stat)].title,
                    stat == current ? Color{131, 205, 143} : Color{220, 229, 211}, item.x + UI(6), item.y + UI(2));
        menu_items_.push_back({item, stat});
    }
}

void App::draw_exemplars(Canvas& canvas) {
    // Five cards a side, evenly spaced, each the living animal that stands out in its way; a click selects it.
    exemplar_cards_.clear();
    herd_flags_.clear();  // drawn afresh each frame, with the cards and the panel
    leader_chips_.clear();
    exemplar_titles_.clear();
    const std::vector<Exemplar> found = exemplars();
    TTF_Font* small = UI.font(Face::Sans, 12);
    const int gap = UI(8);
    const auto [left, right] = exemplar_columns(canvas);
    for (int side = 0; side < 2; ++side) {
        const Rect& column = side ? right : left;
        const int height = (column.h - 4 * gap) / 5;
        for (int index = 0; index < 5; ++index) {
            const Exemplar& exemplar = found[static_cast<std::size_t>(side * 5 + index)];
            const Rect card{column.x, column.y + index * (height + gap), column.w, height};
            const bool chosen = exemplar.agent && selected_id_ && exemplar.agent->identifier == *selected_id_;
            canvas.rect(card, {27, 37, 37}, 0, UI(5));
            canvas.rect(card, chosen ? Color{238, 183, 110} : Color{54, 68, 62}, 1, UI(5));  // the selected one lit
            const Rect heading{card.x + UI(5), card.y + UI(5), card.w - UI(10), UI(22)};  // a menu of statistics
            canvas.rect(heading, {44, 57, 52}, 0, UI(4));
            if (exemplar_menu_ == static_cast<int>(exemplar_titles_.size())) canvas.rect(heading, {131, 205, 143}, 1, UI(4));
            canvas.text(small, fit(exemplar.title, heading.w - UI(26)), {220, 229, 211}, heading.x + UI(5), heading.y + UI(3));
            const int tx = heading.right() - UI(10), ty = heading.centery();
            canvas.polygon({{tx - UI(4), ty - UI(2)}, {tx + UI(4), ty - UI(2)}, {tx, ty + UI(3)}}, {220, 229, 211});
            exemplar_titles_.push_back(heading);
            tooltip(heading, "Choose the statistic this card shows: the Bitzkey that stands out most by it.");
            if (!exemplar.agent) {
                canvas.text(small, exemplar.said, {116, 139, 124}, card.x + UI(10), card.y + UI(28));
                continue;
            }
            const int radius = std::max(1, std::min(UI(16), height / 5));
            const int px = card.x + UI(10) + radius + RING_WIDTH, py = card.y + (height + UI(20)) / 2;
            const PortraitSpots spots = draw_portrait(canvas, *exemplar.agent, px, py, radius, RING_WIDTH, true, marks_of(*exemplar.agent));
            if (spots.flag) herd_flags_.emplace_back(*spots.flag, exemplar.agent->identifier);
            if (spots.leader) leader_chips_.emplace_back(*spots.leader, marks_of(*exemplar.agent).leader->identifier);
            const int x = px + radius + UI(12);
            const std::string id = format("#%03d", exemplar.agent->identifier);
            canvas.text(small, id, {231, 236, 222}, x, py - UI(24));
            if (exemplar.agent->leader && exemplar.agent->rank > 0) {  // and its title, in gold
                const std::string title = upper(tr(TITLES[static_cast<std::size_t>(std::clamp(exemplar.agent->rank, 0, MAX_RANK))]));
                canvas.text(small, fit(title, card.right() - x - Canvas::text_width(small, id) - UI(14)), {236, 190, 60},
                            x + Canvas::text_width(small, id) + UI(8), py - UI(24));
            }
            const std::string kind = tr(terrain_name(exemplar.agent->terrain)) + " " +  // its own line, so a long name fits
                                     tr(SPECIES[static_cast<std::size_t>(exemplar.agent->species)]);
            canvas.text(small, fit(kind, card.right() - x - UI(6)), {231, 236, 222}, x, py - UI(8));
            canvas.text(small, exemplar.said, {149, 170, 150}, x, py + UI(8));
            exemplar_cards_.push_back({card, exemplar.agent->identifier});
            tooltip(card, "The Bitzkey that stands out by this card's statistic. Click to select it.");
        }
    }
}

void App::save_report() {
    simulation_->sync_brains();  // the brains as they now are, when they think on the GPUs
    const auto alive = simulation_->living();
    const std::vector<const Bitzkey*> animals(alive.begin(), alive.end());
    const std::string name = format("brain-report-turn-%05d.txt", simulation_->turn());
    try {
        write_file(data_dir() / "reports" / name, brain_report(simulation_->turn(), animals, simulation_->insights()));
        say("Brain report saved to reports/" + name);
    } catch (const std::exception& error) {
        say(std::string("Couldn't save the report: ") + error.what());
    }
}

void App::say(const std::string& message) {
    message_ = message;
    message_until_ = SDL_GetTicks() + 5000;
}

void App::copy(const std::string& text, const std::string& what) {
    std::string error;
    if (set_clipboard_text(text, error)) say("Copied " + what + " to the clipboard.");
    else say("Couldn't copy " + what + " to the clipboard: " + error);
}

void App::copy_selected() {
    simulation_->sync_brains();  // the brains as they now are, when they think on the GPUs
    const Bitzkey* agent = selected();
    if (!agent) {
        say("Click a Bitzkey first, then press C to copy its genome.");
        return;
    }
    const std::vector<const Bitzkey*> one = {agent};
    copy(export_bitzkeys(one), format("#%03d's %s", agent->identifier, agent->brain ? "genome and brain" : "genome"));
}

double App::corpse_opacity(const Bitzkey& agent) const {
    if (!agent.died_turn) return 1.0;
    return std::max(0.0, 1 - static_cast<double>(simulation_->turn() - *agent.died_turn) / CORPSE_TURNS);
}

// ---------------------------------------------------------------------------------------------
// Drawing

int App::sidebar_width(const Canvas& canvas) const { return std::min(UI(340), std::max(UI(290), canvas.width() / 3)); }

namespace {
// The view's buttons and the filters' two rows above the map take this much of the board's height, in design pixels.
constexpr int FILTER_ROWS_HEIGHT = 63;

// The map below the rows of buttons: they take more than the board's margin.
Rect with_filter_rows(Rect view) {
    const int more = UI(FILTER_ROWS_HEIGHT) - UI(21);
    view.y += more;
    view.h -= more;
    return view;
}
}  // namespace

std::pair<Rect, double> App::map_view(const Canvas& canvas) const {
    // Between the exemplars; with the HUD hidden, the whole window.
    const Rect view = hud_hidden_ ? Rect{0, 0, canvas.width(), canvas.height()}.inflate(-UI(16), -UI(16))
                                  : with_filter_rows(board_area(canvas).inflate(-UI(42) - 2 * UI(EXEMPLAR_WIDTH + 16), -UI(42)));
    return {view, std::min(static_cast<double>(view.w) / simulation_->width(), static_cast<double>(view.h) / simulation_->height())};
}

std::pair<double, double> App::clamped_centre(std::pair<double, double> centre, const Rect& view, double scale) const {
    const auto clamp = [scale](double middle, int cells, int pixels) {
        const double half = pixels / 2.0 / scale;  // half the view, in cells
        return cells <= 2 * half ? cells / 2.0 : std::min(cells - half, std::max(half, middle));
    };
    return {clamp(centre.first, simulation_->width(), view.w), clamp(centre.second, simulation_->height(), view.h)};
}

App::Board App::board_geometry(const Canvas& canvas) const {
    const auto [view, fit] = map_view(canvas);
    const double scale = fit * map_zoom_;
    const auto [centre_x, centre_y] = clamped_centre(
        map_centre_.value_or(std::pair{simulation_->width() / 2.0, simulation_->height() / 2.0}), view, scale);
    const Rect board{static_cast<int>(py_round(view.centerx() - centre_x * scale)), static_cast<int>(py_round(view.centery() - centre_y * scale)),
                     static_cast<int>(py_round(scale * simulation_->width())), static_cast<int>(py_round(scale * simulation_->height()))};
    return {board, scale, scale};
}

bool App::map_event(const SDL_Event& event) {
    Canvas canvas = window_.frame();
    const auto [view, fit] = map_view(canvas);
    const std::pair<double, double> middle{simulation_->width() / 2.0, simulation_->height() / 2.0};
    if (globe_) return globe_event(event, view);
    if (event.type == SDL_MOUSEWHEEL) {
        int x = 0, y = 0;
        SDL_GetMouseState(&x, &y);
        if (!view.contains(x, y)) return false;
        const Board board = board_geometry(canvas);
        // The cell under the pointer stays put.
        const double cell_x = (x - board.rect.x) / board.cell_width, cell_y = (y - board.rect.y) / board.cell_height;
        map_zoom_ = std::max(1.0, std::min(MAP_ZOOM_MAX, map_zoom_ * std::pow(MAP_ZOOM_STEP, event.wheel.y)));
        const double scale = fit * map_zoom_;
        map_centre_ = clamped_centre({cell_x - (x - view.centerx()) / scale, cell_y - (y - view.centery()) / scale}, view, scale);
        return true;
    }
    const bool panning_button = event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP
                                    ? event.button.button == SDL_BUTTON_RIGHT || event.button.button == SDL_BUTTON_MIDDLE
                                    : false;
    if (event.type == SDL_MOUSEBUTTONDOWN && panning_button && view.contains(event.button.x, event.button.y)) {
        pan_from_ = std::pair{std::pair{event.button.x, event.button.y}, clamped_centre(map_centre_.value_or(middle), view, fit * map_zoom_)};
        return true;
    }
    if (event.type == SDL_MOUSEBUTTONUP && panning_button && pan_from_) {
        pan_from_.reset();
        return true;
    }
    if (event.type == SDL_MOUSEMOTION && pan_from_) {
        const auto [start, centre] = *pan_from_;
        const double scale = fit * map_zoom_;
        map_centre_ = clamped_centre({centre.first - (event.motion.x - start.first) / scale,
                                      centre.second - (event.motion.y - start.second) / scale}, view, scale);
        return true;
    }
    return false;
}

void App::draw_view_buttons(Canvas& canvas) {
    const Rect view = map_view(canvas).first;
    TTF_Font* font = UI.font(Face::Sans, 12, true);
    // Three rows above the map: the views, then the filters by species, then by terrain
    map_button_ = Rect{view.x, view.y - UI(FILTER_ROWS_HEIGHT), UI(56), UI(18)};
    globe_button_ = Rect{map_button_.right() + UI(6), map_button_.y, UI(64), UI(18)};
    blind_button_ = Rect{globe_button_.right() + UI(6), map_button_.y, UI(64), UI(18)};
    lod_button_ = Rect{blind_button_.right() + UI(18), map_button_.y, UI(104), UI(18)};
    lands_button_ = Rect{lod_button_.right() + UI(6), map_button_.y, Canvas::text_width(font, tr("LANDS")) + UI(16), UI(18)};
    const auto draw_button = [&](const Rect& button, const char* label, bool on) {
        canvas.rect(button, on ? Color{131, 205, 143} : Color{44, 57, 52}, 0, UI(4));
        canvas.label(font, label, on ? Color{19, 26, 27} : Color{220, 229, 211}, button);
    };
    for (const auto& [button, label, on] : {std::tuple{map_button_, "MAP", !globe_ && !blind_}, std::tuple{globe_button_, "GLOBE", globe_ && !blind_},
                                            std::tuple{blind_button_, "BLIND", blind_}, std::tuple{lod_button_, "LOD MANAGER", lod_},
                                            std::tuple{lands_button_, "LANDS", lands_}}) {
        draw_button(button, label, on);
    }
    tooltip(map_button_, "Show the world as a flat map. One of three views with GLOBE and BLIND: choosing one turns the others off.");
    tooltip(globe_button_, "Show the world as a globe: drag with the right button to turn it, and the wheel zooms. One of three views with MAP and BLIND: choosing one turns the others off.");
    tooltip(blind_button_, "Draw neither map nor globe, so the world runs faster. One of three views with MAP and GLOBE: choosing one turns the others off.");
    tooltip(lod_button_, "Toggle: level of detail. On, the smaller Bitzkeys are hidden when zoomed out; off, every size shows at any zoom. For the map and the globe alike.");
    tooltip(lands_button_, "Toggle: each colour group's land shaded in its colour on the map, and contested land marked WAR.");
    constexpr std::array<const char*, 4> SPECIES_LABELS = {"PLANTS", "GRAZERS", "OMNIVORES", "PREDATORS"};
    constexpr std::array<const char*, 4> TERRAIN_LABELS = {"TERRESTRIAL", "AQUATIC", "AVIAN", "AMPHIBIOUS"};
    for (const auto& [buttons, labels, shown, row] : {std::tuple{&species_buttons_, &SPECIES_LABELS, &species_shown_, 1},
                                                      std::tuple{&terrain_buttons_, &TERRAIN_LABELS, &terrain_shown_, 2}}) {
        int left = view.x;
        for (std::size_t kind = 0; kind < buttons->size(); ++kind) {  // each as wide as its label in the language shown
            (*buttons)[kind] = Rect{left, map_button_.y + row * UI(21), Canvas::text_width(font, tr((*labels)[kind])) + UI(16), UI(18)};
            draw_button((*buttons)[kind], (*labels)[kind], (*shown)[kind]);
            tooltip((*buttons)[kind], row == 1 ? "Toggle: show or hide this species on the map and globe. Works with the terrain filters below it: a Bitzkey shows only when both its species and its terrain are shown."
                                            : "Toggle: show or hide Bitzkeys of this terrain on the map and globe. Works with the species filters above it: a Bitzkey shows only when both its species and its terrain are shown.");
            left = (*buttons)[kind].right() + UI(6);
        }
    }
}

bool App::globe_event(const SDL_Event& event, const Rect& view) {
    if (event.type == SDL_MOUSEWHEEL) {
        int x = 0, y = 0;
        SDL_GetMouseState(&x, &y);
        if (!view.contains(x, y)) return false;
        globe_zoom_ = std::max(0.5, std::min(GLOBE_ZOOM_MAX, globe_zoom_ * std::pow(MAP_ZOOM_STEP, event.wheel.y)));
        return true;
    }
    const bool other_button = (event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP) &&
                              (event.button.button == SDL_BUTTON_RIGHT || event.button.button == SDL_BUTTON_MIDDLE);
    if (event.type == SDL_MOUSEBUTTONDOWN && other_button && view.contains(event.button.x, event.button.y)) {
        turn_from_ = std::tuple{event.button.x, event.button.y, globe_yaw_, globe_tilt_};
        return true;
    }
    if (event.type == SDL_MOUSEBUTTONUP && turn_from_) {
        turn_from_.reset();
        return true;
    }
    if (event.type == SDL_MOUSEMOTION && turn_from_) {  // dragged across, it turns about its axis; up or down, it tips
        const auto [x, y, yaw, tilt] = *turn_from_;
        const double radius = std::min(view.w, view.h) * GLOBE_SHARE * globe_zoom_;
        globe_yaw_ = yaw - (event.motion.x - x) / radius;
        globe_tilt_ = std::max(-1.3, std::min(1.3, tilt + (event.motion.y - y) / radius));
        return true;
    }
    return false;
}

void App::pick_on_globe(int x, int y) {
    // The topmost Bitzkey drawn under the pointer: the last drawn is on top.
    for (auto hit = globe_hits_.rbegin(); hit != globe_hits_.rend(); ++hit) {
        const auto [hx, hy, reach, identifier] = *hit;
        if ((x - hx) * (x - hx) + (y - hy) * (y - hy) <= (reach + 2) * (reach + 2)) {
            selected_id_ = identifier;
            return;
        }
    }
    selected_id_.reset();
}

void App::draw_globe(Canvas& canvas) {
    const Rect view = map_view(canvas).first;
    canvas.set_clip(view);
    const int width = simulation_->width(), height = simulation_->height();
    // The map drawn flat onto a picture of its own, a few pixels a square, then wrapped round the globe.
    const int per = std::max(2, std::min(12, GLOBE_TEXTURE / std::max(width, height)));
    if (!globe_ground_ || globe_ground_->w != width * per || globe_ground_->h != height * per) globe_ground_ = make_surface(width * per, height * per);
    const double radius = std::min(view.w, view.h) * GLOBE_SHARE * globe_zoom_;
    const double cell = std::numbers::pi * radius / height;  // a square's height at the globe's face
    const bool things_stand = cell >= PROP_DETAIL;  // close enough that what lies on a square stands on it
    {
        Canvas flat(globe_ground_.get());
        const Board board{{0, 0, width * per, height * per}, static_cast<double>(per), static_cast<double>(per)};
        draw_ground(flat, board, board.rect, !things_stand, nullptr);
    }
    const Sun sun = sun_at(sun_turn(), width, DAY_LENGTH, YEAR_LENGTH);
    const int gw = width * per, gh = height * per;
    // Ridges and thickets in relief: the slope of the land at each pixel of the ground picture, ridges high and thickets
    // a little raised and rough, worked out again only as the terrain changes; lit by the sun as it moves.
    if (globe_shade_for_ != std::tuple{width, height, simulation_->relief_squares()} || globe_slope_x_.size() != static_cast<std::size_t>(gw) * gh) {
        globe_shade_for_ = {width, height, simulation_->relief_squares()};
        globe_slope_x_.clear();
        globe_slope_y_.clear();
        globe_rough_.clear();
        if (simulation_->relief_squares() > 0) {
            const auto rise = [&](int x, int y) { const int relief = simulation_->relief_at(((x % width) + width) % width, std::clamp(y, 0, height - 1)); return relief == 1 ? 1.0 : relief == 2 ? 0.3 : 0.0; };
            const auto lie = [&](double tx, double ty) {  // the height at a pixel, smoothly between squares
                const double sx = tx / per - 0.5, sy = ty / per - 0.5;
                const int ix = static_cast<int>(std::floor(sx)), iy = static_cast<int>(std::floor(sy));
                const double fx = sx - ix, fy = sy - iy;
                return (rise(ix, iy) * (1 - fx) + rise(ix + 1, iy) * fx) * (1 - fy) + (rise(ix, iy + 1) * (1 - fx) + rise(ix + 1, iy + 1) * fx) * fy;
            };
            const std::size_t texels = static_cast<std::size_t>(gw) * gh;
            globe_slope_x_.assign(texels, 0.0f);
            globe_slope_y_.assign(texels, 0.0f);
            globe_rough_.assign(texels, 1.0f);
            for (int ty = 0; ty < gh; ++ty) {
                for (int tx = 0; tx < gw; ++tx) {
                    const std::size_t at = static_cast<std::size_t>(ty) * gw + tx;
                    globe_slope_x_[at] = static_cast<float>((lie(tx + 1.5, ty + 0.5) - lie(tx - 0.5, ty + 0.5)) * per / 2);  // rising east
                    globe_slope_y_[at] = static_cast<float>((lie(tx + 0.5, ty + 1.5) - lie(tx + 0.5, ty - 0.5)) * per / 2);  // rising south
                    if (rise(tx / per, ty / per) == 0.3) {  // scrub: rough
                        const unsigned noise = (static_cast<unsigned>(tx) * 73856093U) ^ (static_cast<unsigned>(ty) * 19349663U);
                        globe_rough_[at] = static_cast<float>(0.8 + 0.2 * ((noise >> 7) % 97) / 96.0);
                    }
                }
            }
        }
    }
    // The shadows ridges cast now, square by square, away from the sun, longer as it is lower.
    std::vector<float> cast;
    if (!globe_slope_x_.empty()) {
        cast.assign(static_cast<std::size_t>(width) * height, 0.0f);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                if (!simulation_->ridge_at(x, y)) continue;
                const SunLight light = sun_light(sun, x + 0.5, y + 0.5, width, height);
                const double length = shadow_length(light) * RIDGE_TALL, flat = std::hypot(light.east, light.north);
                if (length <= 0 || flat <= 0) continue;
                const double way_x = -light.east / flat, way_y = light.north / flat, strength = daylight(light.rise);
                for (double along = 0.5; along <= length + 0.5; along += 0.5) {
                    const int sx = static_cast<int>(std::floor(x + 0.5 + way_x * along)), sy = static_cast<int>(std::floor(y + 0.5 + way_y * along));
                    if (sy < 0 || sy >= height) break;
                    const int wx = ((sx % width) + width) % width;
                    if (simulation_->ridge_at(wx, sy)) continue;
                    float& shade = cast[static_cast<std::size_t>(sy) * width + wx];
                    shade = std::max(shade, static_cast<float>(strength * (1 - 0.4 * along / (length + 0.5))));
                }
            }
        }
    }
    const int size = 2 * static_cast<int>(std::ceil(radius)) + 1;
    if (globe_look_.size != size || globe_look_.tilt != globe_tilt_) {  // where each pixel of the disc lies on the map
        const std::size_t pixels = static_cast<std::size_t>(size) * size;
        globe_look_ = {size, globe_tilt_, std::vector<float>(pixels), std::vector<float>(pixels, -1.0f), std::vector<float>(pixels),
                       std::vector<float>(pixels), std::vector<float>(pixels)};
        const double c = std::cos(globe_tilt_), sn = std::sin(globe_tilt_), half = size / 2.0;
        for (int py = 0; py < size; ++py) {
            for (int px = 0; px < size; ++px) {
                const double nx = (px + 0.5 - half) / radius, ny = -(py + 0.5 - half) / radius, rr = nx * nx + ny * ny;
                if (rr >= 1) continue;
                const double nz = std::sqrt(1 - rr);
                const double y1 = ny * c + nz * sn, z1 = -ny * sn + nz * c;  // tipped back upright
                const std::size_t at = static_cast<std::size_t>(py) * size + px;
                globe_look_.longitude[at] = static_cast<float>(std::atan2(nx, z1));
                globe_look_.row[at] = static_cast<float>(0.5 - std::asin(std::clamp(y1, -1.0, 1.0)) / std::numbers::pi);
                globe_look_.facing[at] = static_cast<float>(nz);
                globe_look_.lat_sin[at] = static_cast<float>(std::clamp(y1, -1.0, 1.0));
                globe_look_.lat_cos[at] = static_cast<float>(std::sqrt(std::max(0.0, 1 - y1 * y1)));
            }
        }
    }
    // Only the part of the disc in view is worked out: zoomed in, most of it lies outside.
    const int cx = view.centerx(), cy = view.centery(), disc_left = cx - size / 2, disc_top = cy - size / 2;
    const int seen_x0 = std::max(0, view.x - disc_left), seen_x1 = std::min(size, view.right() - disc_left);
    const int seen_y0 = std::max(0, view.y - disc_top), seen_y1 = std::min(size, view.bottom() - disc_top);
    const int seen_w = std::max(1, seen_x1 - seen_x0), seen_h = std::max(1, seen_y1 - seen_y0);
    if (!globe_frame_ || globe_frame_->w != seen_w || globe_frame_->h != seen_h) globe_frame_ = make_surface(seen_w, seen_h);
    SDL_Surface* ground = globe_ground_.get();
    SDL_Surface* frame = globe_frame_.get();
    SDL_LockSurface(ground);
    SDL_LockSurface(frame);
    const double turn = globe_yaw_ / (2 * std::numbers::pi);
    std::vector<int> rows(static_cast<std::size_t>(std::max(0, seen_y1 - seen_y0)));
    std::iota(rows.begin(), rows.end(), seen_y0);
    std::for_each(std::execution::par, rows.begin(), rows.end(), [&](int py) {
        auto* out = reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(frame->pixels) + (py - seen_y0) * frame->pitch) - seen_x0;
        for (int px = seen_x0; px < seen_x1; ++px) {
            const std::size_t at = static_cast<std::size_t>(py) * size + px;
            const float row = globe_look_.row[at];
            if (row < 0) {
                out[px] = 0;
                continue;
            }
            double u = globe_look_.longitude[at] / (2 * std::numbers::pi) + 0.5 + turn;
            u -= std::floor(u);
            const int tx = std::min(ground->w - 1, static_cast<int>(u * ground->w)), ty = std::min(ground->h - 1, static_cast<int>(row * ground->h));
            const std::uint32_t pixel = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(ground->pixels) + ty * ground->pitch)[tx];
            // Lit by the sun: how high it stands over this point, the land's slope there, and the shadows on it.
            const double longitude = (u - 0.5) * 2 * std::numbers::pi, sin_long = std::sin(longitude), cos_long = std::cos(longitude);
            const double sin_lat = globe_look_.lat_sin[at], cos_lat = globe_look_.lat_cos[at];
            const double rise = sun.x * cos_lat * sin_long + sun.y * sin_lat + sun.z * cos_lat * cos_long;
            const double day = daylight(rise), glow = twilight(rise);
            double relief = 1.0;
            if (!globe_slope_x_.empty()) {
                const std::size_t texel = static_cast<std::size_t>(ty) * gw + tx;
                const double east = sun.x * cos_long - sun.z * sin_long, north = -sun.x * sin_lat * sin_long + sun.y * cos_lat - sun.z * sin_lat * cos_long;
                // A slope rising away from the sun faces it.
                const double facing_sun = std::clamp(1.0 - 0.55 * (globe_slope_x_[texel] * east - globe_slope_y_[texel] * north), 0.55, 1.4);
                relief = (1 + (facing_sun - 1) * day) * globe_rough_[texel];
                relief *= 1 - 0.34 * cast[static_cast<std::size_t>(ty / per) * width + tx / per];
            }
            const double lit = (NIGHT_LIGHT + (1 - NIGHT_LIGHT) * day * (0.6 + 0.4 * std::max(0.0, rise))) * (0.8 + 0.2 * globe_look_.facing[at]) * relief;
            const auto channel = [&](int shift, double warm, double night) {
                return std::min(255u, static_cast<std::uint32_t>(std::max(0.0, ((pixel >> shift) & 0xFF) * lit * (1 + warm * glow) + night * (1 - day))));
            };
            out[px] = 0xFF000000u | (channel(16, 0.35, NIGHT_TINT.r) << 16) | (channel(8, 0.08, NIGHT_TINT.g) << 8) | channel(0, -0.15, NIGHT_TINT.b);
        }
    });
    SDL_UnlockSurface(frame);
    SDL_UnlockSurface(ground);
    if (seen_x1 > seen_x0 && seen_y1 > seen_y0) canvas.blit(frame, disc_left + seen_x0, disc_top + seen_y0);

    // What stands on the globe, drawn from its back to its front: each square's Bitzkeys in rings round its largest,
    // and close up, its rocks or scrub and what lies on it, each upright on the ground, leaning out with the globe, lit
    // by the sun and casting its shadow on the ground away from it.
    const double c = std::cos(globe_tilt_), sn = std::sin(globe_tilt_), cy_yaw = std::cos(globe_yaw_), sy_yaw = std::sin(globe_yaw_);
    const auto seen = [&](double vx, double vy, double vz) {  // a way in the map's frame, on the screen: turned, then tipped
        const double x = vx * cy_yaw - vz * sy_yaw, z = vx * sy_yaw + vz * cy_yaw;
        return std::pair{x, -(vy * c - z * sn)};
    };
    const auto [sun_screen_x, sun_screen_y] = seen(sun.x, sun.y, sun.z);
    struct Spot {
        double x, y, depth, up_x, up_y;  // where on the screen, how near the front (1 facing), and its up on the screen
        double east_x, east_y, north_x, north_y;  // the ground's east and north there, on the screen
        SunLight light;
    };
    const auto spot = [&](double map_x, double map_y) -> std::optional<Spot> {  // a point of the map, in squares
        const double latitude = (0.5 - map_y / height) * std::numbers::pi;
        const double longitude = (map_x / width - 0.5) * 2 * std::numbers::pi;
        const double sin_lat = std::sin(latitude), cos_lat = std::cos(latitude), sin_long = std::sin(longitude), cos_long = std::cos(longitude);
        const auto [x, up] = seen(cos_lat * sin_long, sin_lat, cos_lat * cos_long);
        const double y = -up;
        const double depth = sin_lat * sn + (cos_lat * sin_long * sy_yaw + cos_lat * cos_long * cy_yaw) * c;
        if (depth < 0.08) return std::nullopt;  // round the back, or too near the edge to see
        // Up: away from the globe's middle as seen, and straight up where the ground faces the viewer.
        const double out = std::hypot(x, y);
        const double up_x = x, up_y = -y - (1 - out), length = std::hypot(up_x, up_y);
        const auto [east_x, east_y] = seen(cos_long, 0, -sin_long);
        const auto [north_x, north_y] = seen(-sin_lat * sin_long, cos_lat, -sin_lat * cos_long);
        return Spot{cx + x * radius, cy - y * radius, depth, up_x / length, up_y / length, east_x, east_y, north_x, north_y,
                    sun_light(sun, map_x, map_y, width, height)};
    };
    // A picture drawn centred on a cleared square, dimmed as the light there, stood with its foot `foot` below its
    // centre on the ground at a spot.
    const auto stand = [&](SDL_Surface* picture, const Spot& at, double foot, std::uint8_t alpha = 255) {
        dim_picture(picture, daylight(at.light.rise));
        canvas.blit_turned(picture, at.x + at.up_x * foot, at.y + at.up_y * foot, std::atan2(at.up_x, -at.up_y), alpha);
    };
    const auto lit_way = [&](const Spot& at) {  // the sun's way on a picture stood there
        const double turn_by = -std::atan2(at.up_x, -at.up_y), cs = std::cos(turn_by), ss = std::sin(turn_by);
        return light_way(sun_screen_x * cs - sun_screen_y * ss, sun_screen_x * ss + sun_screen_y * cs);
    };
    // Its shadow on the ground: `tall` and `wide` pixels, from its foot away from the sun.
    std::vector<std::pair<std::vector<std::pair<int, int>>, std::uint8_t>> shadows;
    const auto cast_shadow = [&](const Spot& at, double tall, double wide) {
        const double length = shadow_length(at.light) * tall, flat = std::hypot(at.light.east, at.light.north);
        if (length <= 0.5 || flat <= 0) return;
        const double away_east = -at.light.east / flat, away_north = -at.light.north / flat;
        const double way_x = (away_east * at.east_x + away_north * at.north_x) * length, way_y = (away_east * at.east_y + away_north * at.north_y) * length;
        shadows.push_back({capsule(at.x, at.y, at.x + way_x, at.y + way_y, wide / 2), static_cast<std::uint8_t>(SHADOW_ALPHA * daylight(at.light.rise))});
    };
    struct Standing {
        double depth;
        int kind;  // 0 a rock or bush, 1 what lies on a square, 2 its Bitzkeys
        int x, y;
        Spot at;
    };
    std::vector<Standing> standing_things;
    std::map<std::pair<int, int>, std::vector<const Bitzkey*>> squares;
    for (const auto& agent : simulation_->agents()) {
        if (corpse_opacity(*agent) > 0) squares[{agent->x, agent->y}].push_back(agent.get());
    }
    for (const auto& [square, members] : squares) {
        if (const auto at = spot(square.first + 0.5, square.second + 0.5)) standing_things.push_back({at->depth, 2, square.first, square.second, *at});
    }
    const bool terrain_stands = cell >= TEXTURE_FROM && simulation_->relief_squares() > 0;
    std::vector<std::pair<int, int>> fires;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const bool relief = terrain_stands && simulation_->relief_at(x, y) != 0;
            const bool fire = simulation_->fire_at(x, y) > simulation_->turn();
            if (!relief && !things_stand && !fire) continue;
            const auto at = spot(x + 0.5, y + 0.5);
            if (!at || !view.inflate(static_cast<int>(4 * cell), static_cast<int>(4 * cell)).contains(static_cast<int>(at->x), static_cast<int>(at->y))) continue;
            if (fire) fires.push_back({x, y});
            if (relief) standing_things.push_back({at->depth, 0, x, y, *at});
            if (things_stand) standing_things.push_back({at->depth, 1, x, y, *at});
        }
    }
    std::sort(standing_things.begin(), standing_things.end(), [](const Standing& a, const Standing& b) { return a.depth != b.depth ? a.depth < b.depth : a.kind < b.kind; });
    globe_hits_.clear();
    const auto [smallest, largest] = map_dot_radii(cell);
    const int least = smallest_shown(globe_zoom_, 0.5, GLOBE_ZOOM_MAX);
    int drawn = 0, hidden = 0;
    std::vector<HeardCall> heard;  // this turn's calls, near enough to hear, once
    const bool hearing = globe_zoom_ >= GLOBE_HEARING_ZOOM && simulation_->turn() != calls_heard_turn_;
    const double nearness = (globe_zoom_ - GLOBE_HEARING_ZOOM) / (GLOBE_ZOOM_MAX - GLOBE_HEARING_ZOOM);
    // Each square's Bitzkeys placed in rings, laid on the ground: across the screen as they are, and from near to far
    // foreshortened as the ground turns away; those further back drawn first.
    struct Placed {
        const Bitzkey* agent;
        Spot at;
        int reach;
    };
    std::map<std::pair<int, int>, std::vector<Placed>> placed;
    for (const Standing& thing : standing_things) {
        const double shrink = 0.55 + 0.45 * thing.depth;  // foreshortened toward the edge
        if (thing.kind == 0) {
            const double side = std::max(3.0, cell * 0.8 * shrink);
            cast_shadow(thing.at, side * (simulation_->ridge_at(thing.x, thing.y) ? 0.8 : 0.6), side * 0.8);
            continue;
        }
        if (thing.kind == 1) {
            const double square = cell * shrink;
            if (simulation_->shelter_at(thing.x, thing.y)) cast_shadow(thing.at, square * 0.7, square * 0.8);
            else if (simulation_->site_at(thing.x, thing.y) > 0) cast_shadow(thing.at, square * 0.3, square * 0.7);
            else if (simulation_->meat_pile_at(thing.x, thing.y) || simulation_->fruit_pile_at(thing.x, thing.y)) cast_shadow(thing.at, square * 0.2, square * 0.5);
            continue;
        }
        std::vector<const Bitzkey*> members;
        for (const Bitzkey* agent : squares[{thing.x, thing.y}]) {
            if (shown(*agent, least)) members.push_back(agent);
            else if (!filtered_out(*agent)) ++hidden;  // too small to see from this far out
        }
        if (members.empty()) continue;
        drawn += static_cast<int>(members.size());
        std::stable_sort(members.begin(), members.end(), [](const Bitzkey* a, const Bitzkey* b) { return a->body[Size] > b->body[Size]; });
        std::vector<int> reaches;
        for (const Bitzkey* agent : members) reaches.push_back(std::max(2, static_cast<int>(std::lround(dot_radius(agent->body[Size], largest, smallest) * shrink))) + RING_WIDTH);
        const std::vector<std::pair<double, double>> places = ring_places(reaches);
        const double across_x = -thing.at.up_y, across_y = thing.at.up_x;
        std::vector<std::size_t> order(members.size());
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return places[a].second < places[b].second; });
        std::vector<Placed>& here = placed[{thing.x, thing.y}];
        for (const std::size_t index : order) {
            Spot at = thing.at;
            at.x += across_x * places[index].first - at.up_x * places[index].second * thing.depth;
            at.y += across_y * places[index].first - at.up_y * places[index].second * thing.depth;
            here.push_back({members[index], at, reaches[index]});
            cast_shadow(at, reaches[index] * 2.0 * corpse_opacity(*members[index]), reaches[index] * 1.7);
        }
    }
    if (!shadows.empty()) {  // all the shadows at once, so where they cross the ground is no darker
        SDL_Surface* mask = shadow_mask(canvas);
        Canvas shade(mask);
        shade.set_clip(view);
        for (const auto& [corners, alpha] : shadows) shade.polygon(corners, Color{0, 0, 0, alpha});
        canvas.blit(mask, 0, 0);
    }
    for (const auto& agent : simulation_->agents()) {  // the way each came this turn, faint, beneath them all
        if (!shown(*agent, least) || agent->trail.empty()) continue;
        const int dot = dot_radius(agent->body[Size], largest, smallest);
        for (const auto& [x, y] : agent->trail) {
            if (x == agent->x && y == agent->y) continue;
            const auto at = spot(x + 0.5, y + 0.5);
            if (!at) continue;
            const int side = 2 * (dot + RING_WIDTH) + 8;
            SDL_Surface* picture = standing(side);
            Canvas on(picture);
            draw_bitzkey(on, agent->dna, side / 2, side / 2, std::max(2, static_cast<int>(std::lround(dot * (0.55 + 0.45 * at->depth)))), RING_WIDTH, agent->alive(), 1.0, lit_way(*at));
            stand(picture, *at, dot + RING_WIDTH, static_cast<std::uint8_t>(255 * TRAIL_OPACITY));
        }
    }
    std::vector<std::tuple<const Bitzkey*, int, int, int>> halos;
    for (const Standing& thing : standing_things) {
        const double shrink = 0.55 + 0.45 * thing.depth;  // foreshortened toward the edge
        if (thing.kind == 0) {
            const int side = std::max(3, static_cast<int>(std::lround(cell * 0.8 * shrink)));
            SDL_Surface* picture = standing(side + 4);
            Canvas on(picture);
            const int variant = thing.x * 7 + thing.y * 13;
            if (simulation_->ridge_at(thing.x, thing.y)) draw_rock(on, (side + 4) / 2, (side + 4) / 2, side, variant);
            else draw_bush(on, (side + 4) / 2, (side + 4) / 2, side, variant);
            stand(picture, thing.at, side / 2.0);
            continue;
        }
        if (thing.kind == 1) {
            const int square = static_cast<int>(std::lround(cell * shrink));
            const int side = 2 * square;
            SDL_Surface* picture = standing(side);
            Canvas on(picture);
            if (draw_things(on, thing.x, thing.y, side / 2, side / 2, square, square)) stand(picture, thing.at, square / 2.0);
            continue;
        }
        for (const Placed& one : placed[{thing.x, thing.y}]) {
            const Bitzkey& agent = *one.agent;
            const int dot = one.reach - RING_WIDTH, side = 2 * (3 * dot + RING_WIDTH) + 8;
            SDL_Surface* picture = standing(side);
            Canvas on(picture);
            draw_figure(on, agent, side / 2, side / 2, dot, 1.0, lit_way(one.at));
            stand(picture, one.at, one.reach, static_cast<std::uint8_t>(py_round(255 * std::min(1.0, corpse_opacity(agent)))));
            const int fx = static_cast<int>(std::lround(one.at.x + one.at.up_x * one.reach)), fy = static_cast<int>(std::lround(one.at.y + one.at.up_y * one.reach));
            halos.push_back({&agent, fx, fy, dot});
            if (agent.alive()) globe_hits_.push_back({fx, fy, one.reach, agent.identifier});  // drawn last, on top
            if (hearing && view.contains(fx, fy)) hear(agent, fx, view, nearness, heard);
        }
    }
    for (const auto& [x, y] : fires) {  // fires glow round them, by night
        const auto at = spot(x + 0.5, y + 0.5);
        if (at) canvas.glow(at->x, at->y, std::max(6.0, FIRE_GLOW * cell), FIRELIGHT, FIRE_GLOW_STRENGTH * (1 - daylight(at->light.rise)));
    }
    for (const auto& [agent, fx, fy, dot] : halos) draw_halos(canvas, *agent, fx, fy, dot);
    if (drawn == 0 && hidden > 0) say_too_far(canvas, view);
    canvas.set_clip(std::nullopt);
    if (hearing) {
        calls_heard_turn_ = simulation_->turn();
        calls_heard(heard);
    }
}

bool App::shown(const Bitzkey& agent, int least) const {
    if (marked(agent)) return true;
    if (filtered_out(agent)) return false;
    return !lod_ || agent.body[Size] >= least;
}

bool App::filtered_out(const Bitzkey& agent) const {
    return !species_shown_[static_cast<std::size_t>(agent.species)] || !terrain_shown_[static_cast<std::size_t>(agent.terrain)];
}

bool App::marked(const Bitzkey& agent) const {
    return (selected_id_ && agent.identifier == *selected_id_) || graph_.selection().contains(agent.identifier) ||
           std::any_of(export_list_.begin(), export_list_.end(), [&](const ExportEntry& entry) { return entry.identifier == agent.identifier; });
}

void App::say_too_far(Canvas& canvas, const Rect& view) {
    TTF_Font* font = UI.font(Face::Sans, 15);
    Rect box{0, 0, Canvas::text_width(font, tr(TOO_FAR)) + UI(28), UI(34)};
    box.center_at(view.centerx(), view.centery());
    canvas.rect(box, {19, 26, 27, 220}, 0, UI(6));
    canvas.text_at(font, TOO_FAR, {238, 183, 110}, [&](Rect& text) { text.center_at(box.centerx(), box.centery()); });
}


void App::draw(Canvas& canvas) {
    // Let go of any Bitzkey selected or picked that has died, so the sidebar returns to its neutral
    // state rather than speaking of a selection no longer there.
    if (simulation_) {
        std::set<int> living;
        for (const Bitzkey* agent : simulation_->living()) living.insert(agent->identifier);
        if (selected_id_ && !living.contains(*selected_id_)) selected_id_.reset();
        graph_.keep_only(living);
    }
    canvas.fill({19, 26, 27});
    if (hud_hidden_) {  // the map or the globe alone, filling the window (H brings the rest back)
        draw_world(canvas);
        drop_tooltips();
        if (report_) report_->draw(canvas);
        if (dialog_) {
            dialog_->draw(canvas);
            drop_tooltips();
        }
        draw_tooltips(canvas);
        return;
    }
    draw_header(canvas);
    draw_world(canvas);
    draw_view_buttons(canvas);
    draw_exemplars(canvas);
    word_popup_.reset();
    trait_popup_.reset();
    draw_sidebar(canvas);
    draw_footer(canvas);
    draw_square(canvas);
    if (word_popup_ && selected_id_ && !show_census_ && !dialog_ && !report_) {  // a genome word, gene by gene, over the rest
        if (const Bitzkey* agent = simulation_->find_agent(*selected_id_)) {
            int mouse_x = 0, mouse_y = 0;
            SDL_GetMouseState(&mouse_x, &mouse_y);
            draw_word_popup(canvas, *agent, *word_popup_, mouse_x, mouse_y);
        }
    }
    if (trait_popup_ && selected_id_ && !show_census_ && !dialog_ && !report_) {  // a trait, and what it governs
        if (const Bitzkey* agent = simulation_->find_agent(*selected_id_)) {
            int mouse_x = 0, mouse_y = 0;
            SDL_GetMouseState(&mouse_x, &mouse_y);
            draw_trait_popup(canvas, *agent, *trait_popup_, true, mouse_x, mouse_y);
        }
    }
    draw_exemplar_menu(canvas);  // over everything but the graph and dialogs
    language_menu_.draw_list(canvas);
    if (language_menu_.open() || exemplar_menu_ || word_popup_ || trait_popup_) drop_tooltips();  // a menu or popup over them
    if (show_census_) {
        drop_tooltips();  // the graph's own, over the rest
        const std::optional<std::string> note =
            SDL_GetTicks() < message_until_ ? std::optional<std::string>(message_) : std::nullopt;
        graph_.draw(canvas, *simulation_, note);
    }
    if (dialog_ || report_) drop_tooltips();
    if (report_) report_->draw(canvas);
    if (dialog_) {
        dialog_->draw(canvas);
        drop_tooltips();
    }
    draw_tooltips(canvas);
}

void App::open_death_report() {
    report_resumes_ = false;
    report_.emplace("Death report",
                    format("Every death in this world up to turn %d: %d in all, by cause and species, who killed whom and what "
                           "the killers were doing, and the deadliest killers.", simulation_->turn(), simulation_->deaths()),
                    death_report_table(simulation_->death_tally()));
}

void App::inspect_brains() {
    simulation_->sync_brains();  // the brains as they now are, when they think on the GPUs
    const Bitzkey* agent = selected();
    if (!agent || !agent->brain) {
        say("Only a living animal has a brain to inspect.");
        return;
    }
    report_resumes_ = playing_;
    playing_ = false;
    report_.emplace(format("Brains of #%03d, %s", agent->identifier, std::string(species_name(agent->species)).c_str()),
                    std::vector<Report::Tab>{
                        {tr("CHOICES"), "Its chance of choosing each action open to it, in each standard situation, with its temperament now. "
                                        "* marks the likeliest; \u00b7 an action not open.",
                         brain_matrix_table(*agent)},
                        {tr("LEXICON"), "The words, names and deed-words it has settled with others: what each means to it, how much it "
                                        "regarded the one it settled it with, and how often it has said or heard it since. Sounds are numbered 1 to 5.",
                         lexicon_table(*agent)},
                        {tr("GOALS"), "Its needs now, the goal it holds and any steps toward it, what it has found eases its worst need and "
                                      "what it likes, what it has learnt opens what, and its goals so far in its life.",
                         goals_table(*agent, simulation_->turn())}});
}

void App::draw_header(Canvas& canvas) {
    canvas.fill_rect({0, 0, canvas.width(), UI(62)}, {27, 37, 37});
    const int title = canvas.text(UI.font(Face::Sans, 22, true), "BITZKEY", {229, 239, 220}, UI(24), UI(11));
    const int subtitle = canvas.text(UI.font(Face::Sans, 12), "ARTIFICIAL ECOLOGY  /  RESEARCH BUILD", {144, 170, 151}, UI(48) + title, UI(20));
    canvas.text(UI.font(Face::Sans, 12), "/  " + about(), {144, 170, 151}, UI(56) + title + subtitle, UI(20));  // the version, and the cores
    const std::string status = playing_ ? "RUNNING" : simulation_->ended() ? "ENDED" : "PAUSED";
    const Color colour = playing_ ? Color{131, 205, 143} : Color{238, 183, 110};
    TTF_Font* font = UI.font(Face::Sans, 15);
    const int menu_left = language_menu_.draw_button(canvas, canvas.width() - UI(24), UI(31));
    tooltip(language_menu_.button(), "Choose the language shown.");
    Rect label = Canvas::text_box(font, status);
    label.x = menu_left - label.w - UI(20);
    canvas.text(font, status, colour, label.x, UI(20));
    const std::string speed = std::string("SPEED ") + SPEED_LABELS[static_cast<std::size_t>(speed_)];
    Rect speed_box{};
    canvas.text_at(UI.font(Face::Sans, 12), speed, {149, 170, 150}, [&](Rect& box) {
        box.x = label.x - box.w - UI(20);
        box.y = UI(23);
        speed_box = box;
    });
    const std::string thinking = pool_.bound() ? pool_.status() : simulation_->gpu_status();
    if (!thinking.empty()) {  // where the brains think, when the GPU was asked for or workers share it
        const std::string where = upper(thinking);
        canvas.text_at(UI.font(Face::Sans, 12), fit(where, UI(420)), simulation_->on_gpu() ? Color{131, 205, 143} : Color{238, 183, 110},
                       [&](Rect& box) {
                           box.x = speed_box.x - box.w - UI(24);
                           box.y = UI(23);
                       });
    }
}

void App::draw_ground(Canvas& canvas, const Board& board, const Rect& view, bool things, const Sun* sun) {
    // The ground: each row in its temperature's colour, the sea, their textures, the grass and the night.
    const Rect& rect = board.rect;
    for (int y = 0; y < simulation_->height(); ++y) {  // each row in its temperature's colour
        const int top = static_cast<int>(py_round(rect.y + y * board.cell_height));
        const int bottom = static_cast<int>(py_round(rect.y + (y + 1) * board.cell_height));
        canvas.fill_rect({rect.x, top, rect.w, bottom - top}, zone_colour(simulation_->temperature(y)));
        if (!simulation_->has_sea()) continue;
        const Color sea = sea_colour(simulation_->temperature(y));
        for (int x = 0; x < simulation_->width();) {  // each stretch of sea along the row at once
            if (!simulation_->sea(x, y)) {
                ++x;
                continue;
            }
            int end = x;
            while (end < simulation_->width() && simulation_->sea(end, y)) ++end;
            const int left = static_cast<int>(py_round(rect.x + x * board.cell_width));
            const int right = static_cast<int>(py_round(rect.x + end * board.cell_width));
            canvas.fill_rect({left, top, right - left, bottom - top}, sea);
            x = end;
        }
    }
    // The squares in view, near enough, and whether they are large enough to show texture and tufts.
    const int x0 = std::max(0, static_cast<int>(std::floor((view.x - rect.x) / board.cell_width)) - 1);
    const int x1 = std::min(simulation_->width(), static_cast<int>(std::ceil((view.right() - rect.x) / board.cell_width)) + 1);
    const int y0 = std::max(0, static_cast<int>(std::floor((view.y - rect.y) / board.cell_height)) - 1);
    const int y1 = std::min(simulation_->height(), static_cast<int>(std::ceil((view.bottom() - rect.y) / board.cell_height)) + 1);
    const int cell_w = static_cast<int>(py_round(board.cell_width)), cell_h = static_cast<int>(py_round(board.cell_height));
    const bool detailed = std::min(cell_w, cell_h) >= TEXTURE_FROM;
    if (detailed) {  // the ground's texture: sand, meadow, snow or ice by the temperature now, or waves at sea
        for (int y = y0; y < y1; ++y) {
            const int zone = std::clamp(static_cast<int>(std::lround(simulation_->temperature(y))), 0, 3);  // snow in a winter
            const Ground land = zone == Hot ? Ground::Sand : zone == Medium ? Ground::Meadow : zone == Cold ? Ground::Snow : Ground::Ice;
            const int top = static_cast<int>(py_round(rect.y + y * board.cell_height));
            for (int x = x0; x < x1; ++x) {
                const int variant = static_cast<int>((static_cast<unsigned>(x) * 73856093U ^ static_cast<unsigned>(y) * 19349663U) % GROUND_VARIANTS);
                canvas.blit(ground_tile(simulation_->sea(x, y) ? Ground::Sea : land, cell_w, cell_h, variant),
                            static_cast<int>(py_round(rect.x + x * board.cell_width)), top);
            }
        }
    }
    if (simulation_->relief_squares() > 0) {  // terrain: thickets dark green; ridges grey-brown, their slopes lit by the sun
        const auto square_rect = [&](int x, int y) {
            const int left = static_cast<int>(py_round(rect.x + x * board.cell_width)), top = static_cast<int>(py_round(rect.y + y * board.cell_height));
            return Rect{left, top, static_cast<int>(py_round(rect.x + (x + 1) * board.cell_width)) - left, static_cast<int>(py_round(rect.y + (y + 1) * board.cell_height)) - top};
        };
        const auto ridge = [&](int x, int y) { return simulation_->ridge_at(x, y); };
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                const int relief = simulation_->relief_at(x, y);
                if (!relief) continue;
                const Rect cell = square_rect(x, y);
                canvas.fill_rect(cell, relief == 1 ? Color{112, 104, 98, 205} : Color{34, 82, 40, 180});
                if (relief != 1 || !sun) continue;
                const SunLight light = sun_light(*sun, x + 0.5, y + 0.5, simulation_->width(), simulation_->height());
                const double day = daylight(light.rise);
                if (day <= 0.02) continue;
                const int edge = std::max(1, std::min(cell.w, cell.h) / 5);
                // Each open side: lit as it faces the sun along the ground, shaded as it faces away.
                for (const auto& [dx, dy] : {std::pair{0, -1}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{1, 0}}) {
                    if (ridge(x + dx, y + dy)) continue;
                    const double facing = dx * light.east - dy * light.north;
                    const Rect side = dy < 0 ? Rect{cell.x, cell.y, cell.w, edge} : dy > 0 ? Rect{cell.x, cell.bottom() - edge, cell.w, edge}
                                    : dx < 0 ? Rect{cell.x, cell.y, edge, cell.h} : Rect{cell.right() - edge, cell.y, edge, cell.h};
                    if (facing > 0) canvas.fill_rect(side, Color{238, 230, 212, static_cast<std::uint8_t>(std::min(1.0, facing) * 150 * day)});
                    else canvas.fill_rect(side, Color{30, 24, 20, static_cast<std::uint8_t>(std::min(1.0, -facing) * 170 * day)});
                }
            }
        }
    }
    if (simulation_->rift_squares() > 0) {  // crevasses dark, bluer as they fill; rivers blue (see CREVASSE_YEARS)
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                if (!simulation_->rift_at(x, y)) continue;
                const int left = static_cast<int>(py_round(rect.x + x * board.cell_width)), top = static_cast<int>(py_round(rect.y + y * board.cell_height));
                const Rect cell{left, top, static_cast<int>(py_round(rect.x + (x + 1) * board.cell_width)) - left,
                                static_cast<int>(py_round(rect.y + (y + 1) * board.cell_height)) - top};
                if (simulation_->river_at(x, y)) {
                    canvas.fill_rect(cell, Color{52, 110, 190, 235});
                    continue;
                }
                const double water = simulation_->rift_water(x, y);
                canvas.fill_rect(cell, Color{static_cast<std::uint8_t>(22 + 10 * water), static_cast<std::uint8_t>(16 + 50 * water),
                                             static_cast<std::uint8_t>(12 + 120 * water), 245});
                const int brim = std::max(1, std::min(cell.w, cell.h) / 4);  // the water rising within it
                const int depth = static_cast<int>((cell.h - 2 * brim) * water);
                if (depth > 0) canvas.fill_rect(Rect{cell.x + brim, cell.bottom() - brim - depth, cell.w - 2 * brim, depth}, Color{52, 110, 190, 200});
            }
        }
    }
    if (lands_ && simulation_->land_patch() > 0) {  // each group's land in its colour, faintly; contested land striped in both
        const int patch = simulation_->land_patch();
        const auto cell_rect = [&](int x, int y) {
            const int left = static_cast<int>(py_round(rect.x + x * board.cell_width)), top = static_cast<int>(py_round(rect.y + y * board.cell_height));
            return Rect{left, top, static_cast<int>(py_round(rect.x + (x + 1) * board.cell_width)) - left, static_cast<int>(py_round(rect.y + (y + 1) * board.cell_height)) - top};
        };
        const auto tint = [&](int realm) {
            const auto found = simulation_->realms().find(realm);
            const Rgb rgb = found != simulation_->realms().end() ? color_from_word(found->second.ring) : Rgb{128, 128, 128};
            return Color{static_cast<std::uint8_t>(rgb.r), static_cast<std::uint8_t>(rgb.g), static_cast<std::uint8_t>(rgb.b), 70};
        };
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                const LandClaims* land = simulation_->claims_at(x, y);
                if (!land || (*land)[0].realm < 0) continue;
                const bool contested = (*land)[1].realm >= 0;
                const int stripe = contested && ((x + y) / 2) % 2 ? 1 : 0;  // two cells wide, slanting
                canvas.fill_rect(cell_rect(x, y), tint((*land)[static_cast<std::size_t>(stripe)].realm));
                // Its border, where the next square isn't held alike
                const LandClaims* east = x % patch == patch - 1 ? simulation_->claims_at(x + 1, y) : land;
                const LandClaims* south = y % patch == patch - 1 ? simulation_->claims_at(x, y + 1) : land;
                const LandClaims* west = x % patch == 0 ? simulation_->claims_at(x - 1, y) : land;
                const LandClaims* north = y % patch == 0 ? simulation_->claims_at(x, y - 1) : land;
                Color edge = tint((*land)[0].realm);
                edge.a = 200;
                const Rect cell = cell_rect(x, y);
                const int thick = std::max(1, std::min(cell.w, cell.h) / 8);
                if (!east || (*east)[0].realm != (*land)[0].realm) canvas.fill_rect({cell.right() - thick, cell.y, thick, cell.h}, edge);
                if (!west || (*west)[0].realm != (*land)[0].realm) canvas.fill_rect({cell.x, cell.y, thick, cell.h}, edge);
                if (!south || (*south)[0].realm != (*land)[0].realm) canvas.fill_rect({cell.x, cell.bottom() - thick, cell.w, thick}, edge);
                if (!north || (*north)[0].realm != (*land)[0].realm) canvas.fill_rect({cell.x, cell.y, cell.w, thick}, edge);
            }
        }
        for (int top = y0 / patch * patch; top < y1; top += patch) {  // WAR, in red, across each contested square
            for (int left = x0 / patch * patch; left < x1; left += patch) {
                const LandClaims* land = simulation_->claims_at(left, top);
                if (!land || (*land)[1].realm < 0) continue;
                const Rect first = cell_rect(left, top);
                const Rect last = cell_rect(std::min(left + patch, simulation_->width()) - 1, std::min(top + patch, simulation_->height()) - 1);
                const Rect square{first.x, first.y, last.right() - first.x, last.bottom() - first.y};
                const int size = std::clamp(square.w / 16 * 4, 8, 72);  // in steps, so few sizes are made
                canvas.label(UI.fitting(UI.font(Face::Sans, size, true), tr("WAR"), square.w), "WAR", Color{220, 36, 36}, square);
            }
        }
    }
    for (int y = y0; y < y1; ++y) {  // roads, grey
        for (int x = x0; x < x1; ++x) {
            if (!simulation_->road_at(x, y)) continue;
            const int left = static_cast<int>(py_round(rect.x + x * board.cell_width)), top = static_cast<int>(py_round(rect.y + y * board.cell_height));
            canvas.fill_rect({left, top, static_cast<int>(py_round(rect.x + (x + 1) * board.cell_width)) - left, static_cast<int>(py_round(rect.y + (y + 1) * board.cell_height)) - top}, Color{128, 124, 116, 255});
        }
    }
    for (int y = y0; y < y1; ++y) {  // worked land, brown
        for (int x = x0; x < x1; ++x) {
            if (!simulation_->arable_at(x, y)) continue;
            const int left = static_cast<int>(py_round(rect.x + x * board.cell_width)), top = static_cast<int>(py_round(rect.y + y * board.cell_height));
            const Color soil = simulation_->fertilized_at(x, y) ? Color{84, 56, 30, 255} : Color{122, 84, 48, 255};  // fed bone, darker
            canvas.fill_rect({left, top, static_cast<int>(py_round(rect.x + (x + 1) * board.cell_width)) - left, static_cast<int>(py_round(rect.y + (y + 1) * board.cell_height)) - top}, soil);
        }
    }
    const int grass_radius = std::max(1, static_cast<int>(py_round(std::min(board.cell_width, board.cell_height) * 0.18)));
    for (int y = y0; y < y1; ++y) {  // grass: tufts, or kelp at sea, where squares are large enough; else dots
        for (int x = x0; x < x1; ++x) {
            if (simulation_->grass_at(x, y) <= 0) continue;
            const bool wet = simulation_->sea(x, y);
            if (detailed) {
                canvas.blit(grass_tuft(cell_w, cell_h, wet), static_cast<int>(py_round(rect.x + x * board.cell_width)),
                            static_cast<int>(py_round(rect.y + y * board.cell_height)));
            } else {
                canvas.circle(static_cast<int>(py_round(rect.x + (x + 0.5) * board.cell_width)),
                              static_cast<int>(py_round(rect.y + (y + 0.5) * board.cell_height)), grass_radius, wet ? SEA_GRASS : GRASS);
            }
        }
    }
    for (int y = y0; y < y1 && things; ++y) {  // what lies on each square
        for (int x = x0; x < x1; ++x) {
            draw_things(canvas, x, y, static_cast<int>(py_round(rect.x + (x + 0.5) * board.cell_width)),
                        static_cast<int>(py_round(rect.y + (y + 0.5) * board.cell_height)), board.cell_width, board.cell_height);
        }
    }
    // Each climate band named where it starts, at the left of what is seen, so the zones read without colour
    TTF_Font* small = UI.font(Face::Sans, 11);
    int last_zone = -1;
    for (int y = 0; y < simulation_->height(); ++y) {
        const int zone = std::clamp(static_cast<int>(std::lround(simulation_->temperature(y))), 0, static_cast<int>(HOMES.size()) - 1);
        if (zone == last_zone) continue;
        last_zone = zone;
        const int top = std::max(static_cast<int>(py_round(rect.y + y * board.cell_height)), view.y) + UI(2);
        const int left = std::max(rect.x, view.x) + UI(4);
        canvas.text(small, HOMES[static_cast<std::size_t>(zone)], {0, 0, 0}, left + 1, top + 1);
        canvas.text(small, HOMES[static_cast<std::size_t>(zone)], {240, 244, 236}, left, top);
    }
}

bool App::draw_things(Canvas& canvas, int x, int y, int cx, int cy, double cell_w, double cell_h) {
    const int meat = simulation_->meat_pile_at(x, y), fruit = simulation_->fruit_pile_at(x, y);
    const int stone = simulation_->pile_at(x, y, StonePile), bone = simulation_->pile_at(x, y, BonePile), wood = simulation_->pile_at(x, y, WoodPile);
    int gear = 0;
    for (const PileKind kind : {BoneAxePile, ClubPile, StoneAxePile, BoneArmourPile, WoodArmourPile, BowPile}) gear += simulation_->pile_at(x, y, kind);
    const bool fire = simulation_->fire_at(x, y) > simulation_->turn();
    const bool shelter = simulation_->shelter_at(x, y), site = simulation_->site_at(x, y) > 0;
    if (!meat && !fruit && !stone && !bone && !wood && !gear && !fire && !shelter && !site) return false;
    const int half = std::max(2, static_cast<int>(py_round(std::min(cell_w, cell_h) * 0.25)));
    // Near enough, each drawn as itself: a cabin, a stack of logs to build with, bones, logs and stones along the foot
    // of the square, and flames; further out, simple marks.
    const int square = static_cast<int>(std::min(cell_w, cell_h));
    const bool pictured = square >= PROP_DETAIL;
    if (pictured && (shelter || site)) draw_prop(canvas, shelter ? Prop::Cabin : Prop::Site, cx, cy, square);
    if (pictured) {
        const int slot = std::max(4, square * 2 / 5);
        const std::array<std::pair<int, Prop>, 3> heaps{{{stone, Prop::Stones}, {bone, Prop::Bones}, {wood, Prop::Logs}}};
        for (int index = 0; index < 3; ++index) {
            if (heaps[index].first) draw_prop(canvas, heaps[index].second, cx + (index - 1) * slot, cy + square * 3 / 10, slot);
        }
    } else {
        draw_materials(canvas, stone, bone, wood, cx, cy, half);
    }
    if (meat) draw_pile(canvas, true, meat, fruit ? cx - half : cx, cy, half);
    if (fruit) draw_pile(canvas, false, fruit, meat ? cx + half : cx, cy, half);
    if (gear) canvas.fill_rect({cx - half / 2, cy - half, half, std::max(2, half / 2)}, Color{96, 130, 160});
    if (!pictured && (shelter || site)) canvas.rect({cx - half * 8 / 5, cy - half * 8 / 5, half * 16 / 5, half * 16 / 5}, Color{150, 110, 70}, shelter ? 2 : 1);
    if (fire && pictured) {  // each fire flickering in its own time
        draw_prop(canvas, Prop::Fire, cx, cy - square / 10, square * 9 / 10, static_cast<int>(SDL_GetTicks() / FLICKER_MS) + x * 7 + y * 13);
    } else if (fire) {
        canvas.circle(cx, cy, std::max(2, half * 7 / 10), Color{255, 120, 20});
    }
    return true;
}

void App::hear(const Bitzkey& agent, int px, const Rect& view, double nearness, std::vector<HeardCall>& heard) const {
    if (!agent.alive() || agent.call == Silent || agent.call_turn != simulation_->turn()) return;
    // How loud it called (see VOLUME): a whisper barely heard, speech soft, a shout as calls always were, a scream louder;
    // and said to one alone, beside it, as speech.
    static constexpr double LOUDNESS[4] = {0.08, 0.3, 1.0, 1.4};
    const double whisper = agent.spoke_alone() ? 0.25 : VOLUME > 0 ? LOUDNESS[std::clamp(agent.volume, 0, 3)] : 1.0;
    const double loudness = whisper * CALL_VOLUME * (0.3 + 0.7 * nearness) * (0.25 + 0.75 * agent.physique(Size));
    std::vector<int> sounds{agent.call};  // its sounds in order: its first word, its second, its message's units
    if (agent.call >= FirstCall) {
        for (const int sound : agent.sounds) {
            if (sound < 0) break;
            sounds.push_back(FirstCall + sound);
        }
        if (agent.call2 >= FirstCall) {
            sounds.push_back(agent.call2);
            for (const int sound : agent.sounds2) {
                if (sound < 0) break;
                sounds.push_back(FirstCall + sound);
            }
        }
        if (agent.units_turn == agent.call_turn) {
            for (int place = 0; place < agent.unit_count; ++place) {
                const MessageUnit& unit = agent.units[static_cast<std::size_t>(place)];
                if (unit.call < FirstCall) continue;
                sounds.push_back(unit.call);
                for (const int sound : unit.sounds) {
                    if (sound < 0) break;
                    sounds.push_back(FirstCall + sound);
                }
            }
        }
    }
    const int voice = agent.species == Species::Predator ? GrowlVoice : agent.species == Species::Omnivore ? MooVoice : PlainVoice;
    heard.push_back({std::move(sounds), loudness, std::clamp((px - view.centerx()) / (view.w / 2.0), -1.0, 1.0), voice, static_cast<double>(agent.trait(Size))});
}

void App::draw_figure(Canvas& canvas, const Bitzkey& agent, int px, int py, int radius, double opacity, int light) {
    draw_bitzkey(canvas, agent.dna, px, py, radius, RING_WIDTH, agent.alive(), opacity, light);
    if (agent.species != Species::Plant) {
        draw_hide(canvas, agent.hide, px, py, radius);
        draw_gear(canvas, agent.weapon ? agent.weapon : agent.carried_stone > 0 ? 4 : 0, agent.armour, px, py, radius);
        if (radius >= UI(MAP_MARKS_RADIUS) && agent.alive()) {  // near enough to see its herd's flag and the one it follows
            const PortraitMarks marks = marks_of(agent);
            if (marks.herd) draw_flag(canvas, *marks.herd, px, py, radius);
            if (marks.leader) {
                const int small = std::max(2, radius * 2 / 5);
                draw_bitzkey(canvas, marks.leader->dna, px - radius + small / 2, py - radius + small / 2, small, 1, true);
            }
        }
    }
    if (agent.alive() && agent.leader) draw_crown(canvas, px, py, radius, agent.rank);  // recognised a leader, a star for each rank
}

void App::draw_halos(Canvas& canvas, const Bitzkey& agent, int px, int py, int radius) {
    if ((selected_id_ && agent.identifier == *selected_id_) || (agent.alive() && graph_.selection().contains(agent.identifier))) {
        draw_reticle(canvas, px, py, static_cast<int>(std::lround((radius + RING_WIDTH + UI(3)) * reticle_pulse())));
    }
    if (std::any_of(export_list_.begin(), export_list_.end(), [&](const ExportEntry& entry) { return entry.identifier == agent.identifier; })) {
        canvas.circle(px, py, radius + RING_WIDTH + UI(6), EXPORTING, std::max(1, UI(1)));
    }
}

SDL_Surface* App::shadow_mask(const Canvas& canvas) {
    if (!shadow_mask_ || shadow_mask_->w != canvas.width() || shadow_mask_->h != canvas.height()) shadow_mask_ = make_surface(canvas.width(), canvas.height());
    SDL_FillRect(shadow_mask_.get(), nullptr, 0);
    return shadow_mask_.get();
}

SDL_Surface* App::standing(int size) {
    Surface& picture = standing_[size];
    if (!picture) picture = make_surface(size, size);
    SDL_FillRect(picture.get(), nullptr, 0);
    return picture.get();
}

void App::draw_world(Canvas& canvas) {
    hear_disasters();
    if (blind_) {  // neither map nor globe drawn, to spare the time it takes
        const Rect view = map_view(canvas).first;
        canvas.text_at(UI.font(Face::Sans, 15), "BLIND: the map isn't drawn", {116, 139, 124},
                       [&](Rect& box) { box.center_at(view.centerx(), view.centery()); });
        return;
    }
    if (globe_) {
        draw_globe(canvas);
        return;
    }
    const Board board = board_geometry(canvas);
    const Rect& rect = board.rect;
    const Rect view = map_view(canvas).first.inflate(2, 2);
    canvas.set_clip(view);  // zoomed in, only part of the map shows
    // What may show, near enough: anything further out is skipped.
    const Rect reach = view.inflate(static_cast<int>(2 * board.cell_width) + UI(20), static_cast<int>(2 * board.cell_height) + UI(20));
    const int width = simulation_->width(), height = simulation_->height();
    const Sun sun = sun_at(sun_turn(), width, DAY_LENGTH, YEAR_LENGTH);
    draw_ground(canvas, board, view, true, &sun);
    const int x0 = std::max(0, static_cast<int>(std::floor((view.x - rect.x) / board.cell_width)) - 1);
    const int x1 = std::min(width, static_cast<int>(std::ceil((view.right() - rect.x) / board.cell_width)) + 1);
    const int y0 = std::max(0, static_cast<int>(std::floor((view.y - rect.y) / board.cell_height)) - 1);
    const int y1 = std::min(height, static_cast<int>(std::ceil((view.bottom() - rect.y) / board.cell_height)) + 1);
    const double cell = std::min(board.cell_width, board.cell_height);
    const auto [smallest, largest] = map_dot_radii(cell);  // zoomed with the map
    const int least = smallest_shown(map_zoom_, 1.0, MAP_ZOOM_MAX);
    const auto light_at = [&](double map_x, double map_y) { return sun_light(sun, map_x, map_y, width, height); };
    const auto lit_way = [&](const SunLight& light) { return light_way(light.east, -light.north); };  // the sun's way on the screen
    int drawn = 0, hidden = 0;
    std::vector<HeardCall> heard;  // this turn's calls, from those drawn, once
    const bool hearing = map_zoom_ >= CALL_HEARING_ZOOM && simulation_->turn() != calls_heard_turn_;
    const double nearness = (map_zoom_ - CALL_HEARING_ZOOM) / (MAP_ZOOM_MAX - CALL_HEARING_ZOOM);
    std::map<std::pair<int, int>, std::vector<const Bitzkey*>> squares;  // those to draw, by square
    for (const auto& agent : simulation_->agents()) {
        const int px = static_cast<int>(py_round(rect.x + (agent->x + 0.5) * board.cell_width));
        const int py = static_cast<int>(py_round(rect.y + (agent->y + 0.5) * board.cell_height));
        if (!reach.contains(px, py)) continue;
        if (!shown(*agent, least)) {  // too small to see from this far out, or filtered out
            if (!filtered_out(*agent)) ++hidden;
            continue;
        }
        ++drawn;
        if (hearing && view.contains(px, py)) hear(*agent, px, view, nearness, heard);
        squares[{agent->x, agent->y}].push_back(agent.get());
    }
    struct Placed {
        const Bitzkey* agent;
        int x, y, reach;
        SunLight light;
    };
    std::vector<Placed> placed;  // each square's in rings round its largest, so none hides another
    for (auto& [square, members] : squares) {
        std::stable_sort(members.begin(), members.end(), [](const Bitzkey* a, const Bitzkey* b) { return a->body[Size] > b->body[Size]; });
        std::vector<int> reaches;
        for (const Bitzkey* agent : members) reaches.push_back(dot_radius(agent->body[Size], largest, smallest) + RING_WIDTH);
        const std::vector<std::pair<double, double>> places = ring_places(reaches);
        const double centre_x = rect.x + (square.first + 0.5) * board.cell_width, centre_y = rect.y + (square.second + 0.5) * board.cell_height;
        const SunLight light = light_at(square.first + 0.5, square.second + 0.5);
        for (std::size_t index = 0; index < members.size(); ++index) {
            placed.push_back({members[index], static_cast<int>(std::lround(centre_x + places[index].first)),
                              static_cast<int>(std::lround(centre_y + places[index].second)), reaches[index], light});
        }
    }
    // Shadows, all drawn at once so where they cross the ground is no darker: away from the sun, as long as it is low.
    {
        SDL_Surface* mask = shadow_mask(canvas);
        Canvas shade(mask);
        shade.set_clip(view);
        bool any = false;
        const auto away = [](const SunLight& light, double tall, double& way_x, double& way_y) {  // the shadow's reach on the screen
            const double length = shadow_length(light) * tall, flat = std::hypot(light.east, light.north);
            if (length <= 0.5 || flat <= 0) return false;
            way_x = -light.east / flat * length;
            way_y = light.north / flat * length;
            return true;
        };
        const auto alpha = [](const SunLight& light) { return static_cast<std::uint8_t>(SHADOW_ALPHA * daylight(light.rise)); };
        const auto block = [&](int x, int y, double share, double tall) {  // a square's worth, `share` of it across, `tall` high
            const SunLight light = light_at(x + 0.5, y + 0.5);
            double way_x = 0, way_y = 0;
            if (!away(light, tall, way_x, way_y)) return;
            const double half = cell * share / 2, mid_x = rect.x + (x + 0.5) * board.cell_width, mid_y = rect.y + (y + 0.5) * board.cell_height;
            shade.polygon(swept_square(mid_x, mid_y, half, way_x, way_y), Color{0, 0, 0, alpha(light)});
            any = true;
        };
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                const int relief = simulation_->relief_at(x, y);
                if (relief == 1) block(x, y, 1.0, RIDGE_TALL * cell);
                else if (relief == 2) block(x, y, 1.0, THICKET_TALL * cell);
                if (simulation_->shelter_at(x, y)) block(x, y, 0.8, 0.7 * cell);
                else if (simulation_->site_at(x, y) > 0) block(x, y, 0.7, 0.3 * cell);
                else if (simulation_->meat_pile_at(x, y) || simulation_->fruit_pile_at(x, y)) block(x, y, 0.5, 0.2 * cell);
            }
        }
        for (const Placed& one : placed) {
            double way_x = 0, way_y = 0;
            if (!away(one.light, one.reach * 2.0 * corpse_opacity(*one.agent), way_x, way_y)) continue;
            shade.polygon(capsule(one.x, one.y, one.x + way_x, one.y + way_y, one.reach * 0.85), Color{0, 0, 0, alpha(one.light)});
            any = true;
        }
        if (any) canvas.blit(mask, 0, 0);
    }
    for (const auto& agent : simulation_->agents()) {  // the way each came this turn, faint, beneath them all
        if (!shown(*agent, least)) continue;
        for (const auto& [x, y] : agent->trail) {
            const int px = static_cast<int>(py_round(rect.x + (x + 0.5) * board.cell_width));
            const int py = static_cast<int>(py_round(rect.y + (y + 0.5) * board.cell_height));
            if ((x == agent->x && y == agent->y) || !reach.contains(px, py)) continue;
            draw_bitzkey(canvas, agent->dna, px, py, dot_radius(agent->body[Size], largest, smallest), RING_WIDTH, agent->alive(), TRAIL_OPACITY,
                         lit_way(light_at(x + 0.5, y + 0.5)));
        }
    }
    map_hits_.clear();
    for (const Placed& one : placed) {
        draw_figure(canvas, *one.agent, one.x, one.y, one.reach - RING_WIDTH, corpse_opacity(*one.agent), lit_way(one.light));
        if (one.agent->alive()) map_hits_.push_back({one.x, one.y, one.reach, one.agent->identifier});
    }
    // The light over it all: full by day, a dim blue by night, warm at dawn and dusk; finer where squares are large.
    {
        const int split = std::clamp(static_cast<int>(cell / 8), 1, 6);
        const double part_w = board.cell_width / split, part_h = board.cell_height / split;
        for (int y = y0; y < y1; ++y) {
            for (int sy = 0; sy < split; ++sy) {
                const int top = static_cast<int>(py_round(rect.y + y * board.cell_height + sy * part_h));
                const int bottom = static_cast<int>(py_round(rect.y + y * board.cell_height + (sy + 1) * part_h));
                for (int x = x0; x < x1; ++x) {
                    for (int sx = 0; sx < split; ++sx) {
                        const SunLight light = light_at(x + (sx + 0.5) / split, y + (sy + 0.5) / split);
                        const double day = daylight(light.rise), glow = twilight(light.rise);
                        if (day >= 1 && glow <= 0) continue;
                        const int left = static_cast<int>(py_round(rect.x + x * board.cell_width + sx * part_w));
                        const int right = static_cast<int>(py_round(rect.x + x * board.cell_width + (sx + 1) * part_w));
                        const Rect part{left, top, right - left, bottom - top};
                        if (day < 1) canvas.fill_rect(part, Color{NIGHT_TINT.r, NIGHT_TINT.g, NIGHT_TINT.b, static_cast<std::uint8_t>(NIGHT_DARK * (1 - day))});
                        if (glow > 0) canvas.fill_rect(part, Color{255, 128, 48, static_cast<std::uint8_t>(TWILIGHT_GLOW * glow)});
                    }
                }
            }
        }
        for (int y = y0; y < y1; ++y) {  // fires glow round them, by night
            for (int x = x0; x < x1; ++x) {
                if (simulation_->fire_at(x, y) <= simulation_->turn()) continue;
                const double night = 1 - daylight(light_at(x + 0.5, y + 0.5).rise);
                if (night > 0.02) {
                    canvas.glow(rect.x + (x + 0.5) * board.cell_width, rect.y + (y + 0.5) * board.cell_height, std::max(6.0, FIRE_GLOW * cell), FIRELIGHT,
                                FIRE_GLOW_STRENGTH * night);
                }
            }
        }
    }
    for (const Placed& one : placed) draw_halos(canvas, *one.agent, one.x, one.y, one.reach - RING_WIDTH);
    if (marquee_from_) {  // the marquee being drawn
        const auto [start_x, start_y, adding] = *marquee_from_;
        int mouse_x = 0, mouse_y = 0;
        SDL_GetMouseState(&mouse_x, &mouse_y);
        if (std::max(std::abs(mouse_x - start_x), std::abs(mouse_y - start_y)) >= UI(MAP_DRAG_THRESHOLD)) {
            const Rect box{std::min(start_x, mouse_x), std::min(start_y, mouse_y), std::abs(mouse_x - start_x) + 1,
                           std::abs(mouse_y - start_y) + 1};
            canvas.fill_rect(box, {245, 238, 206, 40});
            canvas.rect(box, {245, 238, 206}, 1);
        }
    }
    for (int x = 0; x <= width; x += 10) {
        const int px = static_cast<int>(py_round(rect.x + x * board.cell_width));
        canvas.line(px, rect.y, px, rect.bottom(), GRID);
    }
    for (int y = 0; y <= height; y += 10) {
        const int py = static_cast<int>(py_round(rect.y + y * board.cell_height));
        canvas.line(rect.x, py, rect.right(), py, GRID);
    }
    canvas.rect(rect, {80, 99, 85}, 1);
    if (drawn == 0 && hidden > 0) say_too_far(canvas, view);
    canvas.set_clip(std::nullopt);
    if (hearing) {
        calls_heard_turn_ = simulation_->turn();
        calls_heard(heard);
    }
}

void App::draw_sidebar(Canvas& canvas) {
    TTF_Font* font = UI.font(Face::Sans, 15);
    TTF_Font* bold = UI.font(Face::Sans, 22, true);
    TTF_Font* small = UI.font(Face::Sans, 12);
    const int sidebar_x = canvas.width() - sidebar_width(canvas);
    canvas.line(sidebar_x, UI(62), sidebar_x, canvas.height() - UI(58), {54, 68, 62});
    const int x = sidebar_x + UI(20);
    const int width = canvas.width() - x - UI(20);
    const auto alive = simulation_->living();
    std::array<int, 4> counts{};
    for (const Bitzkey* agent : alive) counts[static_cast<std::size_t>(agent->species)] += 1;
    canvas.text(bold, format("TURN  %05d", simulation_->turn()), {232, 236, 219}, x, UI(78));
    canvas.text(small, format("%zu ALIVE    %d LOST", alive.size(), simulation_->deaths()), {157, 177, 159}, x, UI(108));
    const int turn = simulation_->turn();
    canvas.text_at(font, format("MONTH %d, YEAR %d", month(turn), year(turn)), {232, 236, 219}, [&](Rect& box) { box.topright_at(x + width, UI(84)); });
    canvas.text_at(small, upper(SEASONS[static_cast<std::size_t>(season(turn))]),
                   season(turn) % 2 ? Color{140, 185, 230} : Color{157, 177, 159},
                   [&](Rect& box) { box.topright_at(x + width, UI(108)); });
    canvas.line(x, UI(138), x + width, UI(138), {54, 68, 62});
    canvas.text(font, "POPULATION", {220, 229, 211}, x, UI(153));
    for (std::size_t index = 0; index < SPECIES.size(); ++index) {
        const int y = UI(184 + static_cast<int>(index) * 23);
        canvas.text(small, upper(SPECIES[index]), {149, 170, 150}, x, y);
        canvas.text(font, std::to_string(counts[index]), {231, 236, 222}, x + width - UI(32), y);
    }
    canvas.line(x, UI(286), x + width, UI(286), {54, 68, 62});
    add_button_.reset();
    catalog_button_.reset();
    deaths_button_.reset();
    brains_button_.reset();
    if (show_insights_) {
        draw_insights(canvas, x, width);
        return;
    }
    canvas.text(UI.fitting(font, "SELECTED BITZKEY", width - UI(140)), "SELECTED BITZKEY", {220, 229, 211}, x, UI(301));  // beside INSPECT BRAINS
    const Bitzkey* agent = selected();
    if (!agent) {
        canvas.text(small, "Click a dot to inspect its genome.", {146, 165, 149}, x, UI(332));
        canvas.text(small, "Living: click its current position.", {116, 139, 124}, x, UI(352));
        if (!graph_.selection().empty()) {
            canvas.text(small, format("%zu picked on the colour graph, ringed on the map.", graph_.selection().size()),
                        {238, 183, 110}, x, UI(380));
        }
        return;
    }

    draw_details(canvas, *agent, x, [](int offset) { return UI(332 + offset); }, width, true, simulation_->temperature(agent->y), {}, false);
    {  // its portrait in the room the details leave beside the social background, as large as fits with its marks
        const Rect room = portrait_room();
        PortraitMarks marks = marks_of(*agent, true);
        const bool wagon = marks.wagon;
        marks.wagon = false;  // drawn to its left instead, under the social background, where there is room
        // At the panel's right, below the last row and above the body's rows, its title written above instead of its stars.
        marks.stars = false;
        const int radius = UI(13), ring = std::max(RING_WIDTH, radius * 2 / 5);
        const int cx = room.right() - radius - ring - UI(10), cy = UI(332 + 198);
        const PortraitSpots spots = draw_portrait(canvas, *agent, cx, cy, radius, ring, agent->alive(), marks);
        if (wagon) draw_wagon(canvas, cx - radius - ring - UI(26), room.bottom() - UI(10), UI(20));
        if (spots.flag) herd_flags_.emplace_back(*spots.flag, agent->identifier);
        if (spots.leader) leader_chips_.emplace_back(*spots.leader, marks.leader->identifier);
    }
    {  // the mouse over a colour chit: that word, gene by gene
        int mouse_x = 0, mouse_y = 0;
        SDL_GetMouseState(&mouse_x, &mouse_y);
        for (int part = 0; part < 3; ++part) {
            if (genome_swatches()[static_cast<std::size_t>(part)].contains(mouse_x, mouse_y)) word_popup_ = part;
        }
        for (const auto& [spot_rect, spot] : trait_spots()) {
            if (spot_rect.contains(mouse_x, mouse_y)) trait_popup_ = spot;
        }
    }
    if (agent->brain) {  // a living animal: its brain can be inspected, beside the heading
        brains_button_ = Rect{x + width - UI(130), UI(299), UI(130), UI(26)};
        canvas.rect(*brains_button_, {44, 57, 52}, 0, UI(5));
        canvas.label(UI.font(Face::Sans, 13, true), "INSPECT BRAINS", {220, 229, 211}, *brains_button_);
        tooltip(*brains_button_, "A table of the selected Bitzkey's brain: its chance of choosing each action in each standard situation. Pauses the world.");
    }
    canvas.text(small, "C  copy as JSON      A  export      K  catalog", {116, 139, 124}, x, UI(735));
    const bool chosen = std::any_of(export_list_.begin(), export_list_.end(),
                                    [agent](const ExportEntry& entry) { return entry.identifier == agent->identifier; });
    const int half = (width - UI(8)) / 2;
    add_button_ = Rect{x, UI(753), half, UI(28)};
    catalog_button_ = Rect{x + half + UI(8), UI(753), width - half - UI(8), UI(28)};
    canvas.rect(*catalog_button_, {44, 57, 52}, 0, UI(5));
    canvas.text_at(UI.font(Face::Sans, 13, true), "ADD TO CATALOG", {220, 229, 211},
                   [&](Rect& box) { box.center_at(catalog_button_->centerx(), catalog_button_->centery()); });
    canvas.rect(*add_button_, {44, 57, 52}, 0, UI(5));
    if (chosen) canvas.rect(*add_button_, {238, 183, 110}, 1, UI(5));
    canvas.text_at(UI.font(Face::Sans, 13, true), chosen ? "REMOVE FROM EXPORT" : "ADD TO EXPORT",
                   chosen ? Color{238, 183, 110} : Color{220, 229, 211},
                   [&](Rect& box) { box.center_at(add_button_->centerx(), add_button_->centery()); });
    tooltip(*add_button_, "Toggle: put the selected Bitzkey on the export list, or take it off. Works with EXPORT ALL SELECTED below, which saves everyone on the list.");
    tooltip(*catalog_button_, "Save the selected Bitzkey to the catalog, to keep it and bring it into other worlds. OPEN CATALOG shows what the catalog holds.");
}

Rect App::insights_view() const {
    const int sidebar = std::min(UI(340), std::max(UI(290), window_.width() / 3));
    const int top = UI(INSIGHTS_TOP);
    return {window_.width() - sidebar + 1, top, sidebar - 1, window_.height() - UI(58) - top};
}

Rect App::scroll_track() const {
    const Rect view = insights_view();
    return {window_.width() - UI(11), view.y + UI(4), UI(6), view.h - UI(8)};
}

int App::max_scroll() const { return std::max(0, insights_height_ - insights_view().h); }

std::optional<Rect> App::scroll_thumb() const {
    // The scroll bar's thumb, sized to the share of the panel in view; none when it all fits.
    const Rect track = scroll_track();
    const int most = max_scroll();
    if (!most) return std::nullopt;
    const int height = std::max(UI(24), track.h * insights_view().h / insights_height_);
    return Rect{track.x, track.y + (track.h - height) * insights_scroll_ / most, track.w, height};
}

void App::scroll_to(int scroll) { insights_scroll_ = std::max(0, std::min(max_scroll(), scroll)); }

bool App::scroll_event(const SDL_Event& event) {
    // Scroll the insights panel with the wheel over the sidebar, or by dragging its thumb.
    const Rect view = insights_view();
    if (event.type == SDL_MOUSEWHEEL) {
        int mouse_x = 0, mouse_y = 0;
        SDL_GetMouseState(&mouse_x, &mouse_y);
        if (!view.contains(mouse_x, mouse_y)) return false;
        scroll_to(insights_scroll_ - event.wheel.y * UI(48));
        return true;
    }
    if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
        const Rect track = scroll_track();
        auto thumb = scroll_thumb();
        if (!thumb || !track.inflate(UI(8), 0).contains(event.button.x, event.button.y)) return false;
        if (!thumb->contains(event.button.x, event.button.y)) {  // a click on the track jumps the thumb there
            scroll_to((event.button.y - track.y - thumb->h / 2) * max_scroll() / std::max(1, track.h - thumb->h));
            thumb = scroll_thumb();
        }
        scroll_grip_ = event.button.y - thumb->y;
        return true;
    }
    if (event.type == SDL_MOUSEMOTION && scroll_grip_) {
        const Rect track = scroll_track();
        if (const auto thumb = scroll_thumb()) {
            scroll_to((event.motion.y - *scroll_grip_ - track.y) * max_scroll() / std::max(1, track.h - thumb->h));
        }
        return true;
    }
    if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT && scroll_grip_) {
        scroll_grip_.reset();
        return true;
    }
    return false;
}

namespace {
// What each line of LIFE in the insights panel is, for its tooltip (each action's is action_about).
constexpr std::array<const char*, 9> LIFE_ABOUT = {
    "How many of each species are alive.",
    "Average body size, from 0 to 7.",
    "Average age, in turns.",
    "Average generation: how many forebears lie between them and the world's first.",
    "Average hunger: 0% is full, 100% starving.",
    "Average health, as a share of each one's greatest.",
    "Average number of children each has had.",
    "Average herd instinct: how strongly they keep together.",
    "Average rivalry: how crowded their hunting ground is with others of their kind. Hunters only."};
}  // namespace

void App::draw_insights(Canvas& canvas, int x, int width) {
    // What the animals are doing and what they are like, by species, scrolled within the sidebar.
    // Lengths are in design pixels from the top of the sidebar.
    const Insights& insights = simulation_->insights();
    TTF_Font* font = UI.font(Face::Sans, 15);
    TTF_Font* small = UI.font(Face::Sans, 12);
    TTF_Font* mono = UI.font(Face::Mono, 14);
    scroll_to(insights_scroll_);
    const int offset = insights_scroll_;
    canvas.set_clip(insights_view());
    const auto at = [offset](double y) { return UI(y) - offset; };

    std::array<int, 3> columns{};
    for (std::size_t index = 0; index < ANIMALS.size(); ++index) {
        columns[index] = x + UI(96) + static_cast<int>(index) * (width - UI(96)) / static_cast<int>(ANIMALS.size());
    }
    const auto heading = [&](const char* title, const char* note, double y) {
        canvas.text(font, title, {220, 229, 211}, x, at(y));
        canvas.text(small, note, {116, 139, 124}, x, at(y + 22));
        for (std::size_t index = 0; index < ANIMALS.size(); ++index) {
            canvas.text(small, upper(species_name(ANIMALS[index]).substr(0, 4)), {149, 170, 150}, columns[index], at(y + 46));
        }
        return y + 66;
    };

    {  // every death so far, opened from the top of the panel
        const Rect button{x + width - UI(130), at(INSIGHTS_TOP + 9), UI(130), UI(26)};
        const Rect view = insights_view();
        if (button.bottom() > view.y && button.y < view.bottom()) {
            deaths_button_ = button.clip(view);
            canvas.rect(button, {44, 57, 52}, 0, UI(5));
            canvas.label(UI.font(Face::Sans, 13, true), "DEATH REPORT", {220, 229, 211}, button);
            tooltip(*deaths_button_, "Every death in this world so far: by cause and species, who killed whom, what the killers were doing, and the deadliest killers.");
        }
    }
    const auto row_hint = [&](double y, double height, const char* text) {  // an entry's tooltip, where it is in view
        const Rect row{x, at(y), width, UI(height)}, view = insights_view();
        if (row.bottom() > view.y && row.y < view.bottom()) tooltip(row.clip(view), text);
    };
    double y = heading("BEHAVIOUR", "% of chances taken, recent turns", INSIGHTS_TOP + 11);
    const auto topic_heading = [&](int topic) {  // a topic's name over its actions
        canvas.text(small, std::string(ACTION_TOPICS[static_cast<std::size_t>(topic)]), {220, 229, 211}, x, at(y + 4));
        y += 21;
    };
    for (const auto& [topic, actions] : actions_by_topic()) {
        topic_heading(topic);
        for (const int action : actions) {
            row_hint(y, 17, action_about(action));
            canvas.text(small, upper(ACTIONS[static_cast<std::size_t>(action)]), {149, 170, 150}, x, at(y));
            for (std::size_t index = 0; index < ANIMALS.size(); ++index) {
                const auto rate = insights.rate(action, ANIMALS[index]);
                canvas.text(mono, rate.share ? py_percent(*rate.share, 4) : "  -", {231, 236, 222}, columns[index], at(y));
            }
            y += 17;
        }
    }

    std::array<std::vector<const Bitzkey*>, 3> members;
    for (const Bitzkey* agent : simulation_->living()) {
        for (std::size_t index = 0; index < ANIMALS.size(); ++index) {
            if (agent->species == ANIMALS[index]) members[index].push_back(agent);
        }
    }
    const auto average = [&](std::size_t index, auto value) -> std::optional<double> {
        if (members[index].empty()) return std::nullopt;
        double total = 0;
        for (const Bitzkey* agent : members[index]) total += value(*agent);
        return total / static_cast<double>(members[index].size());
    };
    const auto shown = [](std::optional<double> value, const char* pattern) {
        return value ? format(pattern, *value) : std::string("-");
    };
    const auto percent = [](std::optional<double> value) { return value ? py_percent(*value, 0) : std::string("-"); };
    const auto right4 = [](const std::string& text) { return text.size() >= 4 ? text : std::string(4 - text.size(), ' ') + text; };

    y = heading("LIFE", "averages of the living", y + 10);
    using Row = std::pair<const char*, std::function<std::string(std::size_t)>>;
    const std::vector<Row> rows = {
        {"ALIVE", [&](std::size_t i) { return std::to_string(members[i].size()); }},
        {"SIZE", [&](std::size_t i) { return shown(average(i, [](const Bitzkey& a) { return static_cast<double>(a.body[Size]); }), "%.1f"); }},
        {"AGE", [&](std::size_t i) { return shown(average(i, [](const Bitzkey& a) { return static_cast<double>(a.age); }), "%.0f"); }},
        {"GENERATION", [&](std::size_t i) { return shown(average(i, [](const Bitzkey& a) { return static_cast<double>(a.generation); }), "%.1f"); }},
        {"HUNGER", [&](std::size_t i) { return percent(average(i, [](const Bitzkey& a) { return std::min(100.0, a.hunger) / 100; })); }},
        {"HEALTH", [&](std::size_t i) { return percent(average(i, [](const Bitzkey& a) { return std::max(0.0, a.health) / a.max_health; })); }},
        {"CHILDREN", [&](std::size_t i) { return shown(average(i, [](const Bitzkey& a) { return static_cast<double>(a.children); }), "%.1f"); }},
        {"HERDING", [&](std::size_t i) { return percent(average(i, [](const Bitzkey& a) { return a.herd_instinct(); })); }},
        {"RIVALRY", [&](std::size_t i) {
             return ANIMALS[i] == Species::Grazer ? std::string("-") : percent(average(i, [](const Bitzkey& a) { return a.rivalry; }));
         }},
    };
    std::size_t line = 0;
    for (const auto& [label, value] : rows) {
        row_hint(y, 17, LIFE_ABOUT[line++]);
        canvas.text(small, label, {149, 170, 150}, x, at(y));
        for (std::size_t index = 0; index < ANIMALS.size(); ++index) {
            canvas.text(mono, right4(value(index)), {231, 236, 222}, columns[index], at(y));
        }
        y += 17;
    }

    y = heading("TEMPERAMENT", "average now; green above inborn, amber below", y + 14);
    for (int trait = 0; trait < TEMPERAMENT_COUNT; ++trait) {
        row_hint(y, 17, temperament_about(trait));
        canvas.text(small, upper(TEMPERAMENT[static_cast<std::size_t>(trait)]), {149, 170, 150}, x, at(y));
        for (std::size_t index = 0; index < ANIMALS.size(); ++index) {
            const auto now = average(index, [trait](const Bitzkey& a) { return a.mind[static_cast<std::size_t>(trait)]; });
            if (!now) {
                canvas.text(mono, "   -", {231, 236, 222}, columns[index], at(y));
                continue;
            }
            const double shift = *now - *average(index, [trait](const Bitzkey& a) {
                return static_cast<double>(a.inborn[static_cast<std::size_t>(trait)]);
            });
            const Color colour = std::abs(shift) < 0.25 ? Color{231, 236, 222} : shift > 0 ? Color{131, 205, 143} : Color{238, 183, 110};
            canvas.text(mono, format("%4.1f", *now), colour, columns[index], at(y));
        }
        y += 17;
    }

    canvas.text(font, "KEENEST BY ACTION", {220, 229, 211}, x, at(y + 14));
    canvas.text(small, "the group most likely to take each chance", {116, 139, 124}, x, at(y + 36));
    y += 60;
    bool any = false;
    for (const auto& [topic, actions] : actions_by_topic()) {
        bool headed = false;
        for (const int action : actions) {
            const auto groups = insights.extremes(action, 1, false);
            if (groups.empty()) continue;
            if (!headed) topic_heading(topic);
            headed = true;
            row_hint(y, 18, action_about(action));
            canvas.text(small, upper(ACTIONS[static_cast<std::size_t>(action)]), {149, 170, 150}, x, at(y));
            canvas.text(small, fit(groups[0].label, width - UI(124)), {175, 192, 172}, x + UI(76), at(y));
            canvas.text(mono, py_percent(groups[0].share, 4), {231, 236, 222}, x + width - UI(40), at(y));
            y += 18;
            any = true;
        }
    }
    if (!any) {
        canvas.text(small, "not enough chances yet", {116, 139, 124}, x, at(y));
        y += 18;
    }

    insights_height_ = UI(y + 12) - UI(INSIGHTS_TOP);
    canvas.set_clip(std::nullopt);
    if (const auto thumb = scroll_thumb()) {
        canvas.rect(scroll_track(), {36, 49, 47}, 0, UI(3));
        canvas.rect(*thumb, scroll_grip_ ? Color{238, 183, 110} : Color{96, 120, 104}, 0, UI(3));
    }
}

std::string App::fit(const std::string& text, int width) const {
    // Shorten text in the small font, with an ellipsis, to fit the width: footer notes, and group
    // names in the insights panel.
    TTF_Font* small = UI.font(Face::Sans, 12);
    std::string shortened = tr(text);  // shortened in the language it is shown in
    const AsShown measuring;
    if (Canvas::text_width(small, shortened) <= width) return as_shown(shortened);
    while (!shortened.empty() && Canvas::text_width(small, shortened + "...") > width) pop_character(shortened);
    while (!shortened.empty() && shortened.back() == ' ') shortened.pop_back();
    return as_shown(shortened + "...");
}

void App::draw_footer(Canvas& canvas) {
    TTF_Font* small = UI.font(Face::Sans, 12);
    const int height = canvas.height();
    canvas.fill_rect({0, height - UI(52), canvas.width(), UI(52)}, {27, 37, 37});
    const std::string turn_label = format("TURN  %d", simulation_->turn());
    canvas.text(small, turn_label, {158, 181, 160}, UI(22), height - UI(36));
    TTF_Font* button_font = UI.font(Face::Sans, 13, true);
    const std::string label = format("EXPORT ALL SELECTED (%zu)", export_list_.size());
    const bool any = !export_list_.empty();
    export_button_ = Rect{0, 0, Canvas::text_width(button_font, label) + UI(32), UI(34)}.midright_at(canvas.width() - UI(20), height - UI(26));
    canvas.rect(export_button_, any ? Color{238, 183, 110} : Color{44, 57, 52}, 0, UI(6));
    canvas.label(button_font, label, any ? Color{19, 26, 27} : Color{220, 229, 211}, export_button_);
    open_button_ = Rect{0, 0, Canvas::text_width(button_font, "OPEN CATALOG") + UI(32), UI(34)}.midright_at(export_button_.x - UI(10),
                                                                                                         height - UI(26));
    canvas.rect(open_button_, {44, 57, 52}, 0, UI(6));
    canvas.label(button_font, "OPEN CATALOG", {220, 229, 211}, open_button_);
    const bool changed = !rules::changed(rules::current()).empty();  // amber while this world plays by changed rules
    advanced_button_ = Rect{0, 0, Canvas::text_width(button_font, "ADVANCED") + UI(32), UI(34)}.midright_at(open_button_.x - UI(10),
                                                                                                        height - UI(26));
    canvas.rect(advanced_button_, changed ? Color{238, 183, 110} : Color{44, 57, 52}, 0, UI(6));
    canvas.label(button_font, "ADVANCED", changed ? Color{19, 26, 27} : Color{220, 229, 211}, advanced_button_);
    save_button_ = Rect{0, 0, Canvas::text_width(button_font, "SAVE WORLD") + UI(32), UI(34)}.midright_at(advanced_button_.x - UI(10),
                                                                                                       height - UI(26));
    canvas.rect(save_button_, {44, 57, 52}, 0, UI(6));
    canvas.label(button_font, "SAVE WORLD", {220, 229, 211}, save_button_);
    const bool pooled = pool_.bound();  // green while workers share its thinking
    workers_button_ = Rect{0, 0, Canvas::text_width(button_font, "WORKERS") + UI(32), UI(34)}.midright_at(save_button_.x - UI(10),
                                                                                                     height - UI(26));
    canvas.rect(workers_button_, pooled ? Color{131, 205, 143} : Color{44, 57, 52}, 0, UI(6));
    canvas.label(button_font, "WORKERS", pooled ? Color{19, 26, 27} : Color{220, 229, 211}, workers_button_);
    tooltip(export_button_, "Export everyone on the export list to a file, the count showing how many. Works with ADD TO EXPORT in the sidebar, which puts the selected Bitzkey on the list.");
    tooltip(open_button_, "Look through the catalog of saved Bitzkeys. Works with ADD TO CATALOG in the sidebar, which saves the selected one there.");
    tooltip(advanced_button_, "This world's rules, to read and change. Amber while the world plays by changed rules.");
    tooltip(save_button_, "Save the whole world to a file, to load and carry on later.");
    tooltip(workers_button_, "Other computers running Bitzkey that share this world's thinking. Green while workers are helping.");
    const int left = std::max(UI(185), UI(22) + Canvas::text_width(small, turn_label) + UI(24));  // clear of the turn, however long
    const int room = workers_button_.x - left - UI(16);
    if (SDL_GetTicks() < message_until_) {
        footer_lines(canvas, message_, left, room, {238, 183, 110});
        return;
    }
    footer_lines(canvas,
                 "SPACE  pause   -/+  speed   RIGHT  step   WHEEL / Z  zoom   I  insights   B  report   "
                 "G  graph   E  export   R  restart   TAB  next   F8  colour-blind   F9  text size   F11  window   ESC  menu",
                 left, room, {187, 199, 181});
}

std::vector<std::string> App::wrapped(const std::string& english, int width) const {
    TTF_Font* small = UI.font(Face::Sans, 12);
    const std::string text = tr(english);  // wrapped in the language it is shown in
    const AsShown measuring;
    if (Canvas::text_width(small, text) <= width) return {text};
    const std::string gap = text.find("   ") != std::string::npos ? "   " : " ";
    std::vector<std::string> parts;
    for (std::size_t start = 0;;) {
        const std::size_t end = text.find(gap, start);
        parts.push_back(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) break;
        start = end + gap.size();
    }
    std::string first = parts[0];
    std::size_t taken = 1;
    while (taken < parts.size() && Canvas::text_width(small, first + gap + parts[taken]) <= width) first += gap + parts[taken++];
    if (taken == parts.size()) return {fit(first, width)};
    std::string rest = parts[taken];
    for (std::size_t index = taken + 1; index < parts.size(); ++index) rest += gap + parts[index];
    return {fit(first, width), fit(rest, width)};
}

void App::footer_lines(Canvas& canvas, const std::string& text, int left, int width, Color color) const {
    TTF_Font* small = UI.font(Face::Sans, 12);
    const int height = canvas.height();
    const std::vector<std::string> lines = wrapped(text, width);
    if (lines.size() == 1) {
        canvas.text(small, lines[0], color, left, height - UI(36));
        return;
    }
    canvas.text(small, lines[0], color, left, height - UI(44));
    canvas.text(small, lines[1], color, left, height - UI(28));
}

}  // namespace bitzkey::ui

namespace bitzkey::ui {

void App::hear_disasters() {
    if (!simulation_) return;
    const auto& all = simulation_->disasters();
    if (disasters_world_ != simulation_.get() || disasters_heard_ > all.size()) {
        disasters_world_ = simulation_.get();
        disasters_heard_ = all.size();
        return;
    }
    bool rumble = false, rocks = false;
    for (; disasters_heard_ < all.size(); ++disasters_heard_) {
        const Simulation::Disaster& d = all[disasters_heard_];
        if (d.kind == "tremor") {
            rumble = true;
            rocks = rocks || d.closed > 0;
        } else if (d.kind == "crevasse") {
            rocks = true;
        }
    }
    if (rumble) quake_heard(RumbleSound);
    if (rocks) quake_heard(RocksSound);
}

}  // namespace bitzkey::ui
