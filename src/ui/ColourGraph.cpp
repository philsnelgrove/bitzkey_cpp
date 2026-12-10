#include "ui/ColourGraph.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <unordered_map>
#include <unordered_set>

#include "core/PyFormat.hpp"
#include "ui/Icons.hpp"
#include "ui/Inspector.hpp"
#include "ui/Language.hpp"
#include "ui/Look.hpp"

namespace bitzkey::ui {


namespace {
constexpr int BAR_PIXELS = 5;          // target width of one bar
constexpr int DRAG_THRESHOLD = 4;      // a press that moves less than this (design pixels) is a click
constexpr double DIM = 0.75;           // how far unselected Bitzkeys fade toward the background
constexpr double FUTURE_DIM = 0.55;    // how far turns after the present fade, once rewound
constexpr int MIN_VIEW = 10;           // the fewest turns the graph zooms in to
constexpr double ZOOM_STEP = 0.8;      // each wheel notch shows this share of the turns before it
constexpr double HEIGHT_ZOOM_MAX = 32.0;  // the closest the graph zooms into its height, times the whole
constexpr Color BACKGROUND{30, 40, 40};
constexpr int MENU_ROW = 18;           // design pixels per item of the sort menu: small enough for every trait to fit
constexpr int YEAR_LABEL_SPACING = 56; // design pixels the year labels on the timeline keep apart, at least
constexpr int FIRST_CLIMATE_SORT = SORT_COUNT - static_cast<int>(CLIMATE_SORTS.size());

// The text, cut short with an ellipsis if it is wider than `width`.
std::string fit_text(const std::string& text, TTF_Font* font, int width) {
    std::string shortened = tr(text);  // shortened in the language it is shown in
    const AsShown measuring;
    if (Canvas::text_width(font, shortened) <= width) return as_shown(shortened);
    while (!shortened.empty() && Canvas::text_width(font, shortened + "...") > width) pop_character(shortened);
    while (!shortened.empty() && shortened.back() == ' ') shortened.pop_back();
    return as_shown(shortened + "...");
}

// The genome's word for a part: 0 the ring, 1 the dot, 2 the social background.
// The species' own colours, a colour-blind safe set (Okabe and Ito's), as words: plant, grazer, omnivore, predator.
constexpr std::array<std::uint32_t, 4> SPECIES_WORDS = {(255u - 0) << 24 | (255u - 158) << 16 | (255u - 115) << 8,
                                                        (255u - 86) << 24 | (255u - 180) << 16 | (255u - 233) << 8,
                                                        (255u - 230) << 24 | (255u - 159) << 16 | (255u - 0) << 8,
                                                        (255u - 213) << 24 | (255u - 94) << 16 | (255u - 0) << 8};

std::uint32_t word_of(Dna dna, int part) {
    if (part == 3) return SPECIES_WORDS[static_cast<std::size_t>(decode_body(dna)[SpeciesTrait] % 4)];
    return part == 0 ? body_word(dna) : part == 1 ? mind_word(dna) : social_word(dna);
}

Color colour_of(Dna dna, int part) {
    const Rgb rgb = color_from_word(word_of(dna, part));
    if (part == 3) return {static_cast<std::uint8_t>(rgb.r), static_cast<std::uint8_t>(rgb.g), static_cast<std::uint8_t>(rgb.b)};  // already safe
    return to_color(rgb);
}

constexpr std::array<const char*, 4> TITLES = {"RING / BODY", "DOT / MIND", "SOCIAL BACKGROUND", "SPECIES"};

Color faded(Color colour, double amount) {
    const auto channel = [amount](int value, int back) {
        return static_cast<std::uint8_t>(py_round(value + (back - value) * amount));
    };
    return {channel(colour.r, BACKGROUND.r), channel(colour.g, BACKGROUND.g), channel(colour.b, BACKGROUND.b)};
}

std::string format(const char* pattern, auto... values) {
    char buffer[256];
    std::snprintf(buffer, sizeof buffer, pattern, values...);
    return buffer;
}

// Python's format(value, "g"), for the chart's axis labels.
std::string general(double value) {
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%g", value);
    return buffer;
}
}  // namespace

double nice_ceiling(double value) {
    double scale = 1;
    while (true) {
        for (const int step : {1, 2, 5}) {
            if (step * scale >= value) return step * scale;
        }
        scale *= 10;
    }
}

std::string sort_name(int sort) {
    if (sort == 0) return "colour";
    if (sort >= FIRST_CLIMATE_SORT) return std::string(CLIMATE_SORTS[static_cast<std::size_t>(sort - FIRST_CLIMATE_SORT)]);
    if (sort <= TEMPERAMENT_COUNT) return std::string(TEMPERAMENT[static_cast<std::size_t>(sort - 1)]);
    return std::string(BODY_TRAITS[static_cast<std::size_t>(sort - TEMPERAMENT_COUNT)]);
}

std::string sort_label(int sort) {
    if (sort == 0) return "Colour value";
    std::string name = sort_name(sort);
    name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    return name;
}

int sort_value(Dna dna, int sort) {
    if (sort == 0) return 0;
    if (sort >= FIRST_CLIMATE_SORT) {
        const Climate climate = decode_climate(dna);
        return sort == FIRST_CLIMATE_SORT ? climate.temperature : sort == FIRST_CLIMATE_SORT + 1 ? climate.heat : climate.cold;
    }
    if (sort <= TEMPERAMENT_COUNT) return decode_temperament(dna)[static_cast<std::size_t>(sort - 1)];
    return decode_body(dna)[static_cast<std::size_t>(sort - TEMPERAMENT_COUNT)];
}

void ColourGraph::reset() {
    select({}, Mode::Replace);
    unzoom();
}

void ColourGraph::unzoom() {
    view_.reset();
    pinned_ = false;
    height_zoom_ = 1.0;
    floor_ = 0.0;
}

void ColourGraph::keep_only(const std::set<int>& alive) {
    if (std::all_of(selection_.begin(), selection_.end(), [&](int identifier) { return alive.contains(identifier); })) return;
    std::set<int> living;
    std::set_intersection(selection_.begin(), selection_.end(), alive.begin(), alive.end(), std::inserter(living, living.end()));
    select(living, Mode::Replace);
}

void ColourGraph::select(const std::set<int>& picked, Mode mode) {
    std::set<int> result;
    switch (mode) {
        case Mode::Add:
            result = selection_;
            result.insert(picked.begin(), picked.end());
            break;
        case Mode::Remove:
            std::set_difference(selection_.begin(), selection_.end(), picked.begin(), picked.end(), std::inserter(result, result.end()));
            break;
        case Mode::Toggle:
            std::set_symmetric_difference(selection_.begin(), selection_.end(), picked.begin(), picked.end(),
                                          std::inserter(result, result.end()));
            break;
        default:
            result = picked;
            break;
    }
    selection_ = std::move(result);
    ++selection_version_;
}

std::pair<int, int> ColourGraph::window() const {
    if (!view_) return {start_, now_};  // from the first turn it holds: since the world began, or the graph restarted
    if (pinned_) return {std::max(start_, now_ - (view_->second - view_->first)), now_};  // kept at the latest turn
    return {std::max(start_, view_->first), std::min(now_, view_->second)};
}

int ColourGraph::turn_at(int x) const {
    const Rect chart = layout().chart;
    const auto [first, last] = window();
    const int turns = last - first + 1;
    const long long offset = static_cast<long long>(x - chart.x) * turns;
    const int width = std::max(1, chart.w);
    const long long step = offset >= 0 ? offset / width : -((-offset + width - 1) / width);  // floor division
    return std::max(first, std::min(last, first + static_cast<int>(step)));
}

int ColourGraph::x_of(int turn) const {
    const Rect chart = layout().chart;
    const auto [first, last] = window();
    return static_cast<int>(py_round(chart.x + (turn - first + 0.5) * chart.w / (last - first + 1)));
}

void ColourGraph::zoom(int notches, int x) {
    const auto [first, last] = window();
    const int span = last - first + 1;
    const int whole = now_ - start_ + 1;
    const int new_span = std::max(MIN_VIEW, static_cast<int>(py_round(span * std::pow(ZOOM_STEP, notches))));
    if (new_span >= whole) {
        view_.reset();
        return;
    }
    if (!view_ || pinned_) {  // reaching the latest turn, it stays pinned there, the living in view
        view_ = std::pair{now_ + 1 - new_span, now_};
        pinned_ = true;
        return;
    }
    const int centre = turn_at(x);
    int new_first = static_cast<int>(py_round(centre - static_cast<double>(centre - first) * new_span / span));
    new_first = std::max(start_, std::min(now_ + 1 - new_span, new_first));
    view_ = std::pair{new_first, new_first + new_span - 1};
    pinned_ = view_->second >= now_;
}

void ColourGraph::zoom_height(int notches, int y) {
    const Rect chart = layout().chart;
    const double up = static_cast<double>(chart.bottom() - y) / std::max(1, chart.h);  // the pointer's height, as a share
    const double share = floor_ + up / height_zoom_;
    height_zoom_ = std::max(1.0, std::min(HEIGHT_ZOOM_MAX, height_zoom_ * std::pow(1 / ZOOM_STEP, notches)));
    set_floor(share - up / height_zoom_);
}

void ColourGraph::set_floor(double floor) { floor_ = std::max(0.0, std::min(1 - 1 / height_zoom_, floor)); }

void ColourGraph::drag(int start_x, int start_y, std::pair<int, int> view, double floor, int x, int y) {
    const Rect chart = layout().chart;
    if (view_) {
        const auto [first, last] = view;
        const int span = last - first + 1;
        const int shift = static_cast<int>(py_round(static_cast<double>(x - start_x) * span / std::max(1, chart.w)));
        const int new_first = std::max(start_, std::min(now_ + 1 - span, first - shift));
        view_ = std::pair{new_first, new_first + span - 1};
        pinned_ = view_->second >= now_;
    }
    set_floor(floor + static_cast<double>(y - start_y) / std::max(1, chart.h) / height_zoom_);
}

void ColourGraph::pan(int notches) {
    if (!view_) return;
    const auto [first, last] = window();
    const int span = last - first + 1;
    const int new_first = std::max(start_, std::min(now_ + 1 - span, first + notches * std::max(1, span / 10)));
    view_ = std::pair{new_first, new_first + span - 1};
    pinned_ = view_->second >= now_;
}

ColourGraph::Layout ColourGraph::layout() const {
    Layout places;
    places.panel = Rect{0, 0, std::min(UI(940), width_ - UI(60)), std::min(UI(620), height_ - UI(90))}.center_at(width_ / 2, height_ / 2);
    const Rect& panel = places.panel;
    places.chart = {panel.x + UI(64), panel.y + UI(106), panel.w - UI(92), panel.h - UI(210)};
    int toggle_left = places.chart.x + UI(52);  // after "SHOW"
    for (Rect& toggle : places.species) {
        toggle = {toggle_left, panel.y + UI(76), UI(118), UI(22)};
        toggle_left += UI(118 + 8);
    }
    places.timeline = {places.chart.x, places.chart.bottom() + UI(4), places.chart.w, UI(24)};
    int right = panel.right() - UI(24);
    for (const auto& [button, width] : {std::pair{&places.save, 76}, std::pair{&places.copy, 76},
                                        std::pair{&places.clear, 76}, std::pair{&places.sort, 170}}) {
        *button = {right - UI(width), panel.y + UI(18), UI(width), UI(30)};
        right -= UI(width + 8);
    }
    int bottom_right = panel.right() - UI(24);  // beneath the timeline, at the right
    if (ended_) {
        places.map = Rect{bottom_right - UI(140), places.timeline.bottom() + UI(6), UI(140), UI(28)};
        bottom_right = places.map->x - UI(8);
    }
    places.catalog = Rect{bottom_right - UI(150), places.timeline.bottom() + UI(6), UI(150), UI(28)};
    places.renew = Rect{places.catalog.x - UI(8) - UI(310), places.timeline.bottom() + UI(6), UI(310), UI(28)};
    places.open = Rect{panel.right() - UI(24) - UI(130), panel.bottom() - UI(33), UI(130), UI(26)};
    return places;
}

std::vector<std::pair<int, Rect>> ColourGraph::menu_items() const {
    // Under the sort button, a small gap before the mind traits, the social traits, the body traits and the
    // climate genes.
    const Rect button = layout().sort;
    std::vector<std::pair<int, Rect>> items;
    int top = button.bottom() + UI(2);
    for (int sort = 0; sort < SORT_COUNT; ++sort) {
        if (sort == 1 || sort == 1 + DOT_TRAIT_COUNT || sort == 1 + TEMPERAMENT_COUNT || sort == FIRST_CLIMATE_SORT) top += UI(6);
        items.emplace_back(sort, Rect{button.x, top, button.w, UI(MENU_ROW)});
        top += UI(MENU_ROW);
    }
    return items;
}

Rect ColourGraph::box_between(int x1, int y1, int x2, int y2) {
    return {std::min(x1, x2), std::min(y1, y2), std::abs(x2 - x1) + 1, std::abs(y2 - y1) + 1};
}

std::optional<int> ColourGraph::bitzkey_at(int x, int y) const {
    for (const Bar& bar : bars_) {
        if (bar.left <= x && x < bar.right) {
            for (const auto& [identifier, top, bottom] : bar.slices) {
                if (top <= y && y < bottom) return identifier;
            }
        }
    }
    return std::nullopt;
}

std::set<int> ColourGraph::bitzkeys_in(const Rect& box) const {
    std::set<int> found;
    for (const Bar& bar : bars_) {
        if (bar.right > box.x && bar.left < box.right()) {
            for (const auto& [identifier, top, bottom] : bar.slices) {
                if (bottom > box.y && top < box.bottom()) found.insert(identifier);
            }
        }
    }
    return found;
}

ColourGraph::Action ColourGraph::handle(const SDL_Event& event) {
    const Layout places = layout();
    const Rect &chart = places.chart, &timeline = places.timeline;
    if (menu_open_ && event.type == SDL_MOUSEBUTTONDOWN) {  // a click picks a choice or closes the menu
        menu_open_ = false;
        if (event.button.button == SDL_BUTTON_LEFT) {
            for (const auto& [sort, item] : menu_items()) {
                if (item.contains(event.button.x, event.button.y)) sort_ = sort;
            }
        }
        return Action::None;
    }
    if (event.type == SDL_MOUSEMOTION) {
        mouse_x_ = event.motion.x;
        mouse_y_ = event.motion.y;
        if (pan_ && (pan_->moved || std::max(std::abs(event.motion.x - pan_->x), std::abs(event.motion.y - pan_->y)) >= UI(DRAG_THRESHOLD))) {
            pan_->moved = true;
            drag(pan_->x, pan_->y, pan_->view, pan_->floor, event.motion.x, event.motion.y);
        }
    } else if (event.type == SDL_MOUSEWHEEL) {
        if (chart.contains(mouse_x_, mouse_y_) || timeline.contains(mouse_x_, mouse_y_)) {
            if (event.wheel.x) {
                pan(event.wheel.x);
            } else if (SDL_GetModState() & KMOD_SHIFT) {
                pan(-event.wheel.y);
            } else {
                zoom(event.wheel.y, mouse_x_);
                if (chart.contains(mouse_x_, mouse_y_)) zoom_height(event.wheel.y, mouse_y_);
            }
        }
    } else if (event.type == SDL_MOUSEBUTTONDOWN && (event.button.button == SDL_BUTTON_RIGHT || event.button.button == SDL_BUTTON_MIDDLE)) {
        if (chart.contains(event.button.x, event.button.y) || timeline.contains(event.button.x, event.button.y)) {
            pan_ = Pan{event.button.x, event.button.y, event.button.button, window(), floor_, false};
        }
    } else if (event.type == SDL_MOUSEBUTTONUP && (event.button.button == SDL_BUTTON_RIGHT || event.button.button == SDL_BUTTON_MIDDLE) && pan_) {
        const Pan ended = *pan_;
        pan_.reset();
    } else if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
        const int x = event.button.x, y = event.button.y;
        if (places.copy.contains(x, y)) return Action::Copy;
        if (places.save.contains(x, y)) return Action::Save;
        if (places.map && places.map->contains(x, y)) return Action::Map;
        if (places.catalog.contains(x, y)) return Action::Catalog;
        if (places.renew.contains(x, y)) return Action::Renew;
        if (places.open.contains(x, y)) return Action::Open;
        for (std::size_t at = 0; at < places.species.size(); ++at) {
            if (places.species[at].contains(x, y)) {  // a species hidden, or shown again
                shown_[at + 1] = !shown_[at + 1];
                return Action::None;
            }
        }
        if (places.sort.contains(x, y)) {
            menu_open_ = true;
        } else if (places.clear.contains(x, y)) {
            select({}, Mode::Replace);
        } else if (chart.contains(x, y)) {
            press_ = std::tuple{x, y, static_cast<Uint16>(SDL_GetModState())};
        }
    } else if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
        if (press_) {
            const auto [start_x, start_y, modifiers] = *press_;
            press_.reset();
            const bool shift = modifiers & KMOD_SHIFT, ctrl = modifiers & KMOD_CTRL;
            if (std::max(std::abs(event.button.x - start_x), std::abs(event.button.y - start_y)) < UI(DRAG_THRESHOLD)) {
                const auto hit = bitzkey_at(start_x, start_y);
                std::set<int> picked;
                if (hit && alive_.contains(*hit)) picked.insert(*hit);  // only the living can be picked
                select(picked, ctrl ? Mode::Remove : shift ? Mode::Toggle : Mode::Replace);
            } else {
                const Rect box = box_between(start_x, start_y, event.button.x, event.button.y).clip(chart);
                std::set<int> picked;
                for (const int identifier : bitzkeys_in(box)) {
                    if (alive_.contains(identifier)) picked.insert(identifier);
                }
                select(picked, ctrl ? Mode::Remove : shift ? Mode::Add : Mode::Replace);
            }
        }
    }
    return Action::None;
}

