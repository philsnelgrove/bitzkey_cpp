#include "report/Analysis.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <tuple>

namespace bitzkey::report {

namespace {

constexpr std::array<const char*, 3> ANIMAL_NAMES = {"grazer", "omnivore", "predator"};
constexpr std::array<const char*, 4> ALL_NAMES = {"plant", "grazer", "omnivore", "predator"};
constexpr std::array<const char*, 4> TEMPERATURE_NAMES = {"hot", "medium", "cold", "very cold"};
constexpr std::size_t HISTORY_POINTS = 400;
constexpr std::size_t DEATHS_READ = 5000;
constexpr int CLIMATE_BANDS = 12;
constexpr std::size_t HERDS_LISTED = 12;
// What stands out: a species this far below its peak, a cause this large a share of a species' deaths, a brain value
// running away in this share of a species, neurons jammed in this share, and hunger or health this far gone.
constexpr double CRASH = 0.5;
constexpr int CRASH_PEAK = 20;  // a species that never reached this many isn't said to crash
constexpr double DOMINANT_CAUSE = 0.5;
constexpr double RUNAWAY_SHARE = 0.25;
constexpr double JAMMED_SHARE = 0.2;
constexpr double HUNGRY = 0.75;  // of a full hunger, or stamina, of 100
constexpr double FULL = 100;
constexpr double FRAIL = 0.5;
constexpr double OFF_HOME = 0.5;  // a herd this far from its home temperature is away from home
// The language: a split of hearers is told as standing out at this z or beyond, with at least this many on each side.
constexpr double STANDS_OUT = 3.0;
constexpr double FEW_HEARERS = 30;
// The other routes, shown as they are: each one world-wide (the per-cell and per-animal routes need one picked). Lists
// are cut to so many rows, and a section to so many lines.
constexpr std::array<const char*, 21> MORE_ROUTES = {"goals", "values", "society", "regard", "opinions", "culture", "terrain",
                                                     "talk", "tellings", "gifts", "towns", "lands", "call_meanings", "intent",
                                                     "informed", "eavesdrop", "grass", "seeds?limit=200", "bodies?limit=200", "watch", "self"};
constexpr std::size_t LIST_ROWS = 20;
constexpr std::size_t SECTION_LINES = 600;
constexpr int DEEPEST = 6;

std::string format(const char* pattern, auto... values) {
    char buffer[512];
    std::snprintf(buffer, sizeof buffer, pattern, values...);
    return buffer;
}

std::string percent(double share) { return format("%.0f%%", 100 * share); }
std::string number(double value, int places = 1) { return format("%.*f", places, value); }

std::string capital(std::string word) {
    if (!word.empty()) word[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(word[0])));
    return word;
}
std::string plural(const std::string& species) { return species + "s"; }

std::string row(std::initializer_list<std::string> cells) {
    std::string line;
    for (const std::string& cell : cells) line += (line.empty() ? "" : "\t") + cell;
    return line;
}
std::string row(const std::vector<std::string>& cells) {
    std::string line;
    for (std::size_t index = 0; index < cells.size(); ++index) line += (index ? "\t" : "") + cells[index];
    return line;
}

double number_in(const Json& value, const char* key, double fallback = 0) {
    if (!value.is_object() || !value.contains(key) || !value[key].is_number()) return fallback;
    return value[key].get<double>();
}

// A row of the map's temperature now, 0 hot to 3 very cold, as a herd's home is measured.
double temperature_at(const Json& climate, double y) {
    if (!climate.is_object() || !climate.contains("rows") || climate["rows"].empty()) return 0;
    const Json& rows = climate["rows"];
    const auto at = static_cast<std::size_t>(std::clamp<long>(std::lround(y), 0, static_cast<long>(rows.size()) - 1));
    return number_in(rows[at], "temperature");
}

std::string temperature_name(double temperature) {
    return TEMPERATURE_NAMES[static_cast<std::size_t>(std::clamp<long>(std::lround(temperature), 0, 3))];
}

struct Findings {
    std::vector<std::string> lines;
    void add(const std::string& line) { lines.push_back("! " + line); }
};

// ---- the sections ----

Section population(const World& world, Findings& findings) {
    Section section{"Population", {}};
    auto& lines = section.lines;
    const Json& alive = world.state["alive"];
    std::map<std::string, std::vector<std::pair<int, int>>> series;  // by species: (turn, alive)
    if (world.history.is_object()) {
        for (const Json& point : world.history["history"]) {
            for (const char* species : ALL_NAMES) series[species].emplace_back(point.value("turn", 0), point["alive"].value(species, 0));
        }
    }
    lines.push_back("# Numbers now and over the run");
    lines.push_back(row({"~SPECIES", "ALIVE", "PEAK", "PEAK TURN", "LOW SINCE", "LAST QUARTER", "SWINGS"}));
    for (const char* species : ALL_NAMES) {
        const int now = alive.value(species, 0);
        const auto& points = series[species];
        if (points.empty()) {
            lines.push_back(row({capital(species), std::to_string(now), "", "", "", "", ""}));
            continue;
        }
        auto peak = *std::max_element(points.begin(), points.end(), [](const auto& p, const auto& q) { return p.second < q.second; });
        if (now > peak.second) peak = {world.state.value("turn", 0), now};  // the history's last point may lag the turn
        int low = now;
        for (const auto& [turn, count] : points) {
            if (turn >= peak.first) low = std::min(low, count);
        }
        const int quarter = points[points.size() * 3 / 4].second;
        const double change = quarter > 0 ? static_cast<double>(now - quarter) / quarter : 0;
        // Swings: how often the numbers cross their mean, over the run, two crossings to a rise and fall.
        double mean = 0;
        for (const auto& [_, count] : points) mean += count;
        mean /= static_cast<double>(points.size());
        int crossings = 0;
        for (std::size_t at = 1; at < points.size(); ++at) crossings += (points[at - 1].second < mean) != (points[at].second < mean);
        lines.push_back(row({capital(species), std::to_string(now), std::to_string(peak.second), std::to_string(peak.first),
                             std::to_string(low), quarter > 0 ? (change >= 0 ? "+" : "") + percent(change) : "", std::to_string(crossings / 2)}));
        if (std::string(species) == "plant") continue;
        if (now == 0 && peak.second > 0) {
            findings.add(format("%s have died out: their peak was %d at turn %d.", capital(plural(species)).c_str(), peak.second, peak.first));
        } else if (peak.second >= CRASH_PEAK && now < (1 - CRASH) * peak.second) {
            findings.add(format("%s are down to %d, %s below their peak of %d at turn %d.", capital(plural(species)).c_str(), now,
                                percent(1 - static_cast<double>(now) / peak.second).c_str(), peak.second, peak.first));
        } else if (quarter >= CRASH_PEAK && change <= -CRASH) {
            findings.add(format("%s are falling fast: %s over the last quarter of the run.", capital(plural(species)).c_str(), percent(change).c_str()));
        }
    }
    const int grazers = alive.value("grazer", 0), omnivores = alive.value("omnivore", 0), predators = alive.value("predator", 0);
    lines.push_back("");
    if (predators > 0) {
        lines.push_back(format("Prey to each predator: %.1f (%d grazers and omnivores to %d predators).",
                               static_cast<double>(grazers + omnivores) / predators, grazers + omnivores, predators));
    }
    if (world.state.contains("infants")) {
        lines.push_back("");
        lines.push_back("# The young");
        lines.push_back(row({"~SPECIES", "INFANTS", "SHARE", "BESIDE A PARENT"}));
        for (const char* species : ANIMAL_NAMES) {
            const Json& young = world.state["infants"][species];
            const int infants = young.value("infants", 0), sheltered = young.value("sheltered", 0), count = alive.value(species, 0);
            lines.push_back(row({capital(species), std::to_string(infants), count ? percent(static_cast<double>(infants) / count) : "",
                                 infants ? percent(static_cast<double>(sheltered) / infants) : ""}));
        }
    }
    if (world.state.contains("by_terrain")) {
        lines.push_back("");
        lines.push_back("# Where they live");
        std::vector<std::string> heading = {"~SPECIES"};
        std::vector<std::string> terrains;
        for (const auto& [terrain, _] : world.state["by_terrain"]["grazer"].items()) {
            terrains.push_back(terrain);
            heading.push_back(terrain);
        }
        for (std::string& cell : heading) std::transform(cell.begin(), cell.end(), cell.begin(), [](unsigned char c) { return std::toupper(c); });
        heading[0] = "~SPECIES";
        lines.push_back(row(heading));
        for (const char* species : ALL_NAMES) {
            std::vector<std::string> cells = {capital(species)};
            for (const std::string& terrain : terrains) cells.push_back(std::to_string(world.state["by_terrain"][species].value(terrain, 0)));
            lines.push_back(row(cells));
        }
    }
    return section;
}

Section condition(const World& world, Findings& findings) {
    Section section{"Condition", {}};
    auto& lines = section.lines;
    struct Tally {
        int count = 0;
        double age = 0, health = 0, hunger = 0, stamina = 0;
        int nocturnal = 0, wet = 0;
        std::map<std::string, int> actions;
    };
    std::map<std::string, Tally> tallies;
    if (!world.animals.is_object()) {
        lines.push_back("The probe gave no Bitzkeys to read.");
        return section;
    }
    for (const Json& animal : world.animals["animals"]) {
        Tally& tally = tallies[animal.value("species", "")];
        ++tally.count;
        tally.age += number_in(animal, "age");
        tally.health += number_in(animal, "health");
        tally.hunger += number_in(animal, "hunger");
        tally.stamina += number_in(animal, "stamina");
        tally.nocturnal += animal.value("nocturnal", false);
        tally.wet += animal.value("wet", false);
        tally.actions[animal.value("action", "")] += 1;
    }
    lines.push_back("# How they are");
    lines.push_back(row({"~SPECIES", "READ", "MEAN AGE", "HEALTH", "HUNGER", "STAMINA", "NOCTURNAL", "WET"}));
    for (const char* species : ANIMAL_NAMES) {
        const Tally& tally = tallies[species];
        if (!tally.count) {
            lines.push_back(row({capital(species), "0", "", "", "", "", "", ""}));
            continue;
        }
        const double n = tally.count;
        lines.push_back(row({capital(species), std::to_string(tally.count), number(tally.age / n, 0), percent(tally.health / n),
                             percent(tally.hunger / n / FULL), percent(tally.stamina / n / FULL), percent(tally.nocturnal / n), percent(tally.wet / n)}));
        if (tally.count >= 10 && tally.hunger / n / FULL > HUNGRY) findings.add(format("%s are hungry: their hunger is %s on average.", capital(plural(species)).c_str(), percent(tally.hunger / n / FULL).c_str()));
        if (tally.count >= 10 && tally.health / n < FRAIL) findings.add(format("%s are in poor health: %s on average.", capital(plural(species)).c_str(), percent(tally.health / n).c_str()));
    }
    if (const std::size_t matched = world.animals.value("matched", std::size_t{0}); matched > world.animals["animals"].size()) {
        lines.push_back(format("(%zu of %zu read)", world.animals["animals"].size(), matched));
    }
    lines.push_back("");
    lines.push_back("# What they did last turn");
    for (const char* species : ANIMAL_NAMES) {
        const Tally& tally = tallies[species];
        if (!tally.count) continue;
        std::vector<std::pair<int, std::string>> ranked;
        for (const auto& [action, count] : tally.actions) ranked.emplace_back(count, action);
        std::sort(ranked.rbegin(), ranked.rend());
        std::string text;
        for (std::size_t at = 0; at < std::min<std::size_t>(8, ranked.size()); ++at) {
            text += (text.empty() ? "" : ", ") + ranked[at].second + " " + percent(static_cast<double>(ranked[at].first) / tally.count);
        }
        lines.push_back(capital(plural(species)) + ": " + text);
    }
    return section;
}

Section deaths(const World& world, Findings& findings) {
    Section section{"Deaths", {}};
    auto& lines = section.lines;
    if (!world.deaths.is_object()) {
        lines.push_back("The probe gave no deaths to read.");
        return section;
    }
    const Json& totals = world.deaths["since_the_start"];
    std::set<std::string> causes;
    for (const char* species : ANIMAL_NAMES) {
        for (const auto& [cause, _] : totals[species].items()) causes.insert(cause);
    }
    std::map<std::string, int> all_of;
    for (const char* species : ANIMAL_NAMES) {
        for (const auto& [cause, count] : totals[species].items()) all_of[species] += count.get<int>();
    }
    lines.push_back("# Every death since the start, by cause");
    lines.push_back(row({"~CAUSE", "GRAZER", "", "OMNIVORE", "", "PREDATOR", ""}));
    std::vector<std::pair<int, std::string>> ordered;
    for (const std::string& cause : causes) {
        int total = 0;
        for (const char* species : ANIMAL_NAMES) total += totals[species].value(cause, 0);
        ordered.emplace_back(total, cause);
    }
    std::sort(ordered.rbegin(), ordered.rend());
    for (const auto& [_, cause] : ordered) {
        std::vector<std::string> cells = {cause};
        for (const char* species : ANIMAL_NAMES) {
            const int count = totals[species].value(cause, 0);
            cells.push_back(std::to_string(count));
            cells.push_back(all_of[species] ? percent(static_cast<double>(count) / all_of[species]) : "");
        }
        lines.push_back(row(cells));
    }
    lines.push_back(row({"all", std::to_string(all_of["grazer"]), "", std::to_string(all_of["omnivore"]), "", std::to_string(all_of["predator"]), ""}));
    for (const char* species : ANIMAL_NAMES) {
        if (all_of[species] < 20) continue;
        for (const auto& [cause, count] : totals[species].items()) {
            const double share = static_cast<double>(count.get<int>()) / all_of[species];
            if (share > DOMINANT_CAUSE) findings.add(format("%s of %s deaths have been by %s.", percent(share).c_str(), species, cause.c_str()));
        }
    }

    // Lately: the deaths the probe listed, latest first.
    const Json& listed = world.deaths["deaths"];
    if (listed.empty()) return section;
    const int latest = listed.front().value("turn", 0), earliest = listed.back().value("turn", 0);
    const int span = std::max(1, latest - earliest + 1);
    std::map<std::string, std::map<std::string, int>> recent;  // by species, then cause
    std::map<std::string, std::map<std::string, int>> whom;    // by killer species, then the dead's species
    std::map<std::string, std::map<std::string, int>> doing;   // by killer species, then what it was doing
    std::map<std::string, int> recent_of;
    for (const Json& death : listed) {
        const std::string species = death.value("species", "");
        recent[species][death.value("cause", "")] += 1;
        recent_of[species] += 1;
        if (death.contains("killer_species")) {
            whom[death["killer_species"].get<std::string>()][species] += 1;
            doing[death["killer_species"].get<std::string>()][death.value("activity", "")] += 1;
        }
    }
    lines.push_back("");
    lines.push_back(format("# Lately: the last %zu deaths, turns %d to %d", listed.size(), earliest, latest));
    lines.push_back(row({"~SPECIES", "DIED", "A TURN", "A TURN PER 1,000", "CHIEF CAUSES"}));
    for (const char* species : ANIMAL_NAMES) {
        const int died = recent_of[species];
        const int living = world.state["alive"].value(species, 0);
        std::vector<std::pair<int, std::string>> ranked;
        for (const auto& [cause, count] : recent[species]) ranked.emplace_back(count, cause);
        std::sort(ranked.rbegin(), ranked.rend());
        std::string chief;
        for (std::size_t at = 0; at < std::min<std::size_t>(3, ranked.size()); ++at) {
            chief += (chief.empty() ? "" : ", ") + ranked[at].second + " " + percent(static_cast<double>(ranked[at].first) / died);
        }
        const double rate = static_cast<double>(died) / span;
        lines.push_back(row({capital(species), std::to_string(died), number(rate, 2), living ? number(1000 * rate / living, 2) : "", chief}));
    }
    if (!whom.empty()) {
        lines.push_back("");
        lines.push_back("# Who killed whom lately (killers in rows)");
        lines.push_back(row({"~KILLER", "PLANTS", "GRAZERS", "OMNIVORES", "PREDATORS", "WHILE"}));
        for (const char* killer : ANIMAL_NAMES) {
            if (!whom.contains(killer)) continue;
            std::vector<std::pair<int, std::string>> ranked;
            int kills = 0;
            for (const auto& [what, count] : doing[killer]) {
                ranked.emplace_back(count, what);
                kills += count;
            }
            std::sort(ranked.rbegin(), ranked.rend());
            std::string text;
            for (std::size_t at = 0; at < std::min<std::size_t>(3, ranked.size()); ++at) {
                text += (text.empty() ? "" : ", ") + ranked[at].second + " " + percent(static_cast<double>(ranked[at].first) / kills);
            }
            lines.push_back(row({capital(plural(killer)), std::to_string(whom[killer]["plant"]), std::to_string(whom[killer]["grazer"]), std::to_string(whom[killer]["omnivore"]),
                                 std::to_string(whom[killer]["predator"]), text}));
        }
        if (whom["predator"]["predator"] > 0 && whom["predator"]["predator"] * 4 > whom["predator"]["grazer"] + whom["predator"]["omnivore"]) {
            findings.add(format("Predators are turning on their own kind: %d of their recent kills were predators.", whom["predator"]["predator"]));
        }
    }
    return section;
}

Section brains(const World& world, Findings& findings) {
    Section section{"Brains", {}};
    auto& lines = section.lines;
    if (world.minds.is_object()) {
        const double runaway = number_in(world.minds, "runaway_value", 50), jammed_at = number_in(world.minds, "jammed_at", 0.99);
        lines.push_back("# Their brains at a glance");
        lines.push_back(format("The farthest value from nothing each brain gives an action, for what it last sensed; neurons beyond %.2f are jammed.", jammed_at));
        lines.push_back(row({"~SPECIES", "THINKING", "DEPTH", "WIDTH", "MEDIAN VALUE", "90TH", "HIGHEST", format("BEYOND %.0f", runaway), "JAMMED"}));
        for (const char* species : ANIMAL_NAMES) {
            const Json& mind = world.minds["minds"][species];
            const double valued = number_in(mind, "valued"), neurons = number_in(mind, "neurons");
            const double runaway_share = valued ? number_in(mind, "runaway") / valued : 0, jammed_share = neurons ? number_in(mind, "jammed") / neurons : 0;
            lines.push_back(row({capital(species), std::to_string(static_cast<int>(number_in(mind, "thinking"))), number(number_in(mind, "depth")),
                                 number(number_in(mind, "width"), 0), number(number_in(mind, "value_median")), number(number_in(mind, "value_p90")),
                                 number(number_in(mind, "value_max")), valued ? percent(runaway_share) : "", neurons ? percent(jammed_share) : ""}));
            if (valued >= 10 && runaway_share > RUNAWAY_SHARE) {
                findings.add(format("%s of %s value an action beyond %.0f: their brains are running away.", percent(runaway_share).c_str(), plural(species).c_str(), runaway));
            }
            if (neurons >= 50 && jammed_share > JAMMED_SHARE) {
                findings.add(format("%s of %s' neurons are jammed at either end.", percent(jammed_share).c_str(), species));
            }
        }
        lines.push_back("");
    } else {
        lines.push_back("(This probe has no minds route: brain values and jammed neurons need a newer Bitzkey.)");
        lines.push_back("");
    }
    if (world.insights.is_object()) {
        const Json& insights = world.insights["insights"];
        std::set<std::string> actions;
        for (const char* species : ANIMAL_NAMES) {
            for (const auto& [action, _] : insights[species].items()) actions.insert(action);
        }
        lines.push_back("# How often each action is taken when it is open, lately");
        lines.push_back(row({"~ACTION", "GRAZER", "OMNIVORE", "PREDATOR"}));
        for (const std::string& action : actions) {
            std::vector<std::string> cells = {action};
            for (const char* species : ANIMAL_NAMES) {
                const Json& rate = insights[species];
                cells.push_back(rate.contains(action) && rate[action]["taken"].is_number() ? percent(rate[action]["taken"].get<double>()) : "");
            }
            lines.push_back(row(cells));
        }
    }
    return section;
}

Section herds(const World& world, Findings& findings) {
    Section section{"Herds & migration", {}};
    auto& lines = section.lines;
    lines.push_back("# The herds as they stand");
    lines.push_back("A herd is herd-mates within two steps of one another, and theirs. Away from home: its middle's row is half a band or more");
    lines.push_back("from the herd's mean home temperature. Drift is since the last look, so it shows from the second look of a running world.");
    lines.push_back(row({"~SPECIES", "HERDS", "ALONE", "IN HERDS", "LARGEST", "MEAN SIZE", "MEAN SPREAD", "AWAY FROM HOME", "MOVED", "TOWARD HOME"}));
    bool any_drift = false;
    std::vector<std::pair<std::string, Json>> listed;
    for (const char* species : ANIMAL_NAMES) {
        const auto found = world.herds.find(species);
        if (found == world.herds.end() || !found->second.is_object()) continue;
        const Json& herds = found->second["herds"];
        const int alone = found->second.value("alone", 0);
        int members = 0, largest = 0, away_members = 0, moved = 0, toward = 0;
        double spread = 0;
        for (const Json& herd : herds) {
            const int size = herd.value("size", 0);
            members += size;
            largest = std::max(largest, size);
            spread += number_in(herd, "spread") * size;
            const double y = number_in(herd, "y"), home = number_in(herd, "home");
            const double off = temperature_at(world.climate, y) - home;
            const bool away = std::abs(off) >= OFF_HOME;
            if (away) away_members += size;
            if (herd.contains("drift") && herd["drift"].is_array()) {
                any_drift = true;
                const double dy = herd["drift"][1].get<double>();
                if (away && std::abs(dy) >= 0.5) {
                    ++moved;
                    toward += std::abs(temperature_at(world.climate, y + dy) - home) < std::abs(off);
                }
            }
            if (listed.size() < HERDS_LISTED * 3) listed.emplace_back(species, herd);
        }
        const int count = static_cast<int>(herds.size());
        lines.push_back(row({capital(species), std::to_string(count), std::to_string(alone),
                             members + alone ? percent(static_cast<double>(members) / (members + alone)) : "", std::to_string(largest),
                             count ? number(static_cast<double>(members) / count) : "", members ? number(spread / members) : "",
                             members ? percent(static_cast<double>(away_members) / members) : "", any_drift ? std::to_string(moved) : "",
                             moved ? percent(static_cast<double>(toward) / moved) : ""}));
        if (members >= 20 && static_cast<double>(away_members) / members > 0.5) {
            findings.add(format("Most %s in herds (%s) are away from their home temperature.", plural(species).c_str(),
                                percent(static_cast<double>(away_members) / members).c_str()));
        }
        if (moved >= 5) {
            findings.add(format("Of the %s herds away from home that moved, %s moved toward it.", species, percent(static_cast<double>(toward) / moved).c_str()));
        }
    }
    if (!any_drift) lines.push_back("(No drift yet: it shows on a running world's second look. Press REFRESH, or turn on LIVE.)");
    lines.push_back("");
    lines.push_back("# The largest herds");
    lines.push_back(row({"~SPECIES", "HERD", "SIZE", "COLUMN", "ROW", "SPREAD", "HOME", "HERE", "DRIFT", "HISTORY"}));
    std::stable_sort(listed.begin(), listed.end(), [](const auto& p, const auto& q) { return p.second.value("size", 0) > q.second.value("size", 0); });
    for (std::size_t at = 0; at < std::min(HERDS_LISTED, listed.size()); ++at) {
        const auto& [species, herd] = listed[at];
        const double y = number_in(herd, "y");
        std::string drift, past;
        if (herd.contains("drift") && herd["drift"].is_array()) drift = format("%+d, %+.1f", herd["drift"][0].get<int>(), herd["drift"][1].get<double>());
        if (herd.contains("split_from")) past += "split from " + herd["split_from"].dump();
        if (herd.contains("merged_from")) past += (past.empty() ? "" : "; ") + std::string("joined by ") + herd["merged_from"].dump();
        lines.push_back(row({capital(species), "#" + std::to_string(herd.value("id", 0)), std::to_string(herd.value("size", 0)),
                             number(number_in(herd, "x"), 0), number(y, 0), number(number_in(herd, "spread")),
                             number(number_in(herd, "home"), 2), number(temperature_at(world.climate, y), 2), drift, past}));
    }
    return section;
}

// A route this probe lacks (an older Bitzkey), said where its section would be.
bool lacks(const Json& route, const char* name, std::vector<std::string>& lines) {
    if (route.is_object()) return false;
    lines.push_back(std::string("(This probe has no ") + name + " route: it needs a newer Bitzkey.)");
    return true;
}

Section tools(const World& world, Findings& findings) {
    Section section{"Tools & teaching", {}};
    auto& lines = section.lines;
    if (lacks(world.skills, "skills", lines)) return section;
    const Json& skills = world.skills["skills"];
    constexpr double WIELDING_NOTED = 0.25;  // of a species armed or armoured, worth a finding
    std::set<std::string> crafts, weapons, armours;
    for (const char* species : ANIMAL_NAMES) {
        for (const auto& [name, _] : skills[species]["crafts"].items()) crafts.insert(name);
        for (const auto& [name, _] : skills[species]["wielding"].items()) weapons.insert(name);
        for (const auto& [name, _] : skills[species]["wearing"].items()) armours.insert(name);
    }
    const auto share = [](double part, double whole) { return whole > 0 ? percent(part / whole) : std::string(); };
    lines.push_back("# Crafts: how many have found each, and how many have ever tried it");
    lines.push_back(row({"~CRAFT", "GRAZER KNOW", "TRIED", "OMNIVORE KNOW", "TRIED", "PREDATOR KNOW", "TRIED"}));
    for (const std::string& craft : crafts) {
        std::vector<std::string> cells = {craft};
        for (const char* species : ANIMAL_NAMES) {
            const double living = number_in(skills[species], "living");
            cells.push_back(share(number_in(skills[species]["crafts"][craft], "known"), living));
            cells.push_back(share(number_in(skills[species]["crafts"][craft], "tried"), living));
        }
        lines.push_back(row(cells));
    }
    lines.push_back("");
    lines.push_back("# How each craft came to be known, by those who know it; a chain counts the teachers in a line");
    lines.push_back(row({"~CRAFT", "SPECIES", "KNOW", "DISCOVERED", "FROM A PARENT", "FROM AN ELDER", "WATCHED", "NOT RECORDED", "MASTERED", "LONGEST CHAIN"}));
    for (const std::string& craft : crafts) {
        for (const char* species : ANIMAL_NAMES) {
            const Json& known = skills[species]["crafts"][craft];
            if (number_in(known, "known") == 0) continue;
            std::vector<std::string> cells = {craft, capital(species)};
            for (const char* field : {"known", "discovered", "by_parent", "by_elder", "watched", "unrecorded", "mastered", "longest_chain"}) cells.push_back(number(number_in(known, field), 0));
            lines.push_back(row(cells));
        }
    }
    if (world.skills.contains("works")) {
        const Json& works = world.skills["works"];
        lines.push_back("");
        lines.push_back(format("In the world now: %.0f fires burning, %.0f shelters standing, %.0f begun.", number_in(works, "fires"), number_in(works, "shelters"), number_in(works, "sites")));
    }
    lines.push_back("");
    lines.push_back("# Gear in hand and on the body, of the living");
    lines.push_back(row({"~GEAR", "GRAZER", "OMNIVORE", "PREDATOR"}));
    for (const auto& [names, kind] : {std::pair{&weapons, "wielding"}, std::pair{&armours, "wearing"}}) {
        for (const std::string& name : *names) {
            if (name == "none") continue;
            std::vector<std::string> cells = {name};
            for (const char* species : ANIMAL_NAMES) cells.push_back(share(number_in(skills[species][kind], name.c_str()), number_in(skills[species], "living")));
            lines.push_back(row(cells));
        }
    }
    for (const char* species : ANIMAL_NAMES) {
        const double living = number_in(skills[species], "living");
        double armed = 0, armoured = 0;
        for (const auto& [name, count] : skills[species]["wielding"].items()) armed += name == "none" ? 0 : count.get<double>();
        for (const auto& [name, count] : skills[species]["wearing"].items()) armoured += name == "none" ? 0 : count.get<double>();
        if (living >= 10 && armed / living >= WIELDING_NOTED) findings.add(format("%s of %s wield a weapon.", percent(armed / living).c_str(), plural(species).c_str()));
        if (living >= 10 && armoured / living >= WIELDING_NOTED) findings.add(format("%s of %s wear armour.", percent(armoured / living).c_str(), plural(species).c_str()));
    }
    lines.push_back("");
    lines.push_back("# Teaching: a parent teaches an infant its first chance, an elder a student its second");
    lines.push_back(row({"~SPECIES", "LIVING", "INFANT TAUGHT", "ELDER TAUGHT", "ELDERS", "OLDEST OF ITS SPAN"}));
    for (const char* species : ANIMAL_NAMES) {
        const Json& kind = skills[species];
        const double living = number_in(kind, "living");
        lines.push_back(row({capital(species), number(living, 0), share(number_in(kind, "infants_taught"), living), share(number_in(kind, "taught_by_elder"), living),
                             number(number_in(kind, "elders"), 0), living ? percent(number_in(kind, "oldest_share")) : ""}));
        if (number_in(kind, "elders") >= 5 && number_in(kind, "taught_by_elder") == 0) {
            findings.add(format("%.0f %s are old enough to teach, yet no one living was taught by an elder.", number_in(kind, "elders"), plural(species).c_str()));
        }
    }
    return section;
}

std::string first_in_words(const std::string& event, const std::string& species, const std::string& craft) {
    const std::string who = capital(plural(species.c_str()));
    if (event == "tilled") return who + " first worked the land.";
    if (event == "planted") return who + " first planted a seed.";
    if (event == "fire_lit") return who + " lit their first fire.";
    if (event == "cooked") return who + " cooked for the first time.";
    if (event == "stored_food") return who + " first stored food for their herd.";
    if (event == "made_arrows") return who + " first made arrows for a bow.";
    if (event == "made_arrows_for_another") return who + " first made arrows for another's bow.";
    if (event == "shelter_finished") return who + " finished their first shelter.";
    if (event == "fought_over") return who + " first fought over a possession.";
    if (event == "won_a_fight") return who + " first won a fight over a possession.";
    if (event == "stole") return who + " first stole a possession.";
    if (event == "gave") return who + " first gave a possession to a friend.";
    if (event == "traded") return who + " first traded, an offer accepted.";
    if (event == "made_a_bow") return who + " first made a bow.";
    if (event == "tutored") return who + " was first tutored in " + craft + ".";
    if (event == "hit_in_practice") return who + " first hit the mark with a bow, in practice.";
    if (event == "shot_with_a_bow") return who + " first shot one with a bow.";
    if (event == "a_call_helped") return who + " first called to one of its kind that then got away or found food.";
    if (event == "recognised_a_leader") return who + " was first recognised a leader, the standout of enough of its kind.";
    if (event == "skinned") return who + " first wore a hide.";
    if (event == "caught_lying") return who + " was first seen fleeing a fight in a warrior's garb: a liar.";
    if (event == "ate_marrow") return who + " first crushed a bone for its marrow.";
    if (event == "loved_cooked") return who + " first came to love cooked food.";
    if (event == "sower_pride") return who + " first saw a seed it sowed come up.";
    if (event == "gave_in_to_meat") return who + " first gave in to meat: a grazer, marrow by marrow, turned omnivore.";
    if (event == "fertilized") return who + " first fed crushed bone to the land.";
    if (event == "road_finished") return who + " laid their first road.";
    if (event == "shelters_joined") return who + " first joined two shelters by road.";
    if (event == "discovered") return who + " first discovered " + craft + ".";
    if (event == "taught_by_parent") return who + " first had " + craft + " taught by a parent.";
    if (event == "taught_by_elder") return who + " first had " + craft + " taught by an elder: a guru.";
    if (event == "watched") return who + " first learnt " + craft + " by watching one of their kind.";
    if (event == "made_taught") return who + " first made " + craft + " from a taught recipe.";
    if (event == "first_elder") return who + " had their first elder, old enough to teach.";
    if (event == "extinct") return who + " died out.";
    if (event.rfind("chain_", 0) == 0) return who + " passed " + craft + " down a line of " + event.substr(6) + " teachers.";
    return who + ": " + event + " " + craft;
}

Section diary(const World& world, Findings& findings) {
    Section section{"Diary", {}};
    auto& lines = section.lines;
    if (lacks(world.diary, "diary", lines)) return section;
    const int since = world.diary.value("since", 0);
    lines.push_back("# The first time each thing was done");
    if (since > 0) lines.push_back(format("This world is older than its diary, which began at turn %d: a first here is the first since then.", since));
    if (world.diary["entries"].empty()) lines.push_back("Nothing yet.");
    else lines.push_back(row({"~TURN", "WHAT", "WHO"}));
    for (const Json& entry : world.diary["entries"]) {
        const std::string event = entry.value("event", ""), words = first_in_words(event, entry.value("species", ""), entry.value("craft", ""));
        const int who = entry.value("who", -1);
        lines.push_back(row({std::to_string(entry.value("turn", 0)), words, who >= 0 ? std::to_string(who) : ""}));
        if (event == "fire_lit" || event == "cooked" || event == "shelter_finished" || event == "road_finished" || event == "shelters_joined" || event == "taught_by_elder" || event == "made_taught") {
            findings.add(format("Turn %d: %s", entry.value("turn", 0), words.c_str()));
        }
    }
    return section;
}

Section calls(const World& world, Findings& findings) {
    Section section{"Calls", {}};
    auto& lines = section.lines;
    if (lacks(world.calls, "calls", lines)) return section;
    const Json& calls = world.calls["calls"];
    constexpr double MEANT = 0.15;  // a call made this much more with a hunter in sight than without, or heeded this much more
    constexpr int HEARD_ENOUGH = 30;
    lines.push_back("# How often each call is made, with a hunter in sight and without");
    lines.push_back(row({"~SPECIES", "CALL", "WITH HUNTER", "WITHOUT"}));
    for (const char* species : ANIMAL_NAMES) {
        const Json& kind = calls[species];
        for (const auto& [name, call] : kind["calls"].items()) {
            const double with = number_in(call, "made_with_hunter", -1), without = number_in(call, "made_without", -1);
            lines.push_back(row({capital(species), name, with >= 0 ? percent(with) : "", without >= 0 ? percent(without) : ""}));
            if (with >= 0 && without >= 0 && name != "alert" && with - without >= MEANT && kind.value("with_hunter", 0) >= HEARD_ENOUGH) {
                findings.add(format("%s make %s %s of the time with a hunter in sight and %s without: it may mean danger.", capital(plural(species)).c_str(), name.c_str(),
                                    percent(with).c_str(), percent(without).c_str()));
            }
        }
    }
    lines.push_back("");
    lines.push_back("# What hearing a call does: the share who flee with a hunter in sight, or move with none");
    lines.push_back(row({"~SPECIES", "CALL", "HEARD (HUNTER)", "FLED", "FLED (KIN)", "HEARD (NONE)", "MOVED"}));
    const auto cell = [](const Json& value, const char* key) { return value.contains(key) && value[key].is_number() ? percent(value[key].get<double>()) : std::string(); };
    for (const char* species : ANIMAL_NAMES) {
        const Json& kind = calls[species];
        lines.push_back(row({capital(species), "none heard", "", cell(kind, "fled_hearing_nothing"), "", "", cell(kind, "moved_hearing_nothing")}));
        for (const auto& [name, call] : kind["calls"].items()) {
            if (!call.contains("hunter_in_sight")) continue;
            const Json& threat = call["hunter_in_sight"];
            lines.push_back(row({capital(species), name, std::to_string(threat.value("heard", 0)), cell(threat, "fled_having_heard"), cell(threat, "fled_having_heard_kin"),
                                 std::to_string(call["no_hunter"].value("heard", 0)), cell(call["no_hunter"], "moved_having_heard")}));
            const double fled = number_in(threat, "fled_having_heard", -1), baseline = number_in(kind, "fled_hearing_nothing", -1);
            if (threat.value("heard", 0) >= HEARD_ENOUGH && fled >= 0 && baseline >= 0 && fled - baseline >= MEANT) {
                findings.add(format("%s who hear %s with a hunter in sight flee %s of the time, against %s hearing nothing: it is heeded.", capital(plural(species)).c_str(), name.c_str(),
                                    percent(fled).c_str(), percent(baseline).c_str()));
            }
        }
    }
    return section;
}

Section food(const World& world, Findings& findings) {
    Section section{"Food & carrying", {}};
    auto& lines = section.lines;
    if (lacks(world.carrying, "carrying", lines)) return section;
    const Json& carrying = world.carrying;
    const Json &taken = carrying["taken"], &dropped = carrying["dropped"], &eaten = carrying["eaten"], &now = carrying["now"];
    constexpr double SPOILING = 0.5;  // of what is dropped, rotting uneaten
    lines.push_back("# Since the world was begun or loaded");
    lines.push_back(row({"~TAKEN", "PORTIONS"}));
    for (const auto& [name, count] : taken.items()) lines.push_back(row({name, std::to_string(count.get<long long>())}));
    lines.push_back("");
    lines.push_back(row({"~DROPPED, EATEN, SPOILED", "PORTIONS"}));
    for (const auto& [name, count] : dropped.items()) lines.push_back(row({"dropped " + name, std::to_string(count.get<long long>())}));
    for (const auto& [name, count] : eaten.items()) lines.push_back(row({"eaten " + name, std::to_string(count.get<long long>())}));
    lines.push_back(row({"spoiled", std::to_string(carrying.value("spoiled", 0LL))}));
    lines.push_back("");
    lines.push_back("# In the world now");
    lines.push_back(row({"~WHAT", "HOW MANY"}));
    for (const auto& [name, count] : now.items()) lines.push_back(row({name, std::to_string(count.get<long long>())}));
    const double left = number_in(dropped, "meat") + number_in(dropped, "fruit"), spoiled = number_in(carrying, "spoiled");
    if (left >= 50 && spoiled / left > SPOILING) {
        findings.add(format("%s as many portions have spoiled as were dropped: piles are left to rot.", percent(spoiled / left).c_str()));
    }
    return section;
}

Section speed(const World& world) {
    Section section{"Speed", {}};
    auto& lines = section.lines;
    if (lacks(world.timings, "timings", lines)) return section;
    const Json& total = world.timings["ms_total"];
    double all = 0;
    for (const auto& [_, ms] : total.items()) all += ms.get<double>();
    const int turn = std::max(1, world.timings.value("turn", 0));
    lines.push_back("# Where a turn's time goes, since the world was loaded or begun");
    lines.push_back(row({"~PART", "SECONDS", "SHARE", "MS A TURN"}));
    for (const auto& [name, ms] : total.items()) {
        lines.push_back(row({name, number(ms.get<double>() / 1000, 1), all > 0 ? percent(ms.get<double>() / all) : "", number(ms.get<double>() / turn, 2)}));
    }
    lines.push_back(row({"all", number(all / 1000, 1), "", number(all / turn, 2)}));
    std::vector<std::pair<double, std::string>> ranked;
    for (const auto& [name, action] : world.timings["acting"].items()) ranked.emplace_back(number_in(action, "ms"), name);
    std::sort(ranked.rbegin(), ranked.rend());
    lines.push_back("");
    lines.push_back("# Within acting: the actions that take longest");
    lines.push_back(row({"~ACTION", "SECONDS", "TAKEN", "MICROSECONDS EACH"}));
    for (std::size_t at = 0; at < std::min<std::size_t>(12, ranked.size()); ++at) {
        const double taken = number_in(world.timings["acting"][ranked[at].second], "taken");
        lines.push_back(row({ranked[at].second, number(ranked[at].first / 1000, 1), number(taken, 0), taken ? number(1000 * ranked[at].first / taken, 1) : ""}));
    }
    return section;
}

Section climate(const World& world) {
    Section section{"Climate & grass", {}};
    auto& lines = section.lines;
    if (!world.climate.is_object()) {
        lines.push_back("The probe gave no climate to read.");
        return section;
    }
    const Json& rows = world.climate["rows"];
    const int height = static_cast<int>(rows.size());
    if (!height) return section;
    const int bands = std::min(CLIMATE_BANDS, height);
    std::vector<std::array<int, 3>> living(static_cast<std::size_t>(bands));  // by band, then animal species
    const auto band_of = [&](int y) { return std::clamp(y * bands / height, 0, bands - 1); };
    if (world.animals.is_object()) {
        for (const Json& animal : world.animals["animals"]) {
            const std::string species = animal.value("species", "");
            for (std::size_t kind = 0; kind < ANIMAL_NAMES.size(); ++kind) {
                if (species == ANIMAL_NAMES[kind]) living[static_cast<std::size_t>(band_of(animal.value("y", 0)))][kind] += 1;
            }
        }
    }
    lines.push_back(format("# The map from north to south, in %d bands; the season: %s", bands, world.climate.value("season", "").c_str()));
    lines.push_back("Temperatures run 0 hot to 3 very cold; usual is the zone's temperature with no season.");
    lines.push_back(row({"~ROWS", "NOW", "USUAL", "", "GROWTH", "GRASS", "SEA", "GRAZERS", "OMNIVORES", "PREDATORS"}));
    for (int band = 0; band < bands; ++band) {
        const int from = band * height / bands, to = (band + 1) * height / bands;
        double now = 0, usual = 0, growth = 0;
        int grass = 0, sea = 0;
        for (int y = from; y < to; ++y) {
            const Json& line = rows[static_cast<std::size_t>(y)];
            now += number_in(line, "temperature");
            usual += number_in(line, "zone");
            growth += number_in(line, "growth");
            grass += line.value("grass", 0);
            sea += line.value("sea", 0);
        }
        const double n = std::max(1, to - from);
        const auto& here = living[static_cast<std::size_t>(band)];
        lines.push_back(row({format("%d-%d", from, to - 1), number(now / n, 2), number(usual / n, 2), temperature_name(now / n), number(growth / n, 2),
                             std::to_string(grass), std::to_string(sea), std::to_string(here[0]), std::to_string(here[1]), std::to_string(here[2])}));
    }
    return section;
}

Section rules(const World& world) {
    Section section{"Rules & settings", {}};
    auto& lines = section.lines;
    if (world.settings.is_object()) {
        lines.push_back("# The world's settings");
        for (const auto& [key, value] : world.settings.items()) lines.push_back(row({key, value.is_string() ? value.get<std::string>() : value.dump()}));
        lines.push_back("");
    }
    if (!world.rules.is_object()) return section;
    std::map<std::string, std::vector<std::pair<std::string, double>>> grouped;
    for (const auto& [key, rule] : world.rules["rules"].items()) grouped[rule.value("group", "")].emplace_back(rule.value("label", key), number_in(rule, "value"));
    for (auto& [group, entries] : grouped) {
        lines.push_back("# " + group);
        for (const auto& [label, value] : entries) {
            lines.push_back(row({label, value == std::floor(value) && std::abs(value) < 1e9 ? format("%.0f", value) : format("%g", value)}));
        }
        lines.push_back("");
    }
    return section;
}

// ---- the language ----

// Recognised against not, from two {hearers, met_share}: the cells of a row, and its z (0 when too few).
struct Split {
    double heard = 0, met = 0, unheard = 0, unmet = 0;
    double z() const {
        if (heard < FEW_HEARERS || unheard < FEW_HEARERS) return 0.0;
        const double p1 = met / heard, p2 = unmet / unheard, pooled = (met + unmet) / (heard + unheard);
        const double spread = std::sqrt(std::max(pooled * (1 - pooled), 1e-9) * (1 / heard + 1 / unheard));
        return (p1 - p2) / spread;
    }
};

Split split_of(const Json& node) {
    Split split;
    if (!node.is_object()) return split;
    for (auto [part, heard, met] : {std::tuple{"recognised", &split.heard, &split.met}, std::tuple{"not_recognised", &split.unheard, &split.unmet}}) {
        if (!node.contains(part)) continue;
        *heard = number_in(node[part], "hearers");
        *met = *heard * number_in(node[part], "met_share");
    }
    return split;
}

void split_row(std::vector<std::string>& lines, const std::string& name, const Split& split) {
    if (split.heard + split.unheard <= 0) return;
    const auto share = [](double met, double heard) { return heard > 0 ? number(met / heard, 3) : std::string(""); };
    const double z = split.z();
    lines.push_back(row({name, number(split.heard, 0), share(split.met, split.heard), number(split.unheard, 0), share(split.unmet, split.unheard),
                         z != 0.0 ? format("%+.1f", z) : std::string("")}));
}

Section language(const World& world, Findings& findings) {
    Section section{"Language", {}};
    auto& lines = section.lines;
    const Json& language = world.language;
    if (!language.is_object() || !language.contains("species")) {
        lines.push_back("The probe gave no language.");
        return section;
    }
    lines.push_back("Words for wishes: who holds one for each wish, and whether hearers who recognise a caller's word meet its wish more "
                    "often than those who don't (met share), split by how it was said, whose it was, and the hearer's trust in the caller. "
                    "Hearers are counted since the world began or its counts were last reset (they are saved with it); z is recognised against not, beyond 3 standing out.");
    for (const char* species : ANIMAL_NAMES) {
        if (!language["species"].contains(species)) continue;
        const Json& words = language["species"][species]["wish_words"];
        if (!words.is_object()) continue;
        const std::string kind = capital(plural(species));
        lines.push_back("# " + kind);
        if (words.contains("by_wish")) {
            lines.push_back("~" + row({"Wish", "Holders", "Commonest word", "Its share"}));
            for (const auto& [wish, held] : words["by_wish"].items()) {
                const double holders = number_in(held, "holders");
                if (holders <= 0) continue;
                const std::string commonest = held.value("commonest", std::string());
                lines.push_back(row({wish, number(holders, 0), commonest, percent(number_in(held, "commonest_share"))}));
                if (commonest.find(':') != std::string::npos) {
                    findings.add(format("%s' commonest word for %s is borrowed from another species (%s).", kind.c_str(), wish.c_str(), commonest.c_str()));
                }
            }
        }
        lines.push_back("~" + row({"Hearers", "Recognised", "Met", "Not recognised", "Met", "z"}));
        split_row(lines, "all", split_of(words));
        if (words.contains("by_voice")) {
            for (const char* voice : {"brain", "word", "instinct", "forced"}) {
                if (!words["by_voice"].contains(voice)) continue;
                const Split split = split_of(words["by_voice"][voice]);
                split_row(lines, std::string("said ") + (std::string(voice) == "word" ? "by habit" : std::string("by ") + voice), split);
                if (std::string(voice) == "word" && split.z() <= -STANDS_OUT) {
                    findings.add(format("%s' words said by habit are met less by hearers who recognise them (z %+.1f): habit words have gone against their meaning.",
                                        kind.c_str(), split.z()));
                }
            }
        }
        if (words.contains("by_caller")) {
            for (const char* whose : {"own_dialect", "other_dialect", "other_species"}) {
                if (!words["by_caller"].contains(whose)) continue;
                std::string name = std::string("from ") + whose;
                std::replace(name.begin(), name.end(), '_', ' ');
                split_row(lines, name, split_of(words["by_caller"][whose]));
            }
        }
        if (words.contains("trust") && words["trust"].contains("by_trust")) {
            for (const char* band : {"trusted", "neutral", "distrusted"}) {
                if (words["trust"]["by_trust"].contains(band)) split_row(lines, std::string("from the ") + band, split_of(words["trust"]["by_trust"][band]));
            }
        }
        const Split all = split_of(words);
        if (all.z() >= STANDS_OUT) findings.add(format("%s understand their words: hearers who recognise a word meet its wish more often (z %+.1f).", kind.c_str(), all.z()));
        if (words.contains("trust")) {
            const Json& trust = words["trust"];
            lines.push_back(format("Trust: %s judge someone; mean trust %s, %s of speakers trusted, %s distrusted.", percent(number_in(trust, "judging_share")).c_str(),
                                   number(number_in(trust, "mean_trust"), 2).c_str(), percent(number_in(trust, "trusted_share")).c_str(),
                                   percent(number_in(trust, "distrusted_share")).c_str()));
        }
    }
    return section;
}

// ---- every other route, as it is ----

std::string spoken(std::string key) {
    std::replace(key.begin(), key.end(), '_', ' ');
    return key;
}

std::string scalar(const Json& value) {
    if (value.is_null()) return "none";
    if (value.is_boolean()) return value.get<bool>() ? "yes" : "no";
    if (value.is_number_integer() || value.is_number_unsigned()) return value.dump();
    if (value.is_number()) {
        const double number = value.get<double>();
        return std::abs(number) >= 100 || number == std::floor(number) ? format("%.0f", number) : format("%.3g", number);
    }
    if (value.is_string()) return value.get<std::string>();
    return value.dump();
}

bool flat(const Json& value) { return !value.is_object() && !value.is_array(); }

void shown(const Json& value, const std::string& key, int depth, std::vector<std::string>& lines) {
    if (lines.size() >= SECTION_LINES) return;
    const std::string indent(static_cast<std::size_t>(std::max(0, depth - 1)) * 2, ' ');
    const std::string name = spoken(key);
    if (flat(value)) {
        lines.push_back(indent + name + ": " + scalar(value));
        return;
    }
    if (depth >= DEEPEST) {
        lines.push_back(indent + name + ": " + value.dump().substr(0, 200));
        return;
    }
    if (value.is_object()) {
        if (depth == 0) {
            for (const auto& [inner, part] : value.items()) shown(part, inner, 1, lines);
            return;
        }
        if (value.empty()) {
            lines.push_back(indent + name + ": none");
            return;
        }
        lines.push_back(depth == 1 ? "# " + capital(name) : indent + name + ":");
        for (const auto& [inner, part] : value.items()) shown(part, inner, depth + 1, lines);
        return;
    }
    // A list: plain values on one line; objects of plain values as a table; anything else, its first few shown
    if (value.empty()) {
        lines.push_back(indent + name + ": none");
        return;
    }
    if (std::all_of(value.begin(), value.end(), flat)) {
        std::string text;
        for (std::size_t at = 0; at < value.size() && at < 3 * LIST_ROWS; ++at) text += (at ? ", " : "") + scalar(value[at]);
        if (value.size() > 3 * LIST_ROWS) text += format(" ... (%zu in all)", value.size());
        lines.push_back(indent + name + ": " + text);
        return;
    }
    const bool table = std::all_of(value.begin(), value.end(), [](const Json& item) {
        return item.is_object() && std::all_of(item.begin(), item.end(), [](const Json& cell) { return flat(cell) || (cell.is_array() && cell.size() <= 4); });
    });
    if (depth == 1) lines.push_back("# " + capital(name));
    else lines.push_back(indent + name + ":");
    if (table) {
        std::vector<std::string> columns;
        for (std::size_t at = 0; at < value.size() && at < LIST_ROWS; ++at) {
            for (const auto& [column, _] : value[at].items()) {
                if (std::find(columns.begin(), columns.end(), column) == columns.end()) columns.push_back(column);
            }
        }
        std::vector<std::string> heading;
        for (const std::string& column : columns) heading.push_back(spoken(column));
        lines.push_back("~" + row(heading));
        for (std::size_t at = 0; at < value.size() && at < LIST_ROWS; ++at) {
            std::vector<std::string> cells;
            for (const std::string& column : columns) cells.push_back(value[at].contains(column) ? scalar(value[at][column]) : std::string());
            lines.push_back(row(cells));
        }
    } else {
        for (std::size_t at = 0; at < value.size() && at < 3; ++at) shown(value[at], format("%zu", at + 1), depth + 1, lines);
    }
    if (value.size() > (table ? LIST_ROWS : 3)) lines.push_back(indent + format("(%zu in all, the first %zu shown)", value.size(), table ? LIST_ROWS : std::size_t{3}));
}

Section as_it_is(const std::string& route, const Json& answer) {
    std::string title = route.substr(0, route.find('?'));
    Section section{capital(spoken(title)), {}};
    if (answer.is_null()) section.lines.push_back("The probe gave no " + spoken(title) + ".");
    else shown(answer, title, 0, section.lines);
    if (section.lines.empty()) section.lines.push_back("Nothing yet.");
    if (section.lines.size() >= SECTION_LINES) section.lines.push_back("(cut short)");
    return section;
}

Section from_text(const std::string& title, const std::string& text) {
    Section section{title, {}};
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        section.lines.push_back(line);
    }
    if (section.lines.empty()) section.lines.push_back("The probe gave no " + title + ".");
    return section;
}

}  // namespace

