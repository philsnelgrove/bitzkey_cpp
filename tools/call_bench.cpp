#include <array>
// Call bench: can two real Bitzkey brains, learning by the world's own rule, settle on a code of calls?
//
// A toy signalling game, touching no world. Each trial one brain (the speaker) senses a hidden fact, one of K, among
// background noise in every other sense, and chooses silence or one of the five calls by choice_odds, as in the world.
// The other (the listener) senses its own noise and the call heard (the real heard-call sense), and chooses one of K
// actions; it gains REWARD when its action fits the fact. Both learn with Brain::learn at the world's learning rate.
//
// How the speaker learns its call (--mode):
//   empathy  as the world now: its own reward (0 here) + empathy x the listener's surprise (target - chosen value);
//            with --silence, a call also teaches silence its own reward (the SILENCE_LESSON's counterfactual)
//   shared   the listener's whole reward, as if the speaker gained what the listener did (kin, the best case)
//
// It reports, per seed, the trials until the listener's action carries --needed (default a quarter) of the fact's
// information in a window (at temperature 0.5 and reward 1 even a perfect code gives only 0.47 bits of 1), and
// the information in calls and in actions at the end, in bits.
#include "core/Brain.hpp"
#include "core/PyRandom.hpp"
#include "core/Simulation.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace bitzkey;

