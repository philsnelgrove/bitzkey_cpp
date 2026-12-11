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

#include <algorithm>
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

// Skip connections (--skips): every hidden layer after the first adds its work to what it was given,
// h' = h + tanh(W h + b), rather than replacing it, so a layer with nothing to add passes the signal on and the
// error reaches the first layer undimmed. The first layer can't skip: it turns the senses into the brain's width.
// Written here on the brain's own weights, as Brain::values and Brain::learn are, so plain brains are unchanged.
bool SKIPS = false;

// With skips, a fresh brain's layers after the first start at SKIP_START of their size: small, it begins calm.
void start_small(Brain& brain) {
    if (!SKIPS) return;
    for (int index = 1; index < brain.depth(); ++index) {
        for (double& weight : brain.layers[static_cast<std::size_t>(index)].weights) weight *= SKIP_START;
    }
}

void forward(const Brain& brain, const Senses& inputs, std::vector<std::vector<double>>& found) {
    found.resize(brain.layers.size() + 1);
    found[0].resize(INPUT_SIZE);
    for (int sense = 0; sense < INPUT_SIZE; ++sense) found[0][static_cast<std::size_t>(sense)] = read_sense(sense, inputs[sense]);
    for (std::size_t index = 0; index < brain.layers.size(); ++index) {
        const Layer& layer = brain.layers[index];
        const std::vector<double>& below = found[index];
        std::vector<double>& output = found[index + 1];
        output.resize(static_cast<std::size_t>(layer.neurons()));
        for (int neuron = 0; neuron < layer.neurons(); ++neuron) {
            double sum = layer.biases[static_cast<std::size_t>(neuron)];
            const double* row = layer.row(neuron);
            for (int k = 0; k < layer.reads; ++k) sum += row[k] * below[static_cast<std::size_t>(k)];
            output[static_cast<std::size_t>(neuron)] = std::tanh(sum) + (index > 0 ? below[static_cast<std::size_t>(neuron)] : 0.0);
        }
    }
}

Values values_of(const Brain& brain, const Senses& inputs) {
    if (!SKIPS) return brain.values(inputs);
    std::vector<std::vector<double>> found;
    forward(brain, inputs, found);
    const std::vector<double>& top = found.back();
    Values values{};
    for (int output = 0; output < OUTPUT_COUNT; ++output) {
        double sum = brain.output_biases[output];
        for (std::size_t k = 0; k < top.size(); ++k) sum += brain.output_weights[output][k] * top[k];
        values[output] = sum / VALUE_SCALE;
    }
    return values;
}

void learn_of(Brain& brain, const Senses& inputs, int action, double target, double rate) {
    if (!SKIPS) return brain.learn(inputs, action, target, rate);
    std::vector<std::vector<double>> found;
    forward(brain, inputs, found);
    const std::vector<double>& top = found.back();
    const int width = brain.width();
    double sum = brain.output_biases[action];
    for (int k = 0; k < width; ++k) sum += brain.output_weights[action][static_cast<std::size_t>(k)] * top[static_cast<std::size_t>(k)];
    const double error = std::max(-LESSON_LIMIT, std::min(LESSON_LIMIT, sum / VALUE_SCALE - target));
    std::vector<double> gradient(static_cast<std::size_t>(width));
    for (int k = 0; k < width; ++k) gradient[static_cast<std::size_t>(k)] = error * brain.output_weights[action][static_cast<std::size_t>(k)];
    const double output_step = rate * error * VALUE_SCALE;
    for (int k = 0; k < width; ++k) brain.output_weights[action][static_cast<std::size_t>(k)] -= output_step * top[static_cast<std::size_t>(k)];
    for (int index = brain.depth() - 1; index >= 0; --index) {
        Layer& layer = brain.layers[static_cast<std::size_t>(index)];
        const std::vector<double>& below = found[static_cast<std::size_t>(index)];
        std::vector<double> delta(static_cast<std::size_t>(width));
        for (int neuron = 0; neuron < width; ++neuron) {
            // the slope of tanh at this neuron: its output less what the skip carried past it
            const double value = found[static_cast<std::size_t>(index) + 1][static_cast<std::size_t>(neuron)] -
                                 (index > 0 ? below[static_cast<std::size_t>(neuron)] : 0.0);
            delta[static_cast<std::size_t>(neuron)] = gradient[static_cast<std::size_t>(neuron)] * (1 - value * value + FLAT_SPOT);
        }
        if (index > 0) {  // the error below: back through the weights, and straight down the skip
            std::vector<double> next(gradient);
            for (int neuron = 0; neuron < width; ++neuron) {
                const double* row = layer.row(neuron);
                for (int k = 0; k < layer.reads; ++k) next[static_cast<std::size_t>(k)] += row[k] * delta[static_cast<std::size_t>(neuron)];
            }
            gradient = std::move(next);
        }
        for (int neuron = 0; neuron < width; ++neuron) {
            layer.biases[static_cast<std::size_t>(neuron)] -= rate * delta[static_cast<std::size_t>(neuron)];
            double* row = layer.row(neuron);
            for (int k = 0; k < layer.reads; ++k) row[k] -= rate * delta[static_cast<std::size_t>(neuron)] * below[static_cast<std::size_t>(k)];
        }
    }
    brain.output_biases[action] -= output_step;
}