void ColourGraph::build(const Simulation& simulation, const Rect& chart, int first, int last) {
    // One bar per stretch of turns, each stacking the Bitzkeys alive at its end; the bar holding
    // the present shows it exactly.
    const int turns = last - first + 1;
    const int count = std::max(1, std::min(chart.w / BAR_PIXELS, turns));
    const int now = simulation.turn();
    std::vector<int> present;
    for (const Bitzkey* agent : simulation.living()) present.push_back(agent->identifier);
    const std::unordered_set<int> alive(present.begin(), present.end());
    // Stacked by species (plants left out, and any species hidden); within each, by the sort's trait if there
    // is one, then similar colours together: greys by lightness, then hues round the wheel. A trait sorts
    // only the living, the dead being remembered by their colour alone, beneath them.
    using Key = std::tuple<int, int, int, double, double, std::uint32_t, int>;
    std::unordered_map<int, Key> order;
    const auto key_of = [&](int identifier) -> const Key& {
        auto found = order.find(identifier);
        if (found == order.end()) {
            const Dna dna = simulation.lineage(identifier);
            const auto [group, hue, value] = colour_order(color_from_word(word_of(dna, part_)));
            const int trait = sort_ == 0 ? 0 : alive.contains(identifier) ? sort_value(dna, sort_) : -1;
            found = order.emplace(identifier, Key{decode_body(dna)[SpeciesTrait], trait, group, hue, value,
                                                  word_of(dna, part_), identifier}).first;
        }
        return found->second;
    };
    struct Moment {
        int end;
        std::vector<int> members;  // those shown
        bool future;
    };
    std::vector<Moment> moments;
    std::size_t most = 0;
    for (int index = 0; index < count; ++index) {
        const int start = first + static_cast<int>(static_cast<long long>(index) * turns / count);
        const int end = first + static_cast<int>(static_cast<long long>(index + 1) * turns / count) - 1;
        const std::span<const int> all = (start <= now && now <= end) ? std::span<const int>(present) : simulation.census().at(end);
        Moment moment{end, {}, start > now};
        for (const int identifier : all) {
            const int species = std::get<0>(key_of(identifier));
            if (species >= 0 && species < static_cast<int>(shown_.size()) && shown_[static_cast<std::size_t>(species)]) moment.members.push_back(identifier);
        }
        most = std::max(most, moment.members.size());
        moments.push_back(std::move(moment));
    }
    peak_ = nice_ceiling(static_cast<double>(most));
    // Zoomed into the height, the chart shows 1 / height_zoom_ of it, from floor_ (a share of the top) up;
    // slices beyond it lie outside the chart.
    const double unit = chart.h * height_zoom_ / peak_;
    const double base = chart.bottom() + floor_ * height_zoom_ * chart.h;  // where none would stand
    bars_.clear();
    for (int index = 0; index < count; ++index) {
        Moment& moment = moments[static_cast<std::size_t>(index)];
        Bar bar{moment.end, chart.x + index * chart.w / count, chart.x + (index + 1) * chart.w / count, {}, moment.future};
        std::vector<int>& members = moment.members;
        std::sort(members.begin(), members.end(), [&](int a, int b) { return key_of(a) < key_of(b); });
        double bottom = base;
        for (const int identifier : members) {
            bar.slices.emplace_back(identifier, bottom - unit, bottom);
            bottom -= unit;
        }
        bars_.push_back(std::move(bar));
    }
}