std::vector<std::string> cells_of(const std::string& line) {
    std::vector<std::string> cells;
    for (std::size_t start = 0;;) {
        const std::size_t end = line.find('\t', start);
        cells.push_back(line.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) return cells;
        start = end + 1;
    }
}

World gather(Source& source) {
    World world;
    world.name = source.name();
    world.state = source.get("state");  // without the state, there's no world to report
    const auto read = [&](Json& into, const std::string& route) {
        try {
            into = source.get(route);
        } catch (const std::exception& error) {
            world.missing.push_back(error.what());
        }
    };
    read(world.settings, "settings");
    read(world.rules, "rules");
    read(world.history, "history?points=" + std::to_string(HISTORY_POINTS));
    read(world.deaths, "deaths?limit=" + std::to_string(DEATHS_READ));
    read(world.insights, "insights");
    read(world.climate, "climate");
    read(world.animals, "animals?limit=1000000");
    read(world.minds, "minds");
    read(world.skills, "skills");
    read(world.diary, "diary");
    read(world.calls, "calls");
    read(world.carrying, "carrying");
    read(world.timings, "timings");
    read(world.language, "language");
    for (const char* route : MORE_ROUTES) {
        world.more.emplace_back(route, Json());
        read(world.more.back().second, route);
    }
    for (const char* species : ANIMAL_NAMES) read(world.herds[species], std::string("herds?species=") + species);
    for (auto [into, route] : {std::pair{&world.brain_report, "reports/brain"}, std::pair{&world.death_report, "reports/deaths"}}) {
        try {
            *into = source.text(route);
        } catch (const std::exception& error) {
            world.missing.push_back(error.what());
        }
    }
    return world;
}

