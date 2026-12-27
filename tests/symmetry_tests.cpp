#include "cube/symmetry.hpp"

#include <bit>
#include <iostream>
#include <random>
#include <stdexcept>
#include <unordered_set>

namespace {
int checks = 0;
void require(bool cond, const char *msg) {
    ++checks;
    if (!cond)
        throw std::runtime_error(msg);
}
} // namespace

int main() {
    try {
        using namespace cube;

        // 1. Solved cube has all 48 symmetries and 48 antisymmetries.
        const CubieState solved{};
        require(symmetry_mask(solved) == ((std::uint64_t{1} << 48) - 1),
                "Solved cube must have all 48 symmetries");
        require(antisymmetry_mask(solved) == ((std::uint64_t{1} << 48) - 1),
                "Solved cube must have all 48 antisymmetries");
        require(is_self_inverse(solved), "Solved cube must be self-inverse");

        // 2. Superflip / Checkerboard M2 E2 S2 = U2 D2 R2 L2 F2 B2 has 48 symmetries.
        const auto checkerboard = cube::apply(CubeState{}, parse_moves("U2 D2 R2 L2 F2 B2"));
        require(std::popcount(symmetry_mask(checkerboard.cubies)) == 48,
                "Checkerboard must have 48 symmetries");
        require(is_self_inverse(checkerboard.cubies), "Checkerboard must be self-inverse");

        // 3. Single quarter turn R has stabilizer order 4 (4 proper rotations about the RL axis).
        const auto singleR = cube::apply(CubeState{}, parse_moves("R"));
        require(std::popcount(symmetry_mask(singleR.cubies)) == 4,
                "Single R turn should have stabilizer order 4");
        require(!is_self_inverse(singleR.cubies), "Single R turn is not self-inverse");
        const auto doubleR = cube::apply(CubeState{}, parse_moves("R2"));
        require(std::popcount(symmetry_mask(doubleR.cubies)) == 8,
                "R2 turn should have stabilizer order 8");
        require(is_self_inverse(doubleR.cubies), "R2 turn must be self-inverse");
        require(is_isomorphic(singleR.cubies, cube::apply(CubeState{}, parse_moves("U")).cubies, false),
                "R and U must be isomorphic");
        require(is_isomorphic(singleR.cubies, cube::apply(CubeState{}, parse_moves("R'")).cubies, false),
                "R and R' must be isomorphic via reflection");

        // 4. Conjugation homomorphism & geometric facelet replay across all 48 symmetries and multiple frames.
        std::mt19937 rng(0x5A17C0DE);
        for (int trial = 0; trial < 20; ++trial) {
            std::vector<Move> scr;
            for (int k = 0; k < 8; ++k) {
                const int m = static_cast<int>(rng() % 18);
                scr.push_back({face_names[m / 3], static_cast<std::uint8_t>(m % 3 + 1)});
            }
            const std::uint8_t frame = static_cast<std::uint8_t>(trial % 24);
            CubeState orig;
            orig.frame = frame;
            orig = cube::apply(orig, scr);
            const auto inv_scr = inverse(scr);

            for (int s = 0; s < kSymmetryCount; ++s) {
                CubeState conj_cube;
                conj_cube.frame = frame;
                conj_cube.cubies = conjugate_cubie(orig.cubies, s);
                require(static_cast<bool>(validate(conj_cube)), "Conjugated cube must be valid");

                const auto conj_gen = conjugate_moves(scr, frame, s);
                CubeState gen_start;
                gen_start.frame = frame;
                const auto replayed = cube::apply(gen_start, conj_gen);
                require(replayed.cubies == conj_cube.cubies,
                        "Conjugated generator moves disagree with conjugate_cubie");

                const auto conj_solve = conjugate_moves(inv_scr, frame, s);
                const auto solved_back = cube::apply(conj_cube, conj_solve);
                require(is_solved(solved_back), "Conjugated solver moves failed to solve conjugated cube");
                require(static_cast<bool>(verify_sequence(conj_cube, conj_solve, solved_back)),
                        "Geometric facelet replay failed on conjugated solver moves");

                require(is_isomorphic(orig.cubies, conj_cube.cubies, false),
                        "Conjugated cube must be isomorphic to original");
            }
        }

        // 5. Non-self-isomorphic cube vs its inverse.
        const auto asym = cube::apply(CubeState{}, parse_moves("R U F' L2 D"));
        const auto asym_inv = inverse(asym.cubies);
        if (!is_isomorphic(asym.cubies, asym_inv, false)) {
            require(is_isomorphic(asym.cubies, asym_inv, true),
                    "Inverse must be isomorphic when include_inverse=true");
        }

        // 6. Group multiplication & inverse sanity.
        for (int a = 0; a < kSymmetryCount; ++a) {
            require(multiply_symmetry(a, inverse_symmetry(a)) == 0,
                    "a * a^-1 must equal identity");
        }

        // 7. Canonical symmetry orientation produces a valid rotation (even index) preserving isomorphism.
        const auto sym_l2r2 = cube::apply(CubeState{}, parse_moves("L2 R2"));
        const int best_rot = canonical_symmetry_orientation(sym_l2r2.cubies);
        require(best_rot % 2 == 0 && best_rot >= 0 && best_rot < kSymmetryCount,
                "Canonical orientation must be a proper rotation");
        const auto aligned = conjugate_cubie(sym_l2r2.cubies, best_rot);
        require(is_isomorphic(sym_l2r2.cubies, aligned, false),
                "Canonical orientation must preserve isomorphism");

        std::cout << "PASS symmetry tests: " << checks << " checks passed.\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL symmetry tests: " << e.what() << '\n';
        return 1;
    }
}