void ColourGraph::render(const Simulation& simulation, const Rect& chart) {
    // Draw the bars once into an image; slices too thin to see merge with their neighbours.
    // Turns after the present, when rewound, are faded.
    image_ = make_surface(chart.w, chart.h);
    Canvas image(image_.get());
    image.fill(BACKGROUND);
    for (const double fraction : {0.5, 1.0}) {
        const int y = static_cast<int>(py_round(chart.h - fraction * chart.h));
        image.line(0, y, chart.w, y, {54, 68, 62});
    }
    image.line(0, chart.h - 1, chart.w, chart.h - 1, {54, 68, 62});
    const bool choosing = !selection_.empty();
    const auto fill = [&](Color colour, int left, int width, double top, double bottom) {
        const int y0 = static_cast<int>(py_round(top)) - chart.y, y1 = static_cast<int>(py_round(bottom)) - chart.y;
        if (y1 > y0) image.fill_rect({left, y0, width, y1 - y0}, colour);
    };
    for (const Bar& bar : bars_) {
        const int left = bar.left - chart.x;
        const int width = std::max(1, bar.right - bar.left - (bar.right - bar.left > 3 ? 1 : 0));
        std::optional<Color> run_colour;
        double run_top = 0, run_bottom = 0;
        for (const auto& [identifier, top, bottom] : bar.slices) {
            Color colour = colour_of(simulation.lineage(identifier), part_);
            if (choosing && !selection_.contains(identifier)) colour = faded(colour, DIM);
            if (bar.future) colour = faded(colour, FUTURE_DIM);
            if (!run_colour || !(colour == *run_colour)) {
                if (run_colour) fill(*run_colour, left, width, run_top, run_bottom);
                run_colour = colour;
                run_bottom = bottom;
            }
            run_top = top;
        }
        if (run_colour) fill(*run_colour, left, width, run_top, run_bottom);
    }
}