Analysis analyse(const World& world) {
    Findings findings;
    std::vector<Section> sections = {population(world, findings), condition(world, findings), deaths(world, findings),
                                     brains(world, findings),     tools(world, findings),     diary(world, findings),     calls(world, findings),
                                     food(world, findings),       herds(world, findings),     climate(world),
                                     language(world, findings),   speed(world),               rules(world),
                                     from_text("Brain report", world.brain_report),               from_text("Death report", world.death_report)};
    for (const auto& [route, answer] : world.more) sections.push_back(as_it_is(route, answer));
    Section summary{"Summary", {}};
    auto& lines = summary.lines;
    const Json& state = world.state;
    lines.push_back("# " + world.name);
    lines.push_back(format("Turn %d, year %d, season %s. The map is %d by %d.", state.value("turn", 0), state.value("year", 0),
                           state.value("season", "").c_str(), state.value("width", 0), state.value("height", 0)));
    if (state.contains("day_length")) {
        lines.push_back(format("A day is %d turns; night covers %d columns from column %d, running east.", state.value("day_length", 0), state.value("night_width", 0),
                               state.value("night_start", 0)));
    }
    if (world.settings.is_object() && world.settings.value("ended", false)) lines.push_back("! This world has ended.");
    lines.push_back("");
    lines.push_back(row({"~", "PLANTS", "GRAZERS", "OMNIVORES", "PREDATORS"}));
    lines.push_back(row({"Alive", std::to_string(state["alive"].value("plant", 0)), std::to_string(state["alive"].value("grazer", 0)),
                         std::to_string(state["alive"].value("omnivore", 0)), std::to_string(state["alive"].value("predator", 0))}));
    lines.push_back("");
    lines.push_back("# What stands out");
    if (findings.lines.empty()) lines.push_back("Nothing stands out: every species is near its usual numbers, and nothing is going wrong.");
    lines.insert(lines.end(), findings.lines.begin(), findings.lines.end());
    if (!world.missing.empty()) {
        lines.push_back("");
        lines.push_back("# Not read");
        lines.insert(lines.end(), world.missing.begin(), world.missing.end());
    }
    Analysis analysis;
    analysis.sections.push_back(std::move(summary));
    for (Section& section : sections) analysis.sections.push_back(std::move(section));
    return analysis;
}

