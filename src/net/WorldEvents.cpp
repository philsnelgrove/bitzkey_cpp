#include "net/WorldEvents.hpp"

#include <chrono>
#include <fstream>
#include <system_error>

namespace bitzkey::net {

namespace {

int quarters(int turn) { return 4 * (year(turn) - 1) + season(turn); }

}  // namespace

WorldEvents::WorldEvents(std::filesystem::path file, const Probe& probe)
    : file_(std::move(file)), probe_(probe),
      run_(std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count())) {}

void WorldEvents::opened(Simulation& world) {
    std::error_code error;
    if (const auto size = std::filesystem::file_size(file_, error); !error && size > LARGEST) {
        auto aside = file_;
        aside += ".old";
        std::filesystem::rename(file_, aside, error);  // over the one before; if it can't be, the file grows on
    }
    firsts_ = world.diary().size();
    quarter_ = quarters(world.turn());
    nlohmann::json line = reading(world);
    line["diary"] = probe_.diary(world)["entries"];
    write("opened", std::move(line));
}

void WorldEvents::turned(Simulation& world) {
    const auto& diary = world.diary();
    for (; firsts_ < diary.size(); ++firsts_) {
        const auto& entry = diary[firsts_];
        write("first", {{"turn", entry.turn}, {"first", {{"turn", entry.turn}, {"event", entry.event}, {"species", entry.species}, {"craft", entry.craft}, {"who", entry.who}}}});
    }
    const int now = quarters(world.turn());
    if (now == quarter_) return;
    nlohmann::json line = reading(world);
    if (now / 4 != quarter_ / 4) line["year_ended"] = quarter_ / 4 + 1;
    quarter_ = now;
    write("season", std::move(line));
}

void WorldEvents::closed(Simulation& world) { write("closed", reading(world)); }

nlohmann::json WorldEvents::reading(Simulation& world) const {
    return {{"turn", world.turn()}, {"state", probe_.state(world)}, {"next_identifier", world.next_identifier()},
            {"deaths", probe_.deaths(world, 0, "", "", 0)["since_the_start"]}};
}

void WorldEvents::write(const char* event, nlohmann::json line) {
    line["event"] = event;
    line["run"] = run_;
    line["n"] = ++count_;
    line["at"] = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    std::ofstream out(file_, std::ios::app | std::ios::binary);
    out << line.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + "\n";
}

}  // namespace bitzkey::net