// How a dead Bitzkey died, as far as it is known: the turn, the cause, and what killed it, doing what.
std::string death_note(const Simulation& simulation, int identifier) {
    const Simulation::DeathRecord* death = simulation.death_record(identifier);
    if (!death) return "Dead: only its genome is known.";
    std::string killer;
    if (death->killer >= 0) {
        killer = format(" by #%03d %s, %s", death->killer, std::string(species_name(death->killer_species)).c_str(), death->activity.c_str());
    }
    return format("Died at turn %d: %s%s.", death->turn, death->cause.c_str(), killer.c_str());
}

void ColourGraph::draw(Canvas& canvas, const Simulation& simulation, const std::optional<std::string>& note) {
    width_ = canvas.width();
    height_ = canvas.height();
    alive_.clear();
    for (const Bitzkey* agent : simulation.living()) alive_.insert(agent->identifier);
    if (std::any_of(selection_.begin(), selection_.end(), [&](int identifier) { return !alive_.contains(identifier); })) {
        std::set<int> living;  // the dead are forgotten but for their colour
        std::set_intersection(selection_.begin(), selection_.end(), alive_.begin(), alive_.end(),
                              std::inserter(living, living.end()));
        select(living, Mode::Replace);
    }
    now_ = simulation.turn();
    start_ = simulation.census().snapshots().empty() ? 0 : std::min(now_, simulation.census().snapshots().front().turn);
    ended_ = simulation.ended();
    const Layout places = layout();
    const Rect &panel = places.panel, &chart = places.chart, &timeline = places.timeline;
    TTF_Font* font = UI.font(Face::Sans, 15);
    TTF_Font* small = UI.font(Face::Sans, 12);
    canvas.fill_rect({0, 0, width_, height_}, {8, 12, 12, 175});
    canvas.rect(panel, BACKGROUND, 0, UI(6));
    canvas.rect(panel, {80, 99, 85}, 1, UI(6));
    const std::string title = tr("COLOUR GRAPH  /  " + std::string(TITLES[static_cast<std::size_t>(part_)]));  // clear of the buttons
    canvas.text(UI.fitting(UI.font(Face::Sans, 22, true), title, places.sort.x - panel.x - UI(36)), title, {229, 239, 220},
                panel.x + UI(24), panel.y + UI(18));
    canvas.text(small,
                std::string("Every Bitzkey alive over time, in its own colour.    TAB  ring / dot / social / species    C  copy    S  save    K  catalog    "
                            "X  restart from now    G or ESC  ") + (ended_ ? "new world" : "close"),
                {144, 170, 151}, panel.x + UI(24), panel.y + UI(54));
    for (const auto& [button, name] : {std::pair{places.clear, "CLEAR"}, std::pair{places.copy, "COPY"},
                                       std::pair{places.save, "SAVE"}}) {
        canvas.rect(button, {44, 57, 52}, 0, UI(4));
        canvas.label(font, name, {220, 229, 211}, button);
    }
    draw_sort_button(canvas, places.sort);
    draw_species_toggles(canvas, places);
    if (note) canvas.text_at(small, *note, {238, 183, 110}, [&](Rect& box) { box.topright_at(panel.right() - UI(24), panel.y + UI(58)); });

    const auto [first, last] = window();
    const std::vector<long long> key = {simulation.turn(), static_cast<long long>(simulation.census().snapshots().size()),
                                        static_cast<long long>(simulation.agents().size()), simulation.deaths(), part_, chart.w, chart.h,
                                        chart.x, chart.y, selection_version_, first, last,
                                        static_cast<long long>(reinterpret_cast<std::uintptr_t>(&simulation)), sort_,
                                        static_cast<long long>(std::llround(height_zoom_ * 1e6)), static_cast<long long>(std::llround(floor_ * 1e9)),
                                        shown_[1] + 2 * shown_[2] + 4 * shown_[3]};
    if (key != key_) {
        key_ = key;
        build(simulation, chart, first, last);
        places_.clear();
        for (const Bar& bar : bars_) {
            for (const auto& [identifier, top, bottom] : bar.slices) places_[identifier].emplace_back(bar.left, bar.right, top, bottom);
        }
        render(simulation, chart);
    }
    canvas.blit(image_.get(), chart.x, chart.y);
    label_species(canvas, simulation, chart);

    for (const double fraction : {0.0, 0.5, 1.0}) {
        const int y = static_cast<int>(py_round(chart.bottom() - fraction * chart.h));
        const double value = peak_ * (floor_ + fraction / height_zoom_);
        canvas.text_at(small, height_zoom_ == 1 ? general(value) : format("%.0f", value), {149, 170, 150},
                       [&](Rect& box) { box.x = chart.x - box.w - UI(8); box.y = y - box.h / 2; });
    }

    draw_timeline(canvas, chart, timeline, first, last);

    const std::optional<int> hovered =
        chart.contains(mouse_x_, mouse_y_) && !menu_open_ ? bitzkey_at(mouse_x_, mouse_y_) : std::nullopt;
    if (hovered) {
        canvas.set_clip(chart.inflate(0, 2));  // zoomed into the height, slices may lie beyond the chart
        for (const auto& [left, right, top, bottom] : places_[*hovered]) {
            canvas.rect({left, static_cast<int>(py_round(top)) - 1, right - left, std::max(1, static_cast<int>(py_round(bottom - top))) + 2},
                        {245, 238, 206}, 1);
        }
        canvas.set_clip(std::nullopt);
    }
    if (press_) {
        const Rect box = box_between(std::get<0>(*press_), std::get<1>(*press_), mouse_x_, mouse_y_).clip(chart);
        canvas.fill_rect(box, {245, 238, 206, 40});
        canvas.rect(box, {245, 238, 206}, 1);
    }
    const int room = places.renew.x - panel.x - UI(40);
    canvas.text(font, fit_text(describe(simulation, hovered), font, room), {220, 229, 211}, panel.x + UI(24), timeline.bottom() + UI(10));
    if (places.map) {
        canvas.rect(*places.map, {238, 183, 110}, 0, UI(4));
        canvas.text_at(font, "RETURN TO MAP", {19, 26, 27}, [&](Rect& box) { box.center_at(places.map->centerx(), places.map->centery()); });
    }
    canvas.rect(places.catalog, {44, 57, 52}, 0, UI(4));
    canvas.label(font, "ADD TO CATALOG", {220, 229, 211}, places.catalog);
    canvas.rect(places.renew, {44, 57, 52}, 0, UI(4));
    canvas.label(font, "START A NEW WORLD WITH THE SELECTED", {220, 229, 211}, places.renew);
    canvas.rect(places.open, {44, 57, 52}, 0, UI(4));
    canvas.label(font, "OPEN CATALOG", {220, 229, 211}, places.open);
    if (!menu_open_) {
        tooltip(places.clear, "Unpick every Bitzkey picked on the graph.");
        tooltip(places.copy, "Copy the Bitzkeys picked on the graph, or everyone alive if none are, to the clipboard as genomes. Works with CLEAR, which unpicks them.");
        tooltip(places.save, "Save the Bitzkeys picked on the graph, or everyone alive if none are, to a file as genomes. Works with CLEAR, which unpicks them.");
        tooltip(places.sort, "Choose the order of the Bitzkeys within each bar.");
        for (const Rect& toggle : places.species) tooltip(toggle, "Hide or show this species on the graph.");
        if (places.map) tooltip(*places.map, "Close the graph and look over the map of the ended world.");
        tooltip(places.catalog, "Save the Bitzkeys picked on the graph to the catalog.");
        tooltip(places.renew, "Start a new world with the Bitzkeys picked on the graph.");
        tooltip(places.open, "Look through the catalog of saved Bitzkeys.");
    }
    const std::string hint = "Select: click, or drag a box (SHIFT adds, CTRL removes)    Time: drag the timeline, or right-click    "
                             "Zoom: wheel    Pan: right-drag    Z: all";
    canvas.text(UI.fitting(small, hint, places.open.x - panel.x - UI(36)), hint, {144, 170, 151}, panel.x + UI(24),
                panel.bottom() - UI(28));
    if (menu_open_) {
        draw_menu(canvas);
    } else if (hovered && alive_.contains(*hovered) && !press_) {
        const auto& agents = simulation.agents();
        const auto found = std::find_if(agents.begin(), agents.end(), [&](const auto& agent) { return agent->identifier == *hovered; });
        if (found != agents.end()) draw_tooltip(canvas, **found, true, mouse_x_, mouse_y_, simulation.temperature((*found)->y));
    } else if (hovered && !press_) {  // the dead: what the genome fixes, and how it died
        Bitzkey remembered(*hovered, simulation.lineage(*hovered), 0, 0);
        remembered.age = static_cast<int>(std::lround(remembered.lifespan / 2));  // grown, not feeble: its genome's body
        remembered.grow();
        draw_tooltip(canvas, remembered, false, mouse_x_, mouse_y_, std::nullopt, death_note(simulation, *hovered));
    }
}