std::string as_text(const Analysis& analysis) {
    std::string text;
    for (const Section& section : analysis.sections) {
        const std::string title = "== " + section.title + " ==";
        text += title + "\n\n";
        // Each run of table lines lined up by its own columns.
        const auto& lines = section.lines;
        for (std::size_t at = 0; at < lines.size();) {
            if (lines[at].find('\t') == std::string::npos) {
                const std::string& line = lines[at++];
                text += (line.rfind("# ", 0) == 0 ? line.substr(2) : line) + "\n";
                continue;
            }
            std::size_t end = at;
            std::vector<std::size_t> widths;
            for (; end < lines.size() && lines[end].find('\t') != std::string::npos; ++end) {
                std::vector<std::string> cells = cells_of(lines[end]);
                if (!cells[0].empty() && cells[0][0] == '~') cells[0].erase(0, 1);
                widths.resize(std::max(widths.size(), cells.size()));
                for (std::size_t c = 0; c < cells.size(); ++c) widths[c] = std::max(widths[c], cells[c].size());
            }
            for (; at < end; ++at) {
                std::vector<std::string> cells = cells_of(lines[at]);
                if (!cells[0].empty() && cells[0][0] == '~') cells[0].erase(0, 1);
                std::string line;
                for (std::size_t c = 0; c < cells.size(); ++c) {
                    const std::string pad(widths[c] - cells[c].size(), ' ');
                    line += c == 0 ? cells[c] + pad : "  " + pad + cells[c];
                }
                while (!line.empty() && line.back() == ' ') line.pop_back();
                text += line + "\n";
            }
        }
        text += "\n";
    }
    return text;
}

}  // namespace bitzkey::report
