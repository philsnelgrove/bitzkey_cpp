#pragma once
// What happens in the world, written down as it happens, a line of JSON each, for programs that would rather be told
// than ask again and again. A program watching the file learns of:
//   opened   a world is running: its state, every death by cause, and its whole diary
//   first    a new entry in the world's diary: something done for the first time
//   season   the season has turned: the state and the deaths, and the year that ended, if one did
//   closed   the world is let go: the state and the deaths
// Each line says when, in which run of the program, and its place there. It only watches, and draws on no chance.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

#include <nlohmann/json.hpp>

#include "core/Simulation.hpp"
#include "net/Probe.hpp"

namespace bitzkey::net {

class WorldEvents {
public:
    static constexpr std::uintmax_t LARGEST = 2'000'000;  // bytes: a file grown beyond it is set aside as the next world opens

    WorldEvents(std::filesystem::path file, const Probe& probe);

    // On the world's thread.
    void opened(Simulation& world);
    void turned(Simulation& world);
    void closed(Simulation& world);

private:
    void write(const char* event, nlohmann::json line);  // a file that can't be written is let be: the world goes on
    nlohmann::json reading(Simulation& world) const;

    std::filesystem::path file_;
    const Probe& probe_;
    std::string run_;
    int count_ = 0;
    std::size_t firsts_ = 0;  // the diary's entries already told
    int quarter_ = 0;         // seasons since the world began
};

}  // namespace bitzkey::net