void ColourGraph::draw_sort_button(Canvas& canvas, const Rect& button) {
    canvas.rect(button, {44, 57, 52}, 0, UI(4));
    if (menu_open_ || sort_ != 0) canvas.rect(button, {131, 205, 143}, 1, UI(4));
    std::string label = "SORT  " + sort_label(sort_);
    for (char& c : label) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    canvas.text_at(UI.font(Face::Sans, 12), label, {220, 229, 211},
                   [&](Rect& box) { box.midleft_at(button.x + UI(10), button.centery()); });
    const int x = button.right() - UI(14), y = button.centery();
    canvas.polygon({{x - UI(5), y - UI(2)}, {x + UI(5), y - UI(2)}, {x, y + UI(4)}}, {220, 229, 211});
}

void ColourGraph::draw_species_toggles(Canvas& canvas, const Layout& places) {
    // SHOW, then a toggle for each species but plants: lit while shown, dark while hidden.
    TTF_Font* small = UI.font(Face::Sans, 12);
    const Rect& first = places.species.front();
    canvas.text_at(small, "SHOW", {144, 170, 151}, [&](Rect& box) { box.midright_at(first.x - UI(8), first.centery()); });
    constexpr std::array<const char*, 3> NAMES = {"GRAZERS", "OMNIVORES", "PREDATORS"};
    const int height = TTF_FontHeight(small);
    for (std::size_t at = 0; at < places.species.size(); ++at) {
        const Rect& toggle = places.species[at];
        const bool shown = shown_[at + 1];
        const Color ink = shown ? Color{220, 229, 211} : Color{106, 120, 110};
        canvas.rect(toggle, shown ? Color{44, 57, 52} : Color{24, 31, 30}, 0, UI(4));
        canvas.rect(toggle, shown ? Color{131, 205, 143} : Color{64, 78, 70}, 1, UI(4));
        draw_icon(canvas, static_cast<Species>(at + 1), toggle.x + UI(6) + height / 2, toggle.centery(), height * 0.42, ink);
        canvas.text_at(small, NAMES[at], ink, [&](Rect& box) { box.midleft_at(toggle.x + UI(12) + height, toggle.centery()); });
    }
}

