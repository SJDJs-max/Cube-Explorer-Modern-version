#pragma once

#include "cube/model.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace cube {

inline constexpr int kSymmetryCount = 48;

// Indices in Kociemba's 48-element O_h group ordering:
// ((urf3 * 2 + f2) * 4 + u4) * 2 + lr2
enum class SymmetryGen : int {
    Identity = 0,
    LR2 = 1,
    U4 = 2,
    F2 = 8,
    URF3 = 16
};

// The symmetry itself as a cubie state. Reflections have corner orientations
// 3..5 (3 + twist), so the result is no physical cube.
[[nodiscard]] const CubieState &symmetry_cubie(int sym_index);

// Conjugates a cubie state by symmetry index s in 0..47: S[s] * state * S[s]^-1.
// Supports both proper rotations (even s) and reflections (odd s).
[[nodiscard]] CubieState conjugate_cubie(const CubieState &state, int sym_index) noexcept;

// Maps an outer-face move index (0..17, URFDLB x power 1..3) under conjugation by s.
[[nodiscard]] int conjugate_outer_move(int outer_move_index, int sym_index) noexcept;

// The same for complete cubes, center orientations included. The holding stays.
[[nodiscard]] CubeState conjugate_cube(const CubeState &state, int sym_index) noexcept;
[[nodiscard]] CubeState inverse_cube(const CubeState &state) noexcept;

// Conjugates a sequence of any moves, started in the given cube frame, by symmetry s.
[[nodiscard]] std::vector<Move> conjugate_moves(std::span<const Move> moves, std::uint8_t frame, int sym_index);

// 48-bit mask of symmetries s in 0..47 satisfying conjugate_cubie(state, s) == state.
[[nodiscard]] std::uint64_t symmetry_mask(const CubieState &state) noexcept;

// 48-bit mask of antisymmetries s in 0..47 satisfying conjugate_cubie(state, s) == inverse(state).
[[nodiscard]] std::uint64_t antisymmetry_mask(const CubieState &state) noexcept;

[[nodiscard]] bool is_self_inverse(const CubieState &state) noexcept;

// Lexicographically smallest 40-byte serialization (cp, co, ep, eo) across all 48 conjugates
// (and across all 48 conjugates of inverse(state) when include_inverse is true).
[[nodiscard]] std::array<std::uint8_t, 40> canonical_isomorphism_key(const CubieState &state,
                                                                     bool include_inverse = false) noexcept;

// The same for complete cubes; without `centers` their orientations are ignored.
[[nodiscard]] std::array<std::uint8_t, 46> isomorphism_key(const CubeState &state, bool centers,
                                                           bool include_inverse = false) noexcept;

[[nodiscard]] bool is_isomorphic(const CubieState &a, const CubieState &b,
                                 bool include_inverse = false) noexcept;

[[nodiscard]] int inverse_symmetry(int sym_index) noexcept;
[[nodiscard]] int multiply_symmetry(int a, int b) noexcept;

// Returns a proper rotation symmetry index (even, 0..46) that places the cube's
// symmetry subgroup into a canonical UD-aligned orientation (returns 0 if already optimal).
[[nodiscard]] int canonical_symmetry_orientation(const CubieState &state) noexcept;

} // namespace cube