namespace {

struct Options {
    int first_seed = 1;  // --first-seed: run seeds from this one (one seed per process, in parallel)
    int facts = 2, seeds = 10, trials = 200000, window = 2000;
    double needed = 0.25, reward = 1.0, noise = 1.0, empathy = 0.5, temperature = 0.5, intellect = 0.5;
    int population = 2;  // brains; each trial a speaker and a different listener drawn at random (2 with --swap: a pair)
    double relevance = 1.0;  // share of moments with news that matters to the listener
    int life = 0;      // calls made and heard before a brain dies, replaced by a child of two others (Brain::inherit); 0 never
    double copy = 0.0;   // chance the listener also learns to make the call it heard where the speaker made it
    double joint = 0.0;  // joint attention: chance the listener sees a caller's focus (what it saw) and learns to make its sound there
    bool joint_blind = false;
    double listen_gain = 1.0;  // heard sounds' loudness among the listener's senses, times this
    double listen_rate = 1.0;  // the listener's foresight learns this much faster on turns it heard a call  // the control: it copies the sound where it is itself, not seeing the caller's focus
    std::string copy_value = "learnt";  // the copied call valued as the speaker's brain values it ("learnt") or 0 ("zero")
    std::string mode = "empathy";
    bool silence = true, swap = true, deaf = false;  // deaf: the control, listeners never hear
    // Foresight of the outside: the listener's foresight outputs also learn what it will itself sense next (the fact's
    // sense, 1 or 0), at this share of FORESIGHT_LEARNING's rate; no reward in it, a lesson every time it hears.
    double predict = 0.0;
    // Drive to be heeded: the speaker's call is taught this much x how far its call moved the listener's odds (KL of
    // its odds against their mean over every call it might have made, silence too). No meaning picked.
    double influence = 0.0;
    // Several voices: the listener hears this many speakers at once (each a different brain, at a random loudness),
    // each sound as its loudest maker made it, as in the world; each speaker sees the news only with chance --seen.
    int voices = 1;
    bool apart = false;  // each voice (up to 3) heard on its own senses (the utterance senses, one place each), not merged
    double cost = 0.0;
    // Speak as you'd understand: a call's lesson also gains this much x how well the speaker's OWN foresight, hearing
    // that call, foresees what it senses now (the fact's sense, there or not), beyond the mean over all it might say.
    double obverter = 0.0;
    // --heeded: a calling voice learns this times how much nearer the real listener's foresight came to the truth with
    // the calls it heard than with none (negative when they misled); no meaning rewarded, only being understood.
    double heeded = 0.0;
    bool against_silence = false;  // --obverter-base silence: the call against silence alone, not the mean of all it might say   // taken from a call's lesson (silence free), so those with nothing to say may learn to keep quiet
    double seen = 1.0;
    // --tilt: ritualisation. Seeing a fact tilts the value of one sound by this much, involuntarily (the body's cue):
    // which sound goes with which fact is drawn at random for the species each run, inherited from a parent, and
    // drifts to a random sound with chance --tilt-drift at each birth. No reward; only a bias in what comes out.
    double tilt = 0.0, tilt_drift = 0.01;
    double call_temperature = -1;  // calls picked at this temperature (the world's CALL_TEMPERATURE); -1: as actions
    // Naming, the urge to tell: --itch raises the value of every sound alike (any call over silence) for a voice that
    // holds news its listener lacks; no sound is favoured. --relief: a voice that saw and called is relieved by this
    // much when its listener turns to the thing (its action fits the fact); no sound rewarded, only being understood.
    double itch = 0.0, relief = 0.0;
    // --outside 1: facts are the outside things (OUTSIDE_SENSES, foreseen by the OUTSIDE outputs), up to 21 of them,
    // instead of the 4 inner ones. --itch-by see|surprise: the itch lifts by --itch when the voice sees the fact, or by
    // --itch x its own surprise (the most any fact's sense differs from what it would expect not seeing). --judge
    // mean|target|surprise: a call's speak-as-heard fit over all facts alike, the seen fact alone (a referent given), or
    // each fact weighted by the voice's own surprise at it.
    bool outside = false;
    std::string itch_by = "see", judge = "mean";
    double skew = 0.0;  // --skew s: fact k drawn with weight 1/(k+1)^s (a few common, many rare); 0 all alike
    int sounds = 1;     // --sounds 2: a call may run to a second sound (stop or one of five), as in the world
    // --echo e: speak as heard. A listener remembers the last call it heard before a thing came to it (the fact, when
    // there was news); when that thing next surprises it, the remembered sounds are lifted by e (a habit, not a lesson;
    // not inherited). --echo-blind 1, the control: the call is remembered against a thing drawn at random.
    double echo = 0.0;
    int busy = 0;  // --busy n: other lessons per brain per trial (see busy_lessons)
    double lexicon = 0.0, lexicon_keep = 0.98, lexicon_inherit = 0.5;  // --lexicon, --lexicon-keep, --lexicon-inherit
    int vocab = 0;  // --vocab n: words a hearer keeps (see read_word)
    double prime = 1.0;  // --prime p: the meant thing's sense raised to p x sureness
    double prime_heard = 0.0;  // --prime-heard n: primes only once the word's (fading) tally reaches n
    double prime_share = 0.0;  // --prime-share s: ...and its usual meaning holds at least this share
    bool vocab_blind = false;
    bool lexicon_blind = false;
    double habituate = 0.0, habit_rate = 0.3;  // --habituate h, --habit-rate r (see habituate)
    double focus = 1.0;  // --focus d: things out of focus sensed x d (1: off)
    std::string focus_by = "surprise";  // --focus-by surprise|random
    bool focus_sense = false;  // --focus-sense 1: also sense how surprised it is by the thing in focus
    double crowd_max = 1.0;   // --crowd-max m: things in view no closer than m (the news alone at 1)
    double crowd_keep = 0.0;  // --crowd-keep r: surroundings per brain, redrawn with chance r a trial (0: fresh each time)
    double crowd = 0.0;  // --crowd c: every brain senses each thing in view with chance c, at a random closeness (the news at 1)
    bool echo_blind = false, echo_even = false, echo_odds = false;
    // --cue-desire d: sounds as cues of desire, no meaning given. Each listener keeps its own fading tally (--lexicon-keep)
    // of which fact paid it (its action fitted the fact and it gained) just after it heard each first sound. Hearing that
    // sound again, it wants the fact the sound most often came before: an urge toward that action of d x how sure the
    // tally is, and reaching it (the fact was there) a joy of as much. --cue-blind 1, the control: tallied against a fact
    // at random.
    double cue_desire = 0.0;
    bool cue_blind = false;
    // --listener-sees s: chance a listener ever comes to see what a call was about, so its foresight learns it (1: always,
    // as before). --look l: "what was that?": hearing a call, a listener goes to look with chance l, and sees.
    double listener_sees = 1.0, look = 0.0;
};

constexpr int FACT_SENSES[] = {SenseThreatCloseness, SenseCarrionCloseness, SenseHerdSuccess, SenseHerdFailure};
bool g_outside = false;
int fact_sense(int k) { return g_outside ? OUTSIDE_SENSES[static_cast<std::size_t>(k)] : FACT_SENSES[k]; }
int fact_output(int k) { return g_outside ? OUTSIDE + k : FORESIGHT + k; }

double mutual_information(const std::vector<std::vector<int>>& counts) {
    double total = 0;
    std::vector<double> rows(counts.size(), 0), cols(counts[0].size(), 0);
    for (std::size_t r = 0; r < counts.size(); ++r)
        for (std::size_t c = 0; c < counts[r].size(); ++c) {
            rows[r] += counts[r][c];
            cols[c] += counts[r][c];
            total += counts[r][c];
        }
    double bits = 0;
    for (std::size_t r = 0; r < counts.size(); ++r)
        for (std::size_t c = 0; c < counts[r].size(); ++c)
            if (counts[r][c] > 0) bits += counts[r][c] / total * std::log2(counts[r][c] * total / (rows[r] * cols[c]));
    return bits;
}

int pick(const Values& values, const std::vector<int>& options, PyRandom& rng, double temperature = -1) {
    double roll = rng.random();
    int chosen = options.back();
    for (const auto& [option, chance] : temperature > 0 ? choice_odds(values, options, temperature) : choice_odds(values, options)) {
        roll -= chance;
        chosen = option;
        if (roll < 0) break;
    }
    return chosen;
}

struct Result {
    long converged = -1;
    double call_bits = 0, action_bits = 0, accuracy = 0, foresaw = 0, foresaw_seer = 0, foresaw_other = 0, blind_calls = 0, right_seer = 0, best_seer = 0, calling = 0;  // calling: share of chances to call taken  // right_seer: the listener's action right when a seer called; best_seer: its best action (highest value) right then  // foresaw split by whether a seer called; blind_calls: share of calls made by those who saw nothing  // foresaw: the listener's foresight tops at the true fact
};

Result run(const Options& o, std::uint64_t seed) {
    PyRandom rng(seed);
    std::vector<Brain> brains;
    for (int each = 0; each < std::max(2, o.population); ++each) brains.push_back(Brain::random(rng));
    std::vector<int> lived(brains.size(), 0);
    // per brain, per fact: the call last heard before it (first sound, second or -1); -1 none
    std::vector<std::vector<std::pair<int, int>>> heard_for(brains.size(), std::vector<std::pair<int, int>>(static_cast<std::size_t>(o.facts), {-1, -1}));
    // --lexicon x: per brain, per fact, a slowly fading tally of the sounds (first, then second place: stop or one of
    // five) heard just before that fact came to it, and of its own calls about it that its listener understood. Seeing
    // the fact, each sound is readier by x times its share of the tally. Fading by --lexicon-keep a tally; a newborn
    // starts with --lexicon-inherit of a parent's. --lexicon-blind 1, the control: tallied against a fact at random.
    constexpr int SECOND_CHOICES = CALL_COUNT + 1;
    struct Words { std::array<double, CALL_COUNT> first{}; std::array<double, SECOND_CHOICES> second{}; };
    std::vector<std::vector<Words>> lexicon(brains.size(), std::vector<Words>(static_cast<std::size_t>(o.facts)));
    // --vocab n: the hearer's words. Each brain keeps up to n words (a whole call: first sound and second, or stop), each
    // with a fading tally (--lexicon-keep) of which fact came after it heard it; full, it forgets its least-held word.
    // Hearing a word it knows, it senses how sure it is of what the word meant (one sense), and, by --prime, the meant
    // thing's sense is raised to that sureness: it looks for it. --vocab-blind 1: tallied against a fact at random.
    struct Word { int id = -1; std::vector<double> tally; };
    std::vector<std::vector<Word>> vocab(brains.size());
    const auto word_id = [](int call, int second) { return (call - FirstCall) * (CALL_COUNT + 1) + (second + 1); };
    const auto learn_word = [&](int who, int id, int about) {
        auto& words = vocab[static_cast<std::size_t>(who)];
        Word* w = nullptr;
        for (Word& each : words) if (each.id == id) w = &each;
        if (!w) {
            if (static_cast<int>(words.size()) >= o.vocab) {  // full: the least-held word forgotten
                std::size_t least = 0;
                double least_sum = 1e300;
                for (std::size_t i = 0; i < words.size(); ++i) {
                    double s = 0;
                    for (double t : words[i].tally) s += t;
                    if (s < least_sum) { least_sum = s; least = i; }
                }
                words.erase(words.begin() + static_cast<long>(least));
            }
            words.push_back({id, std::vector<double>(static_cast<std::size_t>(o.facts), 0.0)});
            w = &words.back();
        }
        for (double& t : w->tally) t *= o.lexicon_keep;
        w->tally[static_cast<std::size_t>(about)] += 1.0;
    };
    const auto read_word = [&](Senses& senses, int who, int id) {  // hearing a word: what it usually meant
        for (const Word& w : vocab[static_cast<std::size_t>(who)]) {
            if (w.id != id) continue;
            double total = 0, top = 0;
            int meant = 0;
            for (int k = 0; k < o.facts; ++k) {
                total += w.tally[static_cast<std::size_t>(k)];
                if (w.tally[static_cast<std::size_t>(k)] > top) { top = w.tally[static_cast<std::size_t>(k)]; meant = k; }
            }
            if (total <= 0) return;
            const double sure = top / total * std::min(1.0, total / 5.0);
            senses[static_cast<std::size_t>(fact_sense(OUTSIDE_SEEN - 2))] = sure;  // a slot no fact uses
            double& seen = senses[static_cast<std::size_t>(fact_sense(meant))];
            if (total >= o.prime_heard && top / total >= o.prime_share)  // primed only once the word is settled
                seen = std::max(seen, o.prime * sure);
            return;
        }
    };
    const auto tally = [&](int who, int about, int call, int second) {
        Words& w = lexicon[static_cast<std::size_t>(who)][static_cast<std::size_t>(about)];
        for (double& t : w.first) t *= o.lexicon_keep;
        for (double& t : w.second) t *= o.lexicon_keep;
        w.first[static_cast<std::size_t>(call - FirstCall)] += 1.0;
        w.second[static_cast<std::size_t>(second + 1)] += 1.0;
    };
    std::vector<std::array<int, 4>> cue(brains.size());  // per brain: the sound each fact tilts it towards
    {
        std::array<int, 4> species{};
        for (int& c : species) c = FirstCall + static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(CALL_OPTIONS - FirstCall)));
        for (auto& c : cue) c = species;
    }
    std::vector<std::vector<std::vector<double>>> cue_tally(brains.size(),
        std::vector<std::vector<double>>(CALL_COUNT, std::vector<double>(static_cast<std::size_t>(o.facts), 0.0)));
    long looks = 0;
    const auto age = [&](int who) {  // one more call made or heard; at the end of its life, a child takes its place
        if (o.life <= 0 || ++lived[static_cast<std::size_t>(who)] < o.life) return;
        const int count = static_cast<int>(brains.size());
        int first = static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(count - 1)));
        if (first >= who) ++first;
        int second = first;  // with only two brains, the other alone
        while (count >= 3 && (second == first || second == who)) second = static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(count)));
        brains[static_cast<std::size_t>(who)] = Brain::inherit(brains[static_cast<std::size_t>(first)], brains[static_cast<std::size_t>(second)], rng);
        lived[static_cast<std::size_t>(who)] = 0;
        for (auto& h : heard_for[static_cast<std::size_t>(who)]) h = {-1, -1};
        vocab[static_cast<std::size_t>(who)] = vocab[static_cast<std::size_t>(first)];  // a parent's words, held half as firmly
        for (auto& w : vocab[static_cast<std::size_t>(who)])
            for (double& t : w.tally) t *= o.lexicon_inherit;
        for (std::size_t k = 0; k < lexicon[static_cast<std::size_t>(who)].size(); ++k) {  // taught some of a parent's words
            Words& child = lexicon[static_cast<std::size_t>(who)][k];
            const Words& parent = lexicon[static_cast<std::size_t>(first)][k];
            for (std::size_t s = 0; s < child.first.size(); ++s) child.first[s] = o.lexicon_inherit * parent.first[s];
            for (std::size_t s = 0; s < child.second.size(); ++s) child.second[s] = o.lexicon_inherit * parent.second[s];
        }
        for (auto& row : cue_tally[static_cast<std::size_t>(who)]) std::fill(row.begin(), row.end(), 0.0);  // its own life's cues
        cue[static_cast<std::size_t>(who)] = cue[static_cast<std::size_t>(first)];
        for (int& c : cue[static_cast<std::size_t>(who)])
            if (o.tilt > 0 && rng.random() < o.tilt_drift) c = FirstCall + static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(CALL_OPTIONS - FirstCall)));
    };
    const double rate = LEARNING_RATE * (LEARNING_FLOOR + o.intellect * (1 + LEARNING_BOOST * o.intellect));
    std::vector<int> calls{call_output(Silent)};
    for (int call = FirstCall; call < CALL_OPTIONS; ++call) calls.push_back(call_output(call));
    std::vector<int> actions;
    for (int action = 0; action < o.facts; ++action) actions.push_back(action);
    const double needed = o.needed * std::log2(static_cast<double>(o.facts));
    const std::size_t call_symbols = o.sounds >= 2 ? 1 + CALL_COUNT * SOUND_CHOICES : calls.size();  // silence, then each call
    std::vector<std::vector<int>> said(o.facts, std::vector<int>(call_symbols, 0)), done(o.facts, std::vector<int>(o.facts, 0));
    std::vector<double> fact_weights(static_cast<std::size_t>(o.facts), 1.0);
    double weight_sum = 0.0;
    for (int k = 0; k < o.facts; ++k) weight_sum += fact_weights[static_cast<std::size_t>(k)] = 1.0 / std::pow(k + 1.0, o.skew);
    const auto draw_fact = [&] {
        if (o.skew <= 0) return static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(o.facts)));
        double roll = rng.random() * weight_sum;
        for (int k = 0; k < o.facts; ++k) if ((roll -= fact_weights[static_cast<std::size_t>(k)]) < 0) return k;
        return o.facts - 1;
    };
    int right = 0, in_window = 0, foreseen = 0, seer_heard = 0, seer_foreseen = 0, seer_right = 0, seer_best = 0;
    long calls_made = 0, calls_blind = 0, chances = 0;
    Result result;
    const auto noisy = [&] {
        Senses senses{};
        for (double& sense : senses) sense = o.noise * rng.random();
        for (int k = 0; k < (g_outside ? OUTSIDE_SEEN : 4); ++k)  // --crowd c: each thing in view (at some distance) with chance c
            senses[static_cast<std::size_t>(fact_sense(k))] = o.crowd > 0 && k < o.facts && rng.random() < o.crowd ? o.crowd_max * rng.random() : 0;
        for (int call = FirstCall; call < CALL_OPTIONS; ++call)
            for (int heard = 0; heard < HEARD_SENSES; ++heard) senses[static_cast<std::size_t>(heard_sense(call, heard))] = 0;
        if (o.sounds >= 2)
            for (int place = 0; place < MAX_SOUNDS; ++place)
                for (int c = 0; c < CALL_COUNT; ++c) senses[static_cast<std::size_t>(utterance_sense(place, c))] = 0;
        return senses;
    };
    // --busy n: n lessons a turn on the world's other action outputs (past the bench's own), each a fixed task of the
    // senses (a random weighting of them, the same all run), so calling shares the brain with a life, as in the world.
    std::vector<std::vector<double>> busy_task;
    if (o.busy > 0) {
        PyRandom task_rng(seed ^ 0x42555359ULL);
        busy_task.assign(ACTION_COUNT, std::vector<double>(Senses{}.size(), 0.0));
        for (auto& row : busy_task)
            for (double& w : row) w = 2.0 * task_rng.random() - 1.0;
    }
    const auto busy_lessons = [&](Brain& brain) {
        for (int n = 0; n < o.busy; ++n) {
            const Senses s = noisy();
            const int out = o.facts + static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(ACTION_COUNT - o.facts)));
            double sum = 0;
            for (std::size_t i = 0; i < s.size(); ++i) sum += busy_task[static_cast<std::size_t>(out)][i] * s[i];
            brain.learn(s, out, std::tanh(sum / std::sqrt(static_cast<double>(s.size())) * 3.0), rate);
        }
    };
    // --crowd-keep r: each brain's surroundings (the things in view, by --crowd) last, changing with chance r a trial,
    // so the background is foreseeable and only the news is new, as in the world.
    std::vector<std::vector<double>> background(brains.size(), std::vector<double>(static_cast<std::size_t>(o.facts), 0.0));
    std::vector<bool> drawn(brains.size(), false);
    const auto surround = [&](Senses& senses, int who) {
        if (o.crowd_keep <= 0) return;
        auto& bg = background[static_cast<std::size_t>(who)];
        if (!drawn[static_cast<std::size_t>(who)] || rng.random() < o.crowd_keep) {
            for (double& level : bg) level = rng.random() < o.crowd ? o.crowd_max * rng.random() : 0.0;
            drawn[static_cast<std::size_t>(who)] = true;
        }
        for (int k = 0; k < o.facts; ++k) senses[static_cast<std::size_t>(fact_sense(k))] = bg[static_cast<std::size_t>(k)];
    };
    // --focus d: one thing at a time. Each brain holds one thing in focus and senses every other thing x d. --focus-by
    // surprise: the thing it is most surprised by (its foresight of it, not seeing, against what is), as attention caught;
    // random: any thing in view, the control.
    const auto focus_on = [&](Senses& senses, Brain& brain, bool sees, int fact) {
        if (o.focus >= 1.0) return;
        int held = -1;
        if (o.focus_by == "surprise") {
            Senses unseen = senses;
            for (int k = 0; k < o.facts; ++k) unseen[static_cast<std::size_t>(fact_sense(k))] = 0.0;
            const Values expected = brain.values(unseen);
            double most = -1.0;
            for (int k = 0; k < o.facts; ++k) {
                const double s = std::abs((sees && k == fact ? 1.0 : 0.0) - expected[fact_output(k)]);
                if (s > most) { most = s; held = k; }
            }
        } else {
            std::vector<int> in_view;
            for (int k = 0; k < o.facts; ++k) if (senses[static_cast<std::size_t>(fact_sense(k))] > 0) in_view.push_back(k);
            if (!in_view.empty()) held = in_view[static_cast<std::size_t>(rng.randbelow(in_view.size()))];
        }
        if (o.focus_sense && held >= 0) {  // --focus-sense 1: one sense, how surprised it is by the thing in focus
            Senses unseen = senses;
            for (int k = 0; k < o.facts; ++k) unseen[static_cast<std::size_t>(fact_sense(k))] = 0.0;
            const double s = std::abs((sees && held == fact ? 1.0 : 0.0) - brain.values(unseen)[fact_output(held)]);
            senses[static_cast<std::size_t>(fact_sense(OUTSIDE_SEEN - 1))] = std::clamp(s, 0.0, 1.0);  // a slot no fact uses
        }
        for (int k = 0; k < o.facts; ++k)
            if (k != held) senses[static_cast<std::size_t>(fact_sense(k))] *= o.focus;
    };
    // --habituate h: getting used to things. Each brain keeps, per thing, a running mean of how near it has sensed it
    // (at --habit-rate a sensing); it senses each thing by how far it now stands above that mean, weighed h against
    // the plain level. What lingers fades; what is new stands out. No meaning given.
    std::vector<std::vector<double>> used_to(brains.size(), std::vector<double>(static_cast<std::size_t>(o.facts), 0.0));
    const auto habituate = [&](Senses& senses, int who) {
        if (o.habituate <= 0) return;
        auto& mean = used_to[static_cast<std::size_t>(who)];
        for (int k = 0; k < o.facts; ++k) {
            double& level = senses[static_cast<std::size_t>(fact_sense(k))];
            double& m = mean[static_cast<std::size_t>(k)];
            const double fresh = std::max(0.0, level - m);
            m += o.habit_rate * (level - m);
            level = (1.0 - o.habituate) * level + o.habituate * fresh;
        }
    };
    const auto close_window = [&](long trial) {  // a window full: measure, and say whether the code has held a while
        if (++in_window == o.window) {
            if (std::getenv("BENCH_TABLES")) {
                for (int f = 0; f < o.facts; ++f) { std::printf("    fact %d calls", f); for (int c : said[f]) std::printf(" %d", c); std::printf(" | actions"); for (int c : done[f]) std::printf(" %d", c); std::printf("\n"); }
            }
            result.call_bits = mutual_information(said);
            result.action_bits = mutual_information(done);
            result.accuracy = right / static_cast<double>(in_window);
            result.foresaw = foreseen / static_cast<double>(in_window);
            result.foresaw_seer = seer_heard ? seer_foreseen / static_cast<double>(seer_heard) : 0.0;
            result.foresaw_other = in_window > seer_heard ? (foreseen - seer_foreseen) / static_cast<double>(in_window - seer_heard) : 0.0;
            result.right_seer = seer_heard ? seer_right / static_cast<double>(seer_heard) : 0.0;
            result.best_seer = seer_heard ? seer_best / static_cast<double>(seer_heard) : 0.0;
            result.blind_calls = calls_made ? calls_blind / static_cast<double>(calls_made) : 0.0;
            result.calling = chances ? calls_made / static_cast<double>(chances) : 0.0;
            if (result.converged < 0 && result.action_bits >= needed) result.converged = trial;
            for (auto& row : said) std::fill(row.begin(), row.end(), 0);
            for (auto& row : done) std::fill(row.begin(), row.end(), 0);
            right = in_window = foreseen = seer_heard = seer_foreseen = seer_right = seer_best = 0;
            calls_made = calls_blind = chances = 0;
            if (result.converged >= 0 && trial >= result.converged + 5L * o.window) return true;  // held a while: enough
        }
        return false;
    };
    // A call as heard: its first sound, and with --sounds 2 the second too, on the world's utterance senses.
    const auto hear_call = [&](Senses& senses, int sound, int second, double loudness) {
        if (sound < FirstCall) return;
        loudness *= o.listen_gain;  // a listener attending to the speaker: heard sounds weigh more among its senses
        if (o.sounds >= 2) {
            senses[static_cast<std::size_t>(heard_sense(sound, 0))] = std::max(senses[static_cast<std::size_t>(heard_sense(sound, 0))], loudness);
            senses[static_cast<std::size_t>(utterance_sense(0, sound - FirstCall))] = loudness;
            if (second >= 0) {
                senses[static_cast<std::size_t>(heard_sense(FirstCall + second, 0))] = std::max(senses[static_cast<std::size_t>(heard_sense(FirstCall + second, 0))], loudness);
                senses[static_cast<std::size_t>(utterance_sense(1, second))] = loudness;
            }
        } else if (o.apart) senses[static_cast<std::size_t>(utterance_sense(0, sound - FirstCall))] = loudness;
        else senses[static_cast<std::size_t>(heard_sense(sound, 0))] = std::max(senses[static_cast<std::size_t>(heard_sense(sound, 0))], loudness);
    };
    const auto understood = [&](Brain& self, int out, bool saw, int fact, const std::vector<double>* weights = nullptr, int second = -1) {
        std::vector<double> fit;
        int mine = 0;
        std::vector<std::pair<int, int>> heard_as;  // silence and each sound alone, then its own of two sounds
        for (const int option : calls) heard_as.emplace_back(option - ACTION_COUNT, -1);
        if (second >= 0) heard_as.emplace_back(out - ACTION_COUNT, second);
        for (std::size_t at = 0; at < heard_as.size(); ++at) {
            const auto [sound, then] = heard_as[at];
            const int option = sound < FirstCall ? call_output(Silent) : call_output(sound);
            Senses hear = noisy();
            hear_call(hear, sound, then, 1.0);
            const Values v = self.values(hear);
            double error = 0;
            double total = 0;
            for (int k = 0; k < o.facts; ++k) {
                const double w = weights ? (*weights)[static_cast<std::size_t>(k)] : 1.0;
                error += w * std::abs(v[fact_output(k)] - (saw && k == fact ? 1.0 : 0.0));
                total += w;
            }
            if (total > 0) error /= total;
            if (option == out && (then >= 0 || second < 0)) mine = static_cast<int>(fit.size());
            fit.push_back(-error);
        }
        double mean = 0;  // over silence and each sound alone, as the world's
        for (std::size_t at = 0; at < calls.size(); ++at) mean += fit[at] / static_cast<double>(calls.size());
        if (o.against_silence) mean = fit[0];  // silence is the first option
        return fit[static_cast<std::size_t>(mine)] - mean;
    };
    for (long trial = 1; trial <= o.trials; ++trial) {
        if (o.voices > 1 || o.seen < 1) {  // several voices, not all of whom saw it
            const int listening = static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(o.population)));
            std::vector<int> voices;
            while (static_cast<int>(voices.size()) < o.voices) {
                const int who = static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(o.population)));
                if (who != listening && std::find(voices.begin(), voices.end(), who) == voices.end()) voices.push_back(who);
            }
            const int fact = draw_fact();
            const bool news = o.relevance >= 1 || rng.random() < o.relevance;
            Senses heard = noisy();
            surround(heard, listening);
            habituate(heard, listening);
            focus_on(heard, brains[static_cast<std::size_t>(listening)], false, fact);
            std::vector<int> seconds;  // per voice, its second sound (0..4), -1 none
            std::vector<Senses> spokens;
            std::vector<std::vector<double>> weights_of;  // per voice, how its speak-as-heard fit weighs each fact
            std::vector<int> outs;
            std::vector<double> feels;  // per voice, how it valued the call it made
            std::vector<bool> saw;
            for (const int who : voices) {
                Senses spoken = noisy();
                surround(spoken, who);
                const bool sees = news && (o.seen >= 1 || rng.random() < o.seen);
                if (sees) spoken[static_cast<std::size_t>(fact_sense(fact))] = 1.0;
                habituate(spoken, who);
                focus_on(spoken, brains[static_cast<std::size_t>(who)], sees, fact);
                Values felt = brains[static_cast<std::size_t>(who)].values(spoken);
                // Its own surprise at each fact: how far what it senses is from what it would expect, not seeing.
                std::vector<double> surprise(static_cast<std::size_t>(o.facts), 0.0);
                if (o.itch_by == "surprise" || o.judge == "surprise") {
                    Senses unseen = spoken;
                    for (int k = 0; k < o.facts; ++k) unseen[static_cast<std::size_t>(fact_sense(k))] = 0.0;
                    const Values expected = brains[static_cast<std::size_t>(who)].values(unseen);
                    for (int k = 0; k < o.facts; ++k)
                        surprise[static_cast<std::size_t>(k)] = std::clamp(std::abs((sees && k == fact ? 1.0 : 0.0) - expected[fact_output(k)]), 0.0, 1.0);
                }
                double lift = 0.0;
                if (o.itch_by == "surprise") lift = o.itch * *std::max_element(surprise.begin(), surprise.end());
                else if (sees) lift = o.itch;
                if (lift > 0)
                    for (int c = FirstCall; c < CALL_OPTIONS; ++c) felt[static_cast<std::size_t>(call_output(c))] += lift;
                if (o.judge == "target") {  // the seen fact alone, when it saw one
                    std::fill(surprise.begin(), surprise.end(), sees ? 0.0 : 1.0);
                    if (sees) surprise[static_cast<std::size_t>(fact)] = 1.0;
                } else if (o.judge == "mean") {
                    std::fill(surprise.begin(), surprise.end(), 1.0);
                } else {
                    for (double& s : surprise) s += 1e-3;  // none wholly out
                }
                weights_of.push_back(surprise);
                const Values plain = felt;  // before any echo: --echo-odds keeps the odds of calling, and of stopping, as these give
                bool echoed = false;
                if (sees && o.lexicon > 0) {  // its words for this thing, by their share of its tally
                    const Words& w = lexicon[static_cast<std::size_t>(who)][static_cast<std::size_t>(fact)];
                    double total = 0.0, total2 = 0.0;
                    for (double t : w.first) total += t;
                    for (double t : w.second) total2 += t;
                    if (total > 0)
                        for (int c = FirstCall; c < CALL_OPTIONS; ++c)
                            felt[static_cast<std::size_t>(call_output(c))] += o.lexicon * w.first[static_cast<std::size_t>(c - FirstCall)] / total;
                    if (o.sounds >= 2 && total2 > 0)
                        for (int s = -1; s < CALL_COUNT; ++s)
                            felt[static_cast<std::size_t>(sound_output(1, s))] += o.lexicon * w.second[static_cast<std::size_t>(s + 1)] / total2;
                }
                if (sees && o.echo > 0) {  // speak as heard: the sounds last heard before this thing come readier
                    const auto [first, then] = heard_for[static_cast<std::size_t>(who)][static_cast<std::size_t>(fact)];
                    if (first >= FirstCall) {
                        echoed = true;
                        // --echo-even 1: the others among its kind lowered by as much in all, so it picks which sound, not
                        // whether to call (silence and the sum of the sounds untouched)
                        const double others = o.echo_even ? o.echo / (CALL_OPTIONS - FirstCall - 1) : 0.0;
                        for (int c = FirstCall; c < CALL_OPTIONS; ++c)
                            felt[static_cast<std::size_t>(call_output(c))] += c == first ? o.echo : -others;
                        if (o.sounds >= 2) {
                            const double rest = o.echo_even ? o.echo / CALL_COUNT : 0.0;  // stop and the five, less its own
                            for (int s = -1; s < CALL_COUNT; ++s)
                                felt[static_cast<std::size_t>(sound_output(1, s))] += s == then ? o.echo : -rest;
                        }
                    }
                }
                if (sees && o.tilt > 0) felt[static_cast<std::size_t>(call_output(cue[static_cast<std::size_t>(who)][static_cast<std::size_t>(fact)]))] += o.tilt;
                // --echo-odds 1: whether to call, and whether to stop after one sound, by the values without the echo; which
                // sound, by the values with it. The echo picks which sound, never whether.
                const bool by_odds = o.echo_odds && echoed;
                const auto chance_of = [&](const Values& v, const std::vector<int>& options, int option) {
                    for (const auto& [o2, c] : o.call_temperature > 0 ? choice_odds(v, options, o.call_temperature) : choice_odds(v, options))
                        if (o2 == option) return c;
                    return 0.0;
                };
                std::vector<int> sounds_only(calls.begin() + 1, calls.end());  // calls without silence (silence first)
                int out;
                if (by_odds) out = rng.random() < chance_of(plain, calls, call_output(Silent)) ? call_output(Silent) : pick(felt, sounds_only, rng, o.call_temperature);
                else out = pick(felt, calls, rng, o.call_temperature);
                const int call = out - ACTION_COUNT;
                const double loudness = o.voices == 1 ? 1.0 : 0.5 + 0.5 * rng.random();
                int second = -1;
                if (o.sounds >= 2 && call >= FirstCall) {  // it stops, or runs on to a second sound, by its brain
                    std::vector<int> places, go_on;
                    for (int s = -1; s < CALL_COUNT; ++s) places.push_back(sound_output(1, s));
                    go_on.assign(places.begin() + 1, places.end());
                    if (by_odds) second = rng.random() < chance_of(plain, places, sound_output(1, -1)) ? -1 : pick(felt, go_on, rng, o.call_temperature) - sound_output(1, 0);
                    else second = pick(felt, places, rng, o.call_temperature) - sound_output(1, 0);
                    if (second < 0) second = -1;
                }
                seconds.push_back(second);
                if (o.sounds >= 2) {
                    if (!o.deaf) hear_call(heard, call, second, loudness);
                } else if (call >= FirstCall && !o.deaf && o.apart) {
                    heard[static_cast<std::size_t>(utterance_sense(static_cast<int>(outs.size()), call - FirstCall))] = loudness;
                } else if (call >= FirstCall && !o.deaf) {
                    double& sense = heard[static_cast<std::size_t>(heard_sense(call, 0))];
                    sense = std::max(sense, loudness);
                }
                spokens.push_back(spoken);
                feels.push_back(felt[static_cast<std::size_t>(out)]);
                outs.push_back(out);
                saw.push_back(sees);
            }
            int heard_word = -1;  // the first calling voice's call, as a word
            for (std::size_t v = 0; v < voices.size() && !o.deaf; ++v)
                if (outs[v] - ACTION_COUNT >= FirstCall) { heard_word = word_id(outs[v] - ACTION_COUNT, seconds[v]); break; }
            if (o.vocab > 0 && heard_word >= 0) read_word(heard, listening, heard_word);
            Brain& listener = brains[static_cast<std::size_t>(listening)];
            const Values listened = listener.values(heard);
            int heard_first = -1;  // the first calling voice's first sound, 0..4
            for (std::size_t v = 0; v < voices.size() && !o.deaf; ++v)
                if (outs[v] - ACTION_COUNT >= FirstCall) { heard_first = outs[v] - ACTION_COUNT - FirstCall; break; }
            int wanted = -1;  // --cue-desire: the fact this sound has most often come before, for this listener
            double want = 0.0;
            if (o.cue_desire > 0 && heard_first >= 0) {
                const auto& row = cue_tally[static_cast<std::size_t>(listening)][static_cast<std::size_t>(heard_first)];
                double total = 0.0, top = 0.0;
                for (int k = 0; k < o.facts; ++k) {
                    total += row[static_cast<std::size_t>(k)];
                    if (row[static_cast<std::size_t>(k)] > top) { top = row[static_cast<std::size_t>(k)]; wanted = k; }
                }
                if (total > 0) want = o.cue_desire * top / total * std::min(1.0, total / 5.0);
                else wanted = -1;
            }
            double heed = 0.0;
            if (o.heeded > 0) {  // the listener's foresight with these calls, against with no call heard
                Senses quiet = heard;
                for (int call = FirstCall; call < CALL_OPTIONS; ++call)
                    for (int h = 0; h < HEARD_SENSES; ++h) quiet[static_cast<std::size_t>(heard_sense(call, h))] = 0;
                if (o.apart)
                    for (int v = 0; v < MAX_SOUNDS; ++v)
                        for (int c = 0; c < CALL_COUNT; ++c) quiet[static_cast<std::size_t>(utterance_sense(v, c))] = 0;
                const Values hushed = listener.values(quiet);
                for (int k = 0; k < o.facts; ++k) {
                    const double truth = news && k == fact ? 1.0 : 0.0;
                    heed += (std::abs(hushed[fact_output(k)] - truth) - std::abs(listened[fact_output(k)] - truth)) / o.facts;
                }
            }
            Values urged = listened;
            if (wanted >= 0) urged[static_cast<std::size_t>(wanted)] += want;  // the pull of wanting
            const int action = pick(urged, actions, rng);
            const double gained = news && action == fact ? o.reward : 0.0;
            const double joy = wanted >= 0 && action == wanted && gained > 0 ? want : 0.0;  // what it wanted, found
            listener.learn(heard, action, gained + joy, rate);
            if (o.cue_desire > 0 && heard_first >= 0 && gained > 0) {  // this sound came before something good
                auto& row = cue_tally[static_cast<std::size_t>(listening)][static_cast<std::size_t>(heard_first)];
                for (double& t : row) t *= o.lexicon_keep;
                const int about = o.cue_blind ? static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(o.facts))) : fact;
                row[static_cast<std::size_t>(about)] += 1.0;
            }
            bool any_call = false, seer_called = false;
            chances += static_cast<long>(voices.size());
            for (std::size_t v = 0; v < voices.size(); ++v) {
                if (outs[v] - ACTION_COUNT < FirstCall) continue;
                any_call = true;
                seer_called = seer_called || saw[v];
                ++calls_made;
                calls_blind += !saw[v];
            }
            const bool looked = any_call && o.look > 0 && rng.random() < o.look;  // "what was that?"
            if (looked) ++looks;
            if (o.predict > 0 && (looked || o.listener_sees >= 1 || rng.random() < o.listener_sees)) {
                for (int k = 0; k < o.facts; ++k)
                    listener.learn(heard, fact_output(k), news && k == fact ? 1.0 : 0.0, rate * FORESIGHT_LEARNING * o.predict * (any_call ? o.listen_rate : 1.0));
            }
            for (std::size_t v = 0; v < voices.size(); ++v) {  // each voice credited alike with what its listener made of it
                Brain& speaker = brains[static_cast<std::size_t>(voices[v])];
                double paid = outs[v] - ACTION_COUNT >= FirstCall ? o.cost : 0.0;
                if (o.obverter > 0) paid -= o.obverter * understood(speaker, outs[v], saw[v], fact, &weights_of[v], seconds[v]);
                if (o.heeded > 0 && outs[v] - ACTION_COUNT >= FirstCall) paid -= o.heeded * heed;
                if (o.relief > 0 && saw[v] && outs[v] - ACTION_COUNT >= FirstCall && action == fact) paid -= o.relief;
                if (o.mode == "shared") speaker.learn(spokens[v], outs[v], gained - paid, rate);
                else {
                    speaker.learn(spokens[v], outs[v], o.empathy * (gained - listened[action]) - paid, rate);
                    if (o.sounds >= 2 && outs[v] - ACTION_COUNT >= FirstCall)  // its second place, stop or sound, taught alike
                        speaker.learn(spokens[v], sound_output(1, seconds[v]), o.empathy * (gained - listened[action]) - paid, rate);
                    if (o.silence && outs[v] - ACTION_COUNT >= FirstCall) speaker.learn(spokens[v], call_output(Silent), 0.0, rate);
                }
            }
            // Joint attention: the listener follows a caller's gaze to what it saw, and learns to make its sound there (as the
            // caller valued it); blind, it copies the sound where it is itself. Judged above, before it learns.
            for (std::size_t v = 0; o.joint > 0 && !o.deaf && v < voices.size(); ++v) {
                if (outs[v] - ACTION_COUNT < FirstCall || !saw[v] || rng.random() >= o.joint) continue;
                Senses where = o.joint_blind ? noisy() : spokens[v];
                listener.learn(where, outs[v], feels[v], rate);
                if (o.sounds >= 2) listener.learn(where, sound_output(1, seconds[v]), feels[v], rate);
            }
            if (o.echo > 0 && news && !o.deaf)  // the listener remembers the first calling voice's call
                for (std::size_t v = 0; v < voices.size(); ++v) {
                    if (outs[v] - ACTION_COUNT < FirstCall) continue;
                    const int about = o.echo_blind ? static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(o.facts))) : fact;
                    heard_for[static_cast<std::size_t>(listening)][static_cast<std::size_t>(about)] = {outs[v] - ACTION_COUNT, seconds[v]};
                    break;
                }
            if (o.vocab > 0 && news && heard_word >= 0)  // the word heard, against what then came
                learn_word(listening, heard_word, o.vocab_blind ? static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(o.facts))) : fact);
            if (o.lexicon > 0 && news && !o.deaf) {
                bool first_heard = false;
                for (std::size_t v = 0; v < voices.size(); ++v) {
                    if (outs[v] - ACTION_COUNT < FirstCall) continue;
                    const int about = o.lexicon_blind ? static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(o.facts))) : fact;
                    if (!first_heard) {  // the listener tallies the first calling voice's call against what came
                        tally(listening, about, outs[v] - ACTION_COUNT, seconds[v]);
                        first_heard = true;
                    }
                    if (saw[v] && action == fact) tally(voices[v], about, outs[v] - ACTION_COUNT, seconds[v]);  // understood
                }
            }
            if (o.busy > 0) {  // a life besides calling: each brain also learns other things on the same weights
                std::vector<int> all = voices;
                all.push_back(listening);
                for (const int who : all) busy_lessons(brains[static_cast<std::size_t>(who)]);
            }
            for (const int who : voices) age(who);
            age(listening);
            if (!news) continue;
            for (std::size_t v = 0; v < voices.size(); ++v) {
                const int call = outs[v] - ACTION_COUNT;
                const std::size_t symbol = call < FirstCall ? 0
                                         : o.sounds >= 2 ? static_cast<std::size_t>(1 + (call - FirstCall) * SOUND_CHOICES + (seconds[v] + 1))
                                                         : static_cast<std::size_t>(call - FirstCall + 1);
                if (saw[v]) ++said[fact][symbol];  // those who saw
            }
            ++done[fact][action];
            right += action == fact;
            {
                int best = 0;  // what the listener foresees most, of all the facts
                for (int k = 1; k < o.facts; ++k) if (listened[fact_output(k)] > listened[fact_output(best)]) best = k;
                foreseen += best == fact;
                int top = 0;  // the action it values most
                for (int a = 1; a < o.facts; ++a) if (listened[a] > listened[top]) top = a;
                if (seer_called) { ++seer_heard; seer_foreseen += best == fact; seer_right += action == fact; seer_best += top == fact; }
            }
            if (close_window(trial)) break;
            continue;
        }
        int speaking = 0, listening = 1;
        if (o.population > 2) {
            speaking = static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(o.population)));
            listening = static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(o.population - 1)));
            if (listening >= speaking) ++listening;
        } else if (o.swap) {
            speaking = static_cast<int>(rng.randbelow(2));
            listening = 1 - speaking;
        }
        Brain& speaker = brains[static_cast<std::size_t>(speaking)];
        Brain& listener = brains[static_cast<std::size_t>(listening)];
        const int fact = static_cast<int>(rng.randbelow(static_cast<std::uint64_t>(o.facts)));
        Senses spoken = noisy();
        // Only a share of moments carry news that matters (--relevance); in the rest the speaker senses nothing special,
        // and nothing the listener does pays more than anything else.
        const bool news = o.relevance >= 1 || rng.random() < o.relevance;
        if (news) spoken[static_cast<std::size_t>(fact_sense(fact))] = 1.0;
        const Values speaker_values = speaker.values(spoken);
        const int call_out = pick(speaker_values, calls, rng, o.call_temperature);
        const int call = call_out - ACTION_COUNT;
        Senses heard = noisy();
        if (call >= FirstCall && !o.deaf) heard[static_cast<std::size_t>(heard_sense(call, 0))] = 1.0;  // heard, loud
        const Values listened = listener.values(heard);
        const int action = pick(listened, actions, rng);
        const double gained = news && action == fact ? o.reward : 0.0;
        double influence = 0.0;
        if (o.influence > 0 && !o.deaf) {  // before it learns: how far this call moved it, against all it might have heard
            std::vector<std::vector<double>> odds;
            for (const int other : calls) {
                const int sound = other - ACTION_COUNT;
                Senses would = heard;
                for (int c = FirstCall; c < CALL_OPTIONS; ++c) would[static_cast<std::size_t>(heard_sense(c, 0))] = 0;
                if (sound >= FirstCall) would[static_cast<std::size_t>(heard_sense(sound, 0))] = 1.0;
                std::vector<double> row(actions.size(), 0.0);
                for (const auto& [option, chance] : choice_odds(listener.values(would), actions)) row[static_cast<std::size_t>(option)] = chance;
                odds.push_back(row);
            }
            const std::vector<double>& mine = odds[static_cast<std::size_t>(call < FirstCall ? 0 : call - FirstCall + 1)];
            for (std::size_t a = 0; a < actions.size(); ++a) {
                double mean = 0;
                for (const auto& row : odds) mean += row[a] / odds.size();
                if (mine[a] > 0) influence += mine[a] * std::log2(mine[a] / mean);
            }
        }
        listener.learn(heard, action, gained, rate);
        if (o.predict > 0) {  // what it will sense next: the fact's sense, there or not
            for (int k = 0; k < o.facts; ++k)
                listener.learn(heard, fact_output(k), news && k == fact ? 1.0 : 0.0, rate * FORESIGHT_LEARNING * o.predict);
        }
        // Copying: the listener also learns to make the call it heard where the speaker made it (as body language does).
        if (call >= FirstCall && !o.deaf && o.copy > 0 && rng.random() < o.copy) {
            listener.learn(spoken, call_out, o.copy_value == "zero" ? 0.0 : speaker_values[call_out], rate);
        }
        const double obverted = o.obverter > 0 ? o.obverter * understood(speaker, call_out, news, fact) : 0.0;
        if (o.mode == "shared") {
            speaker.learn(spoken, call_out, gained + o.influence * influence + obverted, rate);
        } else {
            speaker.learn(spoken, call_out, o.empathy * (gained - listened[action]) + o.influence * influence + obverted, rate);
            if (o.silence && call >= FirstCall) speaker.learn(spoken, call_output(Silent), 0.0, rate);
        }
        age(speaking);
        age(listening);
        if (!news) continue;  // measured on the moments that matter
        ++said[fact][static_cast<std::size_t>(call < FirstCall ? 0 : call - FirstCall + 1)];  // silence, then the five
        ++done[fact][action];
        right += action == fact;
        if (close_window(trial)) break;
    }
    return result;
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    for (int at = 1; at + 1 < argc; at += 2) {
        const std::string key = argv[at], value = argv[at + 1];
        if (key == "--facts") o.facts = std::stoi(value);
        else if (key == "--seeds") o.seeds = std::stoi(value);
        else if (key == "--first-seed") o.first_seed = std::stoi(value);
        else if (key == "--trials") o.trials = std::stoi(value);
        else if (key == "--window") o.window = std::stoi(value);
        else if (key == "--needed") o.needed = std::stod(value);
        else if (key == "--reward") o.reward = std::stod(value);
        else if (key == "--noise") o.noise = std::stod(value);
        else if (key == "--empathy") o.empathy = std::stod(value);
        else if (key == "--temperature") o.temperature = std::stod(value);
        else if (key == "--intellect") o.intellect = std::stod(value);
        else if (key == "--mode") o.mode = value;
        else if (key == "--silence") o.silence = value != "0";
        else if (key == "--swap") o.swap = value != "0";
        else if (key == "--deaf") o.deaf = value != "0";
        else if (key == "--population") o.population = std::stoi(value);
        else if (key == "--copy") o.copy = std::stod(value);
        else if (key == "--life") o.life = std::stoi(value);
        else if (key == "--relevance") o.relevance = std::stod(value);
        else if (key == "--copy-value") o.copy_value = value;
        else if (key == "--joint") o.joint = std::stod(value);
        else if (key == "--joint-blind") o.joint_blind = value != "0";
        else if (key == "--listen-gain") o.listen_gain = std::stod(value);
        else if (key == "--listen-rate") o.listen_rate = std::stod(value);
        else if (key == "--echo") o.echo = std::stod(value);
        else if (key == "--echo-blind") o.echo_blind = value != "0";
        else if (key == "--echo-even") o.echo_even = value != "0";
        else if (key == "--echo-odds") o.echo_odds = value != "0";
        else if (key == "--voices") o.voices = std::stoi(value);
        else if (key == "--apart") o.apart = value != "0";
        else if (key == "--obverter") o.obverter = std::stod(value);
        else if (key == "--heeded") o.heeded = std::stod(value);
        else if (key == "--tilt") o.tilt = std::stod(value);
        else if (key == "--outside") o.outside = value != "0";
        else if (key == "--itch-by") o.itch_by = value;
        else if (key == "--skew") o.skew = std::stod(value);
        else if (key == "--sounds") o.sounds = std::stoi(value);
        else if (key == "--judge") o.judge = value;
        else if (key == "--itch") o.itch = std::stod(value);
        else if (key == "--relief") o.relief = std::stod(value);
        else if (key == "--tilt-drift") o.tilt_drift = std::stod(value);
        else if (key == "--obverter-base") o.against_silence = value == "silence";
        else if (key == "--cost") o.cost = std::stod(value);
        else if (key == "--reluctance") CALL_RELUCTANCE = std::stod(value);  // born quiet: how far below silence new brains value calls
        else if (key == "--busy") o.busy = std::stoi(value);
        else if (key == "--crowd") o.crowd = std::stod(value);
        else if (key == "--lexicon") o.lexicon = std::stod(value);
        else if (key == "--vocab") o.vocab = std::stoi(value);
        else if (key == "--prime") o.prime = std::stod(value);
        else if (key == "--prime-heard") o.prime_heard = std::stod(value);
        else if (key == "--prime-share") o.prime_share = std::stod(value);
        else if (key == "--vocab-blind") o.vocab_blind = value != "0";
        else if (key == "--lexicon-keep") o.lexicon_keep = std::stod(value);
        else if (key == "--lexicon-inherit") o.lexicon_inherit = std::stod(value);
        else if (key == "--lexicon-blind") o.lexicon_blind = value != "0";
        else if (key == "--habituate") o.habituate = std::stod(value);
        else if (key == "--habit-rate") o.habit_rate = std::stod(value);
        else if (key == "--focus") o.focus = std::stod(value);
        else if (key == "--focus-by") o.focus_by = value;
        else if (key == "--focus-sense") o.focus_sense = value != "0";
        else if (key == "--crowd-max") o.crowd_max = std::stod(value);
        else if (key == "--crowd-keep") o.crowd_keep = std::stod(value);
        else if (key == "--seen") o.seen = std::stod(value);
        else if (key == "--predict") o.predict = std::stod(value);
        else if (key == "--influence") o.influence = std::stod(value);
        else if (key == "--call-temperature") o.call_temperature = std::stod(value);
        else if (key == "--cue-desire") o.cue_desire = std::stod(value);
        else if (key == "--cue-blind") o.cue_blind = value != "0";
        else if (key == "--listener-sees") o.listener_sees = std::stod(value);
        else if (key == "--look") o.look = std::stod(value);
        else { std::fprintf(stderr, "unknown option %s\n", key.c_str()); return 2; }
    }
    if (o.heeded > 0 && o.voices < 2 && o.seen >= 1) { std::fprintf(stderr, "--heeded needs --voices 2+ or --seen < 1\n"); return 2; }
    g_outside = o.outside;
    if (o.facts < 2 || o.facts > (o.outside ? OUTSIDE_SEEN : 4)) { std::fprintf(stderr, "--facts 2..4, or 2..%d with --outside 1\n", OUTSIDE_SEEN); return 2; }
    if ((o.itch_by != "see" && o.itch_by != "surprise") || (o.judge != "mean" && o.judge != "target" && o.judge != "surprise")) {
        std::fprintf(stderr, "--itch-by see|surprise, --judge mean|target|surprise\n");
        return 2;
    }
    std::printf("outside %d itch %g by %s judge %s relief %g\n", o.outside, o.itch, o.itch_by.c_str(), o.judge.c_str(), o.relief);
    TEMPERATURE = o.temperature;
    if (o.apart && o.voices > MAX_SOUNDS) { std::fprintf(stderr, "--apart hears at most %d voices\n", MAX_SOUNDS); return 2; }
    if ((o.voices > 1 || o.seen < 1) && o.population < o.voices + 1) { std::fprintf(stderr, "--population must exceed --voices\n"); return 2; }
    std::printf("predict %g influence %g call-temperature %g relevance %g life %d\n", o.predict, o.influence, o.call_temperature, o.relevance, o.life);
    std::printf("mode %s facts %d reward %g noise %g empathy %g temperature %g intellect %g silence %d swap %d population %d copy %g (%s)\n",
                o.mode.c_str(), o.facts, o.reward, o.noise, o.empathy, o.temperature, o.intellect, o.silence, o.swap,
                o.population, o.copy, o.copy_value.c_str());
    int converged = 0;
    std::vector<long> times;
    for (int seed = o.first_seed; seed < o.first_seed + o.seeds; ++seed) {
        const Result r = run(o, static_cast<std::uint64_t>(seed));
        std::printf("  seed %2d: %s  calls %.3f bits, actions %.3f bits, right %.2f, foresaw %.2f, seer %.2f, other %.2f, blind calls %.2f, seer acted %.2f, seer best %.2f, calling %.2f\n", seed,
                    r.converged >= 0 ? ("code by trial " + std::to_string(r.converged)).c_str() : "no code", r.call_bits,
                    r.action_bits, r.accuracy, r.foresaw, r.foresaw_seer, r.foresaw_other, r.blind_calls, r.right_seer, r.best_seer, r.calling);
        if (r.converged >= 0) { ++converged; times.push_back(r.converged); }
        std::fflush(stdout);
    }
    std::sort(times.begin(), times.end());
    std::printf("converged %d of %d", converged, o.seeds);
    if (!times.empty()) std::printf(", median trial %ld", times[times.size() / 2]);
    std::printf(" (of %d)\n", o.trials);
}