void ColourGraph::draw_menu(Canvas& canvas) {
    const auto items = menu_items();
    const Rect& first = items.front().second;
    const Rect& last = items.back().second;
    const Rect back = Rect{first.x, first.y, first.w, last.bottom() - first.y}.inflate(UI(4), UI(4));
    canvas.rect(back, {19, 26, 27}, 0, UI(4));
    canvas.rect(back, {80, 99, 85}, 1, UI(4));
    TTF_Font* small = UI.font(Face::Sans, 12);
    for (const auto& [sort, item] : items) {
        if (item.contains(mouse_x_, mouse_y_)) canvas.fill_rect(item, {44, 57, 52});
        canvas.text_at(small, sort_label(sort), sort == sort_ ? Color{131, 205, 143} : Color{220, 229, 211},
                       [&](Rect& box) { box.midleft_at(item.x + UI(10), item.centery()); });
    }
}

void ColourGraph::label_species(Canvas& canvas, const Simulation& simulation, const Rect& chart) {
    // Name each species' band, with its icon, inside the right end of the chart, where its latest
    // bar is tall enough to hold the label.
    if (bars_.empty()) return;
    std::map<int, std::pair<double, double>> bands;  // species -> (top, bottom)
    for (const auto& [identifier, top, bottom] : bars_.back().slices) {
        const int species = decode_body(simulation.lineage(identifier))[SpeciesTrait];
        const auto found = bands.find(species);
        if (found == bands.end()) {
            bands.emplace(species, std::pair{top, bottom});
        } else {
            found->second.first = std::min(found->second.first, top);
            found->second.second = std::max(found->second.second, bottom);
        }
    }
    TTF_Font* font = UI.font(Face::Sans, 12);
    const int height = TTF_FontHeight(font);
    for (const auto& [species, whole] : bands) {
        const std::pair<double, double> band{std::max<double>(whole.first, chart.y), std::min<double>(whole.second, chart.bottom())};  // in view
        if (band.second - band.first < height) continue;
        std::string label(species_name(static_cast<Species>(species)));
        for (char& c : label) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        label += "S";
        const Rect text = Canvas::text_box(font, label);
        Rect box{0, 0, text.w + height + UI(14), text.h + UI(4)};
        box.midright_at(chart.right() - UI(6), static_cast<int>(py_round((band.first + band.second) / 2)));
        canvas.fill_rect(box, {19, 26, 27, 190});
        draw_icon(canvas, static_cast<Species>(species), box.x + UI(4) + height / 2, box.centery(), height * 0.42, {238, 238, 220});
        canvas.text(font, label, {238, 238, 220}, box.x + UI(8) + height, box.y + UI(2));
    }
}

