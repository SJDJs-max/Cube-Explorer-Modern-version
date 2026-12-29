// Optimal lengths are compared with an independent breadth-first search over
// physical turns, and with OptimalSolver for face turns.
#include "cube/metric_solver.hpp"
#include "cube/symmetry.hpp"
#include <iostream>
#include <map>
#include <random>
#include <stdexcept>

using namespace cube;
namespace {
int checks = 0;
void require(bool ok, const std::string& message) { ++checks; if (!ok) throw std::runtime_error(message); }
using Key = std::array<std::uint8_t, 46>;
Key key(const CubeState& c, bool centers) {
    Key k{};
    auto at = std::copy(c.cubies.cp.begin(), c.cubies.cp.end(), k.begin());
    at = std::copy(c.cubies.co.begin(), c.cubies.co.end(), at);
    at = std::copy(c.cubies.ep.begin(), c.cubies.ep.end(), at);
    at = std::copy(c.cubies.eo.begin(), c.cubies.eo.end(), at);
    if (centers) std::copy(c.center_ori.begin(), c.center_ori.end(), at);
    return k;
}
}
int main() {
    try {
        TwoPhaseSolver tables(std::filesystem::path(CUBE_PROJECT_ROOT) / "tables/original");
        OptimalSolver reference(tables);
        for (auto metric : {TurnMetric::Face, TurnMetric::FaceSlice, TurnMetric::Quarter, TurnMetric::QuarterSlice}) {
            const std::string name(metric_suffix(metric));
            const MetricSolver solver(metric);
            const std::string_view symbols = allows_slices(metric) ? "URFDLBMES" : "URFDLB";
            const bool quarters = metric == TurnMetric::Quarter || metric == TurnMetric::QuarterSlice;
            const int depth = 3;
            for (bool centers : {false, true}) {
                std::map<Key, std::pair<int, CubeState>> seen{{key({}, centers), {0, {}}}};
                std::vector<std::vector<CubeState>> layer(depth + 3);
                layer[0].push_back({});
                for (int d = 0; d < depth; ++d) for (const auto& c : layer[d]) {
                    if (seen.at(key(c, centers)).first != d) continue;
                    for (char s : symbols) for (std::uint8_t p = 1; p < 4; ++p) {
                        const int cost = d + (quarters && p == 2 ? 2 : 1);
                        if (cost > depth) continue;
                        const auto next = cube::apply(c, Move{s, p});
                        auto [it, added] = seen.try_emplace(key(next, centers), cost, next);
                        if (!added && it->second.first <= cost) continue;
                        it->second = {cost, next};
                        layer[cost].push_back(next);
                    }
                }
                int index = 0;
                for (const auto& [k, entry] : seen) {
                    if (index++ % 23) continue;
                    const auto result = solver.solve_optimal(entry.second, centers);
                    require(result.solved && result.optimality_proven && result.solution.turn_count == entry.first &&
                                metric_length(result.solution.moves, metric) == entry.first &&
                                result.solution.final_state.frame == entry.second.frame,
                            "Wrong optimal length in metric " + name);
                }
            }
            std::mt19937 random(11);
            for (int n = 0; n < 12; ++n) {
                CubeState cube;
                cube.frame = std::uint8_t(n * 2 % 24);
                for (int i = 0; i < 25; ++i) cube = cube::apply(cube, Move{"URFDLB"[random() % 6], std::uint8_t(1 + random() % 3)});
                for (bool centers : {false, true}) for (bool triple : {false, true}) {
                    TwoPhaseOptions options;
                    options.max_moves = 50;
                    options.max_phase1_moves = 30;
                    options.target_moves = quarters ? 34 : 26;
                    options.use_triple_search = triple;
                    int last = 99;
                    const auto result = solver.solve(cube, centers, options, {}, [&](const TwoPhaseSolution& s) {
                        require(s.turn_count < last, "Solutions must improve");
                        last = s.turn_count;
                        const auto end = cube::apply(cube, s.moves);
                        require(is_solved(end, centers) && end.frame == cube.frame &&
                                    metric_length(s.moves, metric) == s.turn_count &&
                                    s.phase1_count + s.phase2_count == s.turn_count,
                                "Two-phase result does not solve the cube");
                    });
                    require(result.solved && result.stop_reason == TwoPhaseStop::target_reached, "Two-phase search failed: " + name);
                    options.target_moves = 0;
                    options.node_limit = 20000;
                    const auto capped = solver.solve(cube, centers, options);
                    require(capped.stop_reason == TwoPhaseStop::node_limit && capped.nodes <= 20000, "Node budget ignored");
                }
            }
            // Longer known cubes, the next solution and the retained candidate.
            for (int n = 0; n < 8; ++n) {
                CubeState cube;
                for (int i = 0; i < 7 + n % 3; ++i) cube = cube::apply(cube, Move{symbols[random() % symbols.size()], std::uint8_t(1 + random() % 3)});
                const auto best = solver.solve_optimal(cube, false);
                require(best.solved && best.optimality_proven, "Optimal search failed");
                OptimalOptions serial;
                serial.node_limit = 2'000'000'000;
                require(solver.solve_optimal(cube, false, serial).solution.turn_count == best.solution.turn_count,
                        "Serial and parallel lengths differ");
                if (metric == TurnMetric::Face) {
                    auto plain = cube;
                    plain.center_ori = {};
                    require(reference.solve(plain).solution.turn_count == best.solution.turn_count,
                            "Face-turn length differs from OptimalSolver");
                }
                OptimalOptions next;
                next.excluded_solutions = {format_moves(best.solution.moves)};
                next.time_limit = std::chrono::seconds(2);
                const auto second = solver.solve_optimal(cube, false, next);
                if (second.solved)
                    require(second.solution.moves != best.solution.moves && second.solution.turn_count >= best.solution.turn_count &&
                                second.optimality_proven == (second.solution.turn_count == best.solution.turn_count),
                            "Next solution is wrong");
                OptimalOptions bounded;
                bounded.initial_solution = best.solution.moves;
                const auto kept = solver.solve_optimal(cube, false, bounded);
                require(kept.solved && kept.optimality_proven && kept.solution.turn_count == best.solution.turn_count,
                        "Retained candidate was not proved");
            }
            CubeState impossible;
            impossible.center_ori[0] = 1;
            require(solver.solve(impossible, true).stop_reason == TwoPhaseStop::invalid_input &&
                        solver.solve_optimal(impossible, true).stop_reason == OptimalStop::invalid_input &&
                        solver.solve(impossible, false).solved, "Impossible center orientation was accepted");
            std::stop_source stop;
            stop.request_stop();
            CubeState hard = cube::apply(CubeState{}, parse_moves("R U2 F L2 D B' R2 F' D2 L U B2 R' F2 U' L2 B D"));
            require(solver.solve(hard, false, {}, stop.get_token()).stop_reason == TwoPhaseStop::cancelled &&
                        solver.solve_optimal(hard, false, {}, stop.get_token()).stop_reason == OptimalStop::cancelled,
                    "Cancellation ignored");
            bool refused = false;
            try { MetricSolver again(TurnMetric::Quarter, {}, stop.get_token()); }
            catch (const std::runtime_error&) { refused = true; }
            require(refused, "Cancelled preparation returned a solver from the cache");
        }
        std::cout << "PASS metric solver tests: " << checks << " checks\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL metric solver tests: " << e.what() << '\n';
        return 1;
    }
}