// With skips, the layers a child has beyond its parents start silent (all zero), so it begins as its parents' brain
// with nothing added; without, they start passing their input on, as Brain::inherit makes them.
void quiet_new_layers(Brain& brain, int parents_depth) {
    if (!SKIPS) return;
    for (int index = std::max(1, parents_depth); index < brain.depth(); ++index) {
        Layer& layer = brain.layers[static_cast<std::size_t>(index)];
        std::fill(layer.weights.begin(), layer.weights.end(), 0.0);
        std::fill(layer.biases.begin(), layer.biases.end(), 0.0);
    }
}

void teach(Brain& brain, const Teacher& t, PyRandom& rng, int lessons, double rate) {
    for (int n = 0; n < lessons; ++n) {
        const Senses s = moment(rng);
        const int a = static_cast<int>(rng.uniform(0, ACTIONS)) % ACTIONS;
        learn_of(brain, s, a, t.value(s, a), rate);
    }
}

double r_squared(const Brain& brain, const Teacher& t, const std::vector<Senses>& tests) {
    double err = 0.0, sum = 0.0, sq = 0.0;
    long long n = 0;
    for (const Senses& s : tests) {
        const Values v = values_of(brain, s);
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
    SKIP_MUTATION = 0.0;  // the bench sets skips itself (--skips), none flipped at birth
    SKIP_START = 1.0;     // and starts them full size unless --skip-start says otherwise
    double tangle = 1.0;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string arg = argv[i];
        if (arg == "--seeds") seeds = std::atoi(argv[i + 1]);
        else if (arg == "--life") life = std::atoi(argv[i + 1]);  // lessons each parent is taught before breeding
        else if (arg == "--tangle") tangle = std::atof(argv[i + 1]);
        else if (arg == "--rate") LEARNING_RATE = std::atof(argv[i + 1]);
        else if (arg == "--child") child = std::atoi(argv[i + 1]);
        else if (arg == "--skip-start") SKIP_START = std::atof(argv[i + 1]);
        else if (arg == "--skips") SKIPS = std::atoi(argv[i + 1]) != 0;  // 1: hidden layers after the first skip  // lessons in the dullest's infancy
    }
    std::printf("brain size bench: seeds %d, parents' life %d lessons, tangle %.2f, LEARNING_RATE %.4f\n", seeds, life, tangle, LEARNING_RATE);
    std::printf("infancy %d lessons at the dullest, BRAIN_CHILDHOOD %.2f, CHILD_PLASTICITY %.2f\n", child, BRAIN_CHILDHOOD, CHILD_PLASTICITY);
    std::printf("skip connections: %s\n", SKIPS ? "on" : "off");
    std::printf("skipping layers start at %.2f of their size\n", SKIP_START);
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
                    start_small(brain);
                } else {
                    const int pd = kind == "grown" ? 1 : depth, pw = kind == "grown" ? BASE_WIDTH : width;
                    const double pr = kind == "grown" ? rate_for(1) : rate;
                    Brain mother = Brain::random(rng, pd, pw), father = Brain::random(rng, pd, pw);
                    start_small(mother);
                    start_small(father);
                    teach(mother, t, rng, life, pr);
                    teach(father, t, rng, life, pr);
                    brain = Brain::inherit(mother, father, rng, depth, width);
                    quiet_new_layers(brain, pd);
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