void ColourGraph::draw_timeline(Canvas& canvas, const Rect& chart, const Rect& timeline, int first, int last) {
    TTF_Font* small = UI.font(Face::Sans, 12);
    canvas.rect(timeline, {22, 30, 30}, 0, UI(4));
    draw_seasons(canvas, chart, timeline, first, last);
    canvas.rect(timeline, {54, 68, 62}, 1, UI(4));
    std::string middle = !view_ ? format("TURN %d", (first + last) / 2)
                                : format("TURNS %d - %d  (ZOOM x%.1f)", first, last,
                                         static_cast<double>(now_ + 1) / (last - first + 1));
    if (height_zoom_ > 1) middle += format("  (HEIGHT x%.1f)", height_zoom_);
    const std::array<std::tuple<std::string, int, double>, 3> labels = {
        std::tuple{format("TURN %d", first), timeline.x + UI(8), 0.0}, std::tuple{middle, timeline.centerx(), 0.5},
        std::tuple{format("TURN %d", last), timeline.right() - UI(8), 1.0}};
    for (const auto& [text, x, align] : labels) {
        canvas.text_at(small, text, {149, 170, 150}, [&](Rect& box) {
            box.x = x - static_cast<int>(py_round(box.w * align));
            box.y = timeline.centery() - box.h / 2;
        });
    }
    const std::array<std::pair<std::optional<int>, Color>, 1> markers = {std::pair{std::optional<int>(now_), Color{245, 238, 206}}};
    for (const auto& [turn, colour] : markers) {
        if (!turn || !(first <= *turn && *turn <= last)) continue;
        const int x = x_of(*turn);
        canvas.line(x, chart.y, x, timeline.bottom() - 1, colour, std::max(1, UI(2)));
        canvas.rect(Rect{0, 0, UI(10), timeline.h}.midtop_at(x, timeline.y), colour, 0, UI(3));
        const std::string label = format("TURN %d", *turn);
        Rect tag = Canvas::text_box(small, label).midbottom_at(x, chart.y - UI(2));
        tag = tag.clamp(chart.inflate(0, UI(40)));
        canvas.text(small, label, colour, tag.x, tag.y);
    }
}

