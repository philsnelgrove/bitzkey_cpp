// Brain size bench: do bigger Bitzkey brains learn worse in a short life, whatever the world asks of them?
//
// A toy, touching no world. A fixed teacher gives each of ACTIONS actions a value from the senses: a straight part
// (each lit sense adds or takes away) and a tangled part (pairs of senses that matter only together, which a hidden
// layer must find). Each lesson shows a brain random senses (a few lit, as an animal's are) and one action's true value,
// and the brain learns it by Brain::learn, at the world's learning rate for its intellect (learning_rate in
// Simulation.cpp: LEARNING_RATE x (LEARNING_FLOOR + s(1 + LEARNING_BOOST s)), s = intellect/TRAIT_MAX, a grazer's).
// Brains are shaped as the world shapes them (depth_for, width_for).
//
// Three starts, as a brain begins in the world:
//   fresh     a random brain of its size (Brain::random);
//   inherited a child (Brain::inherit) of two parents of its own size, each taught a whole life first;
//   grown     a child of its size from two one-layer parents taught a whole life (a brain grown deeper by mutation);
//   childhood a random brain whose first lessons, its infancy, come at the infant's rate (CHILD_PLASTICITY), an infancy
//             of --child lessons at the dullest made longer by BRAIN_CHILDHOOD at the brightest.
// It reports, by intellect and start, R squared on unseen senses (1 knows the teacher, 0 no better than the mean)
// after each count of lessons, averaged over seeds. A grazer lives ~120 turns and an omnivore ~1,200, each turn a
// few lessons.
#include "core/Brain.hpp"
#include "core/PyRandom.hpp"
#include "core/Simulation.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace bitzkey;

namespace {

constexpr int ACTIONS = 8;     // the actions taught (Eat, Forage, ... the first eight outputs)
constexpr int USED = 64;       // the senses the teacher reads
constexpr int LIT = 12;        // senses lit in a moment
constexpr int PAIRS = 24;      // tangled pairs per action
const std::array<int, 6> CHECKS = {100, 300, 1000, 3000, 10000, 30000};

struct Teacher {
    std::array<std::array<double, USED>, ACTIONS> straight{};
    std::array<std::array<std::array<int, 3>, PAIRS>, ACTIONS> pairs{};  // a, b, sign
    double tangle = 1.0;
    double value(const Senses& s, int action) const {
        double v = 0.0;
        for (int j = 0; j < USED; ++j) v += straight[action][j] * s[j];
        for (const auto& p : pairs[action]) v += tangle * p[2] * s[p[0]] * s[p[1]];
        return v;
    }
};

Teacher make_teacher(PyRandom& rng, double tangle) {
    Teacher t;
    t.tangle = tangle;
    for (auto& row : t.straight)
        for (double& w : row) w = rng.uniform(-0.3, 0.3);
    for (auto& row : t.pairs)
        for (auto& p : row) p = {static_cast<int>(rng.uniform(0, USED)) % USED, static_cast<int>(rng.uniform(0, USED)) % USED, rng.uniform(0, 1) < 0.5 ? -1 : 1};
    return t;
}

Senses moment(PyRandom& rng) {
    Senses s{};
    for (int k = 0; k < LIT; ++k) s[static_cast<int>(rng.uniform(0, USED)) % USED] = rng.uniform(0.2, 1.0);
    return s;
}

double rate_for(int intellect) {
    const double s = static_cast<double>(intellect) / TRAIT_MAX;
    return LEARNING_RATE * (LEARNING_FLOOR + s * (1 + LEARNING_BOOST * s));
}

void teach(Brain& brain, const Teacher& t, PyRandom& rng, int lessons, double rate) {
    for (int n = 0; n < lessons; ++n) {
        const Senses s = moment(rng);
        const int a = static_cast<int>(rng.uniform(0, ACTIONS)) % ACTIONS;
        brain.learn(s, a, t.value(s, a), rate);
    }
}

double r_squared(const Brain& brain, const Teacher& t, const std::vector<Senses>& tests) {
    double err = 0.0, sum = 0.0, sq = 0.0;
    long long n = 0;
    for (const Senses& s : tests) {
        const Values v = brain.values(s);
        for (int a = 0; a < ACTIONS; ++a) {
            const double truth = t.value(s, a);
            err += (v[a] - truth) * (v[a] - truth);
            sum += truth, sq += truth * truth, ++n;
        }
    }
    const double var = sq / n - (sum / n) * (sum / n);
    return 1.0 - (err / n) / var;
}

}  // namespace

