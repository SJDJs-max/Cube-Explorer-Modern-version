// The number of cubes per symmetry type is published by the original program
// (symInfo1 in SymSearch.pas), an independent check of the whole enumeration.
#include "cube/symmetry_search.hpp"
#include "cube/metric_solver.hpp"
#include <algorithm>
#include <bit>
#include <iostream>
#include <random>
#include <set>
#include <stdexcept>

using namespace cube;
namespace {
int checks = 0;
void require(bool ok, const std::string& message) { ++checks; if (!ok) throw std::runtime_error(message); }
std::uint64_t count(const SymmetrySearchRequest& r, const SymmetrySolutionCallback& each = [](const CubeState&) {}) {
    std::uint64_t n = 0;
    const auto report = search_symmetric_cubes(r, [&](const CubeState& c) { ++n; each(c); });
    require(report.stop == SymmetrySearchStop::Exhausted && report.results == n, "Search did not finish");
    return n;
}
}
int main() {
    try {
        const auto types = symmetry_types();
        for (int i = 0; i < int(types.size()); ++i) {
            const auto& type = types[i];
            require(closed({type.mask, 0}) == SymmetryConstraint{type.mask, 0}, "Type is not a group");
            for (const auto& sub : index_two_subgroups(i)) {
                require((sub.mask & ~type.mask) == 0 && 2 * std::popcount(sub.mask) == std::popcount(type.mask) &&
                            closed({sub.mask, type.mask & ~sub.mask}) == SymmetryConstraint{sub.mask, type.mask & ~sub.mask},
                        "Antisymmetry entry is not a subgroup of index two");
            }
            std::string expected(type.cube_count);
            std::erase(expected, ',');
            if (i >= 24) continue; // the larger types take seconds to minutes
            SymmetrySearchRequest r;
            r.constraint.symmetries = type.mask;
            r.allow_isomorphic = true;
            require(std::to_string(count(r)) == expected, "Wrong number of cubes for " + std::string(type.name));
            if (i >= 17) continue;
            // Without isomorphic cubes one member of each class remains.
            std::set<std::array<std::uint8_t, 40>> classes, kept;
            count(r, [&](const CubeState& c) { classes.insert(canonical_isomorphism_key(c.cubies)); });
            r.allow_isomorphic = false;
            require(count(r, [&](const CubeState& c) { kept.insert(canonical_isomorphism_key(c.cubies)); }) == kept.size() &&
                        kept == classes, "Isomorphic cubes were lost or repeated for " + std::string(type.name));
            r.exact_symmetries = true;
            count(r, [&](const CubeState& c) {
                const auto name = symmetry_name(symmetries_of(c.cubies));
                require(name.substr(0, name.find('{')) == type.name, "Wrong symmetry name " + name);
            });
        }
        // Antisymmetric cubes are those of the subgroup passing the anti test.
        for (int i : {0, 3, 7, 9, 12, 16}) for (const auto& sub : index_two_subgroups(i)) {
            SymmetrySearchRequest r;
            r.constraint.symmetries = sub.mask;
            r.allow_isomorphic = true;
            const auto anti = types[i].mask & ~sub.mask;
            std::uint64_t expected = 0;
            count(r, [&](const CubeState& c) { expected += (antisymmetry_mask(c.cubies) & anti) == anti; });
            r.constraint.antisymmetries = anti;
            require(count(r) == expected, "Wrong number of antisymmetric cubes");
        }
        {
            // Filters: colors, continuity, self-inverse, single pieces, limits.
            SymmetrySearchRequest r;
            r.constraint.symmetries = types[7].mask;
            r.color_counts = {true, true, false, false, false, false};
            count(r, [&](const CubeState& c) {
                const auto f = to_facelets(c);
                for (int face = 0; face < 6; ++face)
                    require(std::set<int>(f.colors.begin() + face * 9, f.colors.begin() + face * 9 + 9).size() <= 2,
                            "Too many colors on a face");
            });
            r.exclude_self_inverse = true;
            count(r, [&](const CubeState& c) { require(!is_self_inverse(c.cubies), "Self-inverse cube listed"); });
            for (auto part : {CubePart::Edges, CubePart::Corners}) for (bool odd : {false, true}) {
                SymmetrySearchRequest q;
                q.constraint.symmetries = types[27].mask;
                q.part = part;
                q.odd = odd;
                q.max_results = 50;
                int n = 0;
                const auto report = search_symmetric_cubes(q, [&](const CubeState& c) {
                    ++n;
                    require(bool(validate(c)), "Single-piece pattern is not a legal cube");
                    const auto other = part_of(c.cubies, part == CubePart::Edges ? CubePart::Corners : CubePart::Edges);
                    require((other == CubieState{}) == !odd, "The other pieces must stay solved unless parity needs a swap");
                    const auto own = symmetries_of(c.cubies, part);
                    require((own.symmetries & q.constraint.symmetries) == q.constraint.symmetries, "Lost symmetry");
                });
                require(n > 0 && n <= 50 && report.results == std::uint64_t(n), "Single-piece search failed");
            }
            std::stop_source stop;
            SymmetrySearchRequest endless;
            endless.constraint.symmetries = types[31].mask;
            endless.allow_isomorphic = true;
            int n = 0;
            const auto report = search_symmetric_cubes(endless, [&](const CubeState&) { if (++n == 1000) stop.request_stop(); },
                                                       {}, stop.get_token());
            require(report.stop == SymmetrySearchStop::Cancelled && n == 1000, "Cancellation was ignored");
            const auto late = search_symmetric_cubes(endless, [&](const CubeState&) { ++n; }, {}, stop.get_token());
            require(late.stop == SymmetrySearchStop::Cancelled && n == 1000 && late.results == 0,
                    "A search cancelled before its start still published a cube");
        }
        // Conjugation and inversion of whole cubes and of any notation.
        std::mt19937 random(4);
        for (int trial = 0; trial < 60; ++trial) {
            CubeState start;
            start.frame = std::uint8_t(trial % 24);
            std::vector<Move> moves;
            for (int i = 0; i < 9; ++i) moves.push_back(move_from_index(int(random() % 54)));
            const auto cube = cube::apply(start, moves);
            for (int s = 0; s < kSymmetryCount; ++s) {
                const auto image = cube::apply(start, conjugate_moves(moves, start.frame, s));
                const auto wanted = conjugate_cube(cube, s);
                require(image.cubies == wanted.cubies && image.center_ori == wanted.center_ori,
                        "Conjugated wide, slice or rotation moves disagree with the cube");
                require(turn_count(moves) == turn_count(conjugate_moves(moves, start.frame, s)), "Conjugation changed the length");
                require(isomorphism_key(cube, true) == isomorphism_key(wanted, true), "Center-aware key is not invariant");
            }
            const auto back = inverse_cube(cube);
            auto undone = start;
            undone.frame = cube.frame;
            const auto inverse = cube::apply(undone, cube::inverse(moves));
            require(inverse.cubies == back.cubies && inverse.center_ori == back.center_ori, "Inverse cube is wrong");
        }
        std::cout << "PASS symmetry search tests: " << checks << " checks\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL symmetry search tests: " << e.what() << '\n';
        return 1;
    }
}