void ColourGraph::draw_seasons(Canvas& canvas, const Rect& chart, const Rect& timeline, int first, int last) {
    // Each year begins with a line up through the chart, labelled while the labels have room.
    const int length = YEAR_LENGTH;
    const double span = static_cast<double>(chart.w) / (last - first + 1);  // pixels a turn
    const auto left_of = [&](int turn) { return static_cast<int>(py_round(chart.x + (turn - first) * span)); };
    const auto ceiling = [](long long top, long long bottom) { return static_cast<int>((top + bottom - 1) / bottom); };
    for (int quarter = first * 4 / length; static_cast<long long>(quarter) * length / 4 <= last; ++quarter) {
        if (quarter % 4 != 1 && quarter % 4 != 3) continue;
        const int start = std::max(first, ceiling(static_cast<long long>(quarter) * length, 4));
        const int end = std::min(last + 1, ceiling(static_cast<long long>(quarter + 1) * length, 4));
        if (end > start) canvas.fill_rect({left_of(start), timeline.y + 1, left_of(end) - left_of(start), timeline.h - 2}, {30, 42, 56});
    }
    const int year_pixels = std::max(1, static_cast<int>(py_round(length * span)));
    const int every = std::max(1, ceiling(UI(YEAR_LABEL_SPACING), year_pixels));
    TTF_Font* small = UI.font(Face::Sans, 12);
    for (int turn = ceiling(std::max(1, first), length) * length; turn <= last; turn += length) {
        const int x = left_of(turn);
        canvas.line(x, chart.y, x, timeline.bottom() - 1, {88, 104, 112});
        if ((turn / length) % every == 0) canvas.text(small, format("YEAR %d", turn / length + 1), {140, 185, 230}, x + UI(3), chart.y + UI(2));
    }
}

std::string ColourGraph::describe(const Simulation& simulation, std::optional<int> hovered) const {
    std::set<int> living;
    for (const Bitzkey* agent : simulation.living()) living.insert(agent->identifier);
    std::string chosen = selection_.empty() ? "Nothing selected" : format("%zu selected", selection_.size());
    if (sort_ != 0) chosen = "The living sorted by " + sort_name(sort_) + ", lowest at the bottom.     " + chosen;
    if (const EndReason reason = simulation.end_reason(); reason != EndReason::None) {
        chosen = format("Ended at turn %d: %s.     ", simulation.turn(),
                        reason == EndReason::Extinct ? "every animal died" : "the world filled up") + chosen;
    }
    if (!hovered) return chosen;
    const Dna dna = simulation.lineage(*hovered);
    if (!living.contains(*hovered)) {  // remembered by its colour, and how it died
        std::string died = "dead";
        if (const Simulation::DeathRecord* record = simulation.death_record(*hovered)) {
            died = "died: " + record->cause;
            if (record->killer >= 0) {
                died += format(" by #%03d %s, %s", record->killer, std::string(species_name(record->killer_species)).c_str(),
                               record->activity.c_str());
            }
        }
        return chosen + format("     |     #%03d  %s  %s   ring %08X   dot %08X   social %08X", *hovered,
                               std::string(SPECIES[static_cast<std::size_t>(decode_body(dna)[SpeciesTrait])]).c_str(), died.c_str(),
                               body_word(dna), mind_word(dna), social_word(dna));
    }
    return chosen + format("     |     #%03d  %s  alive   ring %08X   dot %08X   social %08X", *hovered,
                           std::string(SPECIES[static_cast<std::size_t>(decode_body(dna)[SpeciesTrait])]).c_str(),
                           body_word(dna), mind_word(dna), social_word(dna));
}

}  // namespace bitzkey::ui
