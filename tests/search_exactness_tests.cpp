// Search optimizations must never change the enumerated formula set.
//
// Dead-end memoization, the free-rotation quotient, the heuristic strength and
// the worker count are pure accelerations: for every request, the exact set of
// returned move sequences has to be identical with any of them switched off.
// (An earlier memo key that ignored the last move's power silently dropped
// valid formulas; this test is the general guard against that class of bug.)
#include "cube/pattern.hpp"
#include "cube/runtime_config.hpp"
#include <iostream>
#include <fstream>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

using namespace cube;
namespace {
std::ofstream trace;
std::size_t checks = 0;
void require(bool value, const std::string& message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}

struct Variant {
    const char* name;
    bool memo;
    bool quotient;
    PatternHeuristic heuristic;
    PerformanceProfile profile;
};

std::set<std::string> enumerate_set(PatternRequest request, const Variant& variant) {
    if (trace.is_open()) trace << "variant " << variant.name << '\n';
    request.memoize_dead_ends = variant.memo;
    request.quotient_free_rotations = variant.quotient;
    request.heuristic = variant.heuristic;
    set_performance_profile(variant.profile);
    const auto report = enumerate_pattern(request);
    require(report.stop == PatternStop::Exhausted, std::string(variant.name) + ": search did not complete");
    std::set<std::string> out;
    for (const auto& solution : report.solutions) {
        require(solution.verified, std::string(variant.name) + ": unverified result");
        const auto text = format_moves(solution.moves);
        if (trace.is_open()) trace << text << '|' << solution.turn_cost << '|' << solution.rotations << '|'
                                   << solution.residual_u << '|' << solution.optimality_proven << '\n';
        out.insert(text);
    }
    require(out.size() == report.solutions.size(), std::string(variant.name) + ": duplicate formula emitted");
    return out;
}

struct Case {
    std::string label;
    PatternRequest request;
};

PatternRequest base(const std::string& setup, const std::string& moves, int extra_turns, bool modulo) {
    PatternRequest r;
    r.pattern = pattern_from_cube(cube::apply(CubeState{}, parse_moves(setup)));
    r.allowed_moves = parse_moves(moves);
    r.max_turns = static_cast<int>(parse_moves(setup).size()) + extra_turns;
    r.max_results = 0;
    r.modulo_u = modulo;
    return r;
}
} // namespace

