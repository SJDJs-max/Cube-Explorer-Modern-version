#pragma once

#include "cube/symmetry.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace cube {

// The 33 classes of cube symmetry groups, in the original combo box order.
struct SymmetryType {
    std::string_view name;
    std::uint64_t mask;           // representative subgroup as a 48-bit set
    std::string_view cube_count;  // cubes having at least this symmetry
};
[[nodiscard]] std::span<const SymmetryType> symmetry_types() noexcept;
// Index-two subgroups H of type `index`. Searching with symmetries H and
// antisymmetries G \ H is the original "AntiSymmetry Box".
struct SymmetrySubgroup { std::string_view name; std::uint64_t mask; };
[[nodiscard]] std::vector<SymmetrySubgroup> index_two_subgroups(int index);

// A set of symmetries (S A S^-1 = A) and antisymmetries (S A S^-1 = A^-1).
struct SymmetryConstraint {
    std::uint64_t symmetries = 1, antisymmetries = 0;
    bool operator==(const SymmetryConstraint&) const = default;
};
// Adds everything the given elements imply.
[[nodiscard]] SymmetryConstraint closed(SymmetryConstraint) noexcept;

// Which pieces a pattern uses. The odd variants permute one kind only, which
// no real cube allows; their states swap two pieces of the other kind.
enum class CubePart { All, Corners, Edges };
[[nodiscard]] CubieState part_of(const CubieState&, CubePart) noexcept; // the other kind solved
[[nodiscard]] SymmetryConstraint symmetries_of(const CubieState&, CubePart = CubePart::All) noexcept;
// With `centers`, only symmetries that respect the center orientations too.
[[nodiscard]] SymmetryConstraint symmetries_of(const CubeState&, bool centers, CubePart = CubePart::All) noexcept;
// Original "Add Symmetry Info": group name, plus {I} or the antisymmetry group.
[[nodiscard]] std::string symmetry_name(const SymmetryConstraint&);

struct SymmetrySearchRequest {
    SymmetryConstraint constraint;
    bool exact_symmetries = false, exact_antisymmetries = false;
    bool exclude_self_inverse = false;
    bool continuous = false;                 // full cubes only, as in the original
    std::array<bool, 6> color_counts{true, true, true, true, true, true}; // colors on a face, 1..6
    CubePart part = CubePart::All;
    bool odd = false;                        // with a single part: odd permutations
    bool allow_isomorphic = false, isomorphic_includes_inverse = false;
    std::uint64_t max_results = 0;
};
enum class SymmetrySearchStop { Exhausted, Cancelled, ResultLimit };
struct SymmetrySearchReport {
    SymmetrySearchStop stop = SymmetrySearchStop::Exhausted;
    std::uint64_t nodes = 0, results = 0;
    std::chrono::milliseconds elapsed{};
};
using SymmetrySolutionCallback = std::function<void(const CubeState&)>;
using SymmetryProgressCallback = std::function<void(const SymmetrySearchReport&)>;

[[nodiscard]] SymmetrySearchReport search_symmetric_cubes(const SymmetrySearchRequest&, SymmetrySolutionCallback,
    SymmetryProgressCallback = {}, std::stop_token = {});

} // namespace cube