int main(int argc, char** argv) {
    int seeds = 4, life = 1000, child = 100;
    double tangle = 1.0;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string arg = argv[i];
        if (arg == "--seeds") seeds = std::atoi(argv[i + 1]);
        else if (arg == "--life") life = std::atoi(argv[i + 1]);  // lessons each parent is taught before breeding
        else if (arg == "--tangle") tangle = std::atof(argv[i + 1]);
        else if (arg == "--rate") LEARNING_RATE = std::atof(argv[i + 1]);
        else if (arg == "--child") child = std::atoi(argv[i + 1]);  // lessons in the dullest's infancy
    }
    std::printf("brain size bench: seeds %d, parents' life %d lessons, tangle %.2f, LEARNING_RATE %.4f\n", seeds, life, tangle, LEARNING_RATE);
    std::printf("infancy %d lessons at the dullest, BRAIN_CHILDHOOD %.2f, CHILD_PLASTICITY %.2f\n", child, BRAIN_CHILDHOOD, CHILD_PLASTICITY);
    std::printf("R squared on unseen senses (1 = knows the teacher) after N lessons\n");
    std::printf("%-10s %3s %6s %7s", "start", "int", "shape", "rate");
    for (const int c : CHECKS) std::printf(" %7d", c);
    std::printf("\n");
    for (const char* start : {"fresh", "inherited", "grown", "childhood"}) {
        for (const int intellect : {0, 1, 2, 3, 4, 5, 7}) {
            const int depth = depth_for(intellect), width = width_for(intellect);
            const double rate = rate_for(intellect);
            std::array<double, CHECKS.size()> mean{};
            for (int seed = 1; seed <= seeds; ++seed) {
                PyRandom rng(static_cast<std::uint64_t>(seed) * 7919);
                const Teacher t = make_teacher(rng, tangle);
                std::vector<Senses> tests;
                for (int k = 0; k < 400; ++k) tests.push_back(moment(rng));
                Brain brain;
                const std::string kind = start;
                if (kind == "fresh" || kind == "childhood") {
                    brain = Brain::random(rng, depth, width);
                } else {
                    const int pd = kind == "grown" ? 1 : depth, pw = kind == "grown" ? BASE_WIDTH : width;
                    const double pr = kind == "grown" ? rate_for(1) : rate;
                    Brain mother = Brain::random(rng, pd, pw), father = Brain::random(rng, pd, pw);
                    teach(mother, t, rng, life, pr);
                    teach(father, t, rng, life, pr);
                    brain = Brain::inherit(mother, father, rng, depth, width);
                }
                int done = 0;
                const double bright = static_cast<double>(intellect) / TRAIT_MAX;
                const int infancy = kind == "childhood" ? static_cast<int>(child * (1 + BRAIN_CHILDHOOD * bright) + 0.5) : 0;
                const double infant_rate = rate * (1 + CHILD_PLASTICITY * bright);
                for (std::size_t c = 0; c < CHECKS.size(); ++c) {
                    const int young = std::max(0, std::min(CHECKS[c], infancy) - done);  // lessons still in its infancy
                    teach(brain, t, rng, young, infant_rate);
                    teach(brain, t, rng, CHECKS[c] - done - young, rate);
                    done = CHECKS[c];
                    mean[c] += r_squared(brain, t, tests) / seeds;
                }
            }
            std::printf("%-10s %3d %3dx%-2d %7.4f", start, intellect, depth, width, rate);
            for (const double m : mean) std::printf(" %7.3f", m);
            std::printf("\n");
            std::fflush(stdout);
        }
    }
    return 0;
}