int main(int argc, char** argv) {
    if (argc == 2) { trace.open(argv[1]); require(trace.good(), "Cannot open comparison file"); }
    const std::string ru = "R R2 R' U U2 U'";
    std::vector<Case> cases;
    cases.push_back({"RU+xy sexy", base("R U R' U'", ru + " x x2 x' y y2 y'", 0, false)});
    cases.push_back({"RUrM+y sune", base("R U R' U R U2 R'", ru + " r r2 r' M M2 M' y y2 y'", 0, true)});
    cases.push_back({"RUF+xyz sexy", base("R U R' U'", ru + " F F2 F' x x2 x' y y2 y' z z2 z'", 0, true)});
    cases.push_back({"RUM +U", base("R U2 R' U", ru + " M M2 M'", 0, true)});
    cases.push_back({"RUr wide", base("r U r'", ru + " r r2 r' M M2 M' y y2 y'", 1, true)});
    {
        // Partial pattern: last-layer corners anonymous, with rotations.
        auto r = base("F R U R' U' F'", ru + " F F2 F' y y2 y'", 0, true);
        for (int i = 0; i < 4; ++i) r.pattern.cp[i] = -1;
        cases.push_back({"partial LL corners", r});
    }
    {
        // Colored orientation markers (white on top, held x2) with a modulo face
        // that follows the physical top.
        auto text = format_facelets(to_facelets(cube::apply(CubeState{}, parse_moves("x2"))));
        for (int i = 0; i < 9; ++i) if (i != 4) text[i] = '3';
        for (int start : {9, 18, 36, 45}) for (int i = start; i < start + 3; ++i) text[i] = '?';
        PatternRequest r;
        r.pattern = parse_pattern_facelets(text);
        r.pattern = apply_pattern(r.pattern, parse_moves("R U2 R' U' R U' R'"));
        r.allowed_moves = parse_moves(ru + " y y2 y'");
        r.max_turns = 8;
        r.max_results = 0;
        cases.push_back({"colored OLL x2", r});
    }
    {
        // Usage limits disable the rotation quotient; memo keys carry budgets.
        auto r = base("R U R' U R U2 R'", ru + " r r2 r' x x2 x'", 0, true);
        r.max_rotations = 1;
        r.max_symbol_uses[move_names.find('r')] = 2;
        cases.push_back({"usage limits", r});
    }
    {
        // Commuting layers (R/L, R/M, U/D/E) on partial last-layer patterns,
        // with and without commutation dedup. This is where a memo key that
        // dropped the last move's power lost formulas (R M2 R' vs R' M2 R').
        const std::vector<std::string> sets = {ru + " M M2 M'", ru + " L L2 L'", ru + " r r2 r'",
                                               ru + " E E2 E' D D2 D'"};
        std::mt19937 rng(7);
        for (std::size_t s = 0; s < sets.size(); ++s)
            for (int round = 0; round < 3; ++round) {
                const auto allowed = parse_moves(sets[s]);
                std::vector<Move> scramble;
                while (scramble.size() < 5) {
                    const auto m = allowed[rng() % allowed.size()];
                    if (scramble.empty() || scramble.back().symbol != m.symbol) scramble.push_back(m);
                }
                PatternRequest r;
                r.pattern = pattern_from_cube(cube::apply(CubeState{}, scramble));
                // Last-layer corners fully free; last-layer edges keep only orientation.
                for (int i = 0; i < 4; ++i) { r.pattern.cp[i] = -1; r.pattern.co[i] = -1; r.pattern.ep[i] = -1; }
                r.allowed_moves = allowed;
                r.max_turns = 7;
                r.max_results = 0;
                for (bool dedup : {false, true}) {
                    r.deduplicate_commuting = dedup;
                    cases.push_back({"commuting " + sets[s] + " #" + std::to_string(round) + (dedup ? " dedup" : ""), r});
                }
            }
    }

    for (bool generate : {false, true})
        for (bool modulo : {false, true})
            for (auto pre : {PatternPreRotation::YOnly, PatternPreRotation::All24}) {
                auto r = base("R U R' U' R", ru, 0, modulo);
                r.direction = generate ? PatternDirection::Generate : PatternDirection::Solve;
                r.require_d_on_d = true;
                r.pre_rotation = pre;
                r.max_rotations = 2;
                r.max_symbol_uses[move_names.find('R')] = 3;
                r.pattern.center_ori[static_cast<int>(Face::R)] = 1;
                cases.push_back({"pre-rotation with partial centers", r});
            }

    const std::vector<Variant> variants = {
        {"reference (no memo, no quotient)", false, false, PatternHeuristic::Standard, PerformanceProfile::Quiet},
        {"memo", true, false, PatternHeuristic::Standard, PerformanceProfile::Quiet},
        {"memo+quotient", true, true, PatternHeuristic::Standard, PerformanceProfile::Quiet},
        {"memo+quotient strong", true, true, PatternHeuristic::Strong, PerformanceProfile::Quiet},
        {"memo+quotient full threads", true, true, PatternHeuristic::Standard, PerformanceProfile::Full},
    };

    try {
        std::size_t total = 0;
        for (const auto& c : cases) {
            const auto reference = enumerate_set(c.request, variants[0]);
            if (c.label.rfind("commuting", 0) != 0) require(!reference.empty(), c.label + ": test case must have results");
            total += reference.size();
            for (std::size_t v = 1; v < variants.size(); ++v) {
                const auto other = enumerate_set(c.request, variants[v]);
                std::string diff;
                for (const auto& s : reference) if (!other.count(s) && diff.size() < 200) diff += " missing:" + s;
                for (const auto& s : other) if (!reference.count(s) && diff.size() < 400) diff += " extra:" + s;
                require(other == reference, c.label + " / " + variants[v].name + ":" + diff);
            }
        }
        set_performance_profile(PerformanceProfile::Balanced);
        std::cout << "search_exactness_tests: " << checks << " checks passed, " << cases.size() << " cases x "
                  << variants.size() << " variants, " << total << " reference formulas\n";
    } catch (const std::exception& e) {
        std::cerr << "search_exactness_tests FAILED: " << e.what() << '\n';
        return 1;
    }
}
