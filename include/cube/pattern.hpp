#pragma once

#include "cube/model.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace cube {

// -1 has the same meaning as the original NNN/NN and orientation 6:
// the corresponding identity or orientation is unconstrained. These are
// independent fields: an orientation-only marker is not an unknown piece.
//
// An anonymous cubie (cp/ep = -1) may carry one orientation-only marker in
// co/eo. Values 0..base-1 are the legacy '@' marker: the Kociemba orientation
// (the cubie's U/D reference sticker, F/B for E-slice edges). Values >= base
// are colored markers, marker_value(color, slot, base): the sticker in the
// given slot of the position's corner_facelets / edge_facelets triple shows
// logical color 0..5 (URFDLB); every other sticker and the identity are free.
// Moves advance the slot exactly like an orientation, so the color is kept.
struct PatternState {
    std::array<std::int8_t, 8> cp{}, co{};
    std::array<std::int8_t, 12> ep{}, eo{};
    std::array<std::int8_t, 6> center_ori{};
    std::uint8_t frame = 0;
    PatternState();
    bool operator==(const PatternState&) const = default;
};

[[nodiscard]] constexpr int marker_value(int color, int slot, int base) noexcept { return base * (1 + color) + slot; }
// Logical color of a colored marker, or -1 for an unknown/legacy/plain orientation.
[[nodiscard]] constexpr int marker_color(int value, int base) noexcept { return value >= base ? value / base - 1 : -1; }
[[nodiscard]] constexpr int marker_slot(int value, int base) noexcept { return value % base; }
// Exclusive upper bound of a co (base 3) / eo (base 2) entry.
[[nodiscard]] constexpr int orientation_limit(int base) noexcept { return base * 7; }
// Advances an orientation entry (plain, legacy or colored) by a move's twist.
[[nodiscard]] constexpr int advance_orientation(int value, int delta, int base) noexcept {
    if (value < 0) return -1;
    const int slot = value % base + delta;
    return value - value % base + (slot >= base ? slot - base : slot);
}
// Kociemba orientation implied by an entry, -1 when it is not determined.
// Colored U/D markers determine it for corners and edges, R/L markers for edges.
[[nodiscard]] constexpr int implied_orientation(bool corner, int value) noexcept {
    const int base = corner ? 3 : 2;
    if (value < base) return value < 0 ? -1 : value;
    const int color = value / base - 1, slot = value % base;
    if (color == 0 || color == 3) return slot;
    if (!corner && (color == 1 || color == 4)) return slot ^ 1;
    return -1;
}

[[nodiscard]] PatternState pattern_from_cube(const CubeState&, bool include_centers = false);
[[nodiscard]] PatternState apply_pattern(const PatternState&, Move);
[[nodiscard]] PatternState apply_pattern(const PatternState&, std::span<const Move>);
[[nodiscard]] Validation validate_pattern(const PatternState&);
// 54 URFDLB facelets. ?/. = unspecified; lowercase colors = ignore cubie
// orientation; @ on one sticker (others unspecified) = orientation only;
// a digit 0..5 on one sticker (others unspecified) = this sticker shows color
// URFDLB[digit], identity of its cubie unknown (colored orientation marker).
// Center orientation arrows are a separate center_ori field; this color/marker
// text format does not serialize arrows.
[[nodiscard]] PatternState parse_pattern_facelets(std::string_view);
[[nodiscard]] std::string format_pattern_facelets(const PatternState&);

enum class PatternDirection { Solve, Generate };
enum class PatternStop { Exhausted, ResultLimit, TimeLimit, NodeLimit, Cancelled, InvalidInput, ResourceLimit };
enum class PatternHeuristic { None, Standard, Strong };
enum class PatternPreRotation { None, YOnly, All24 };

struct PatternRequest {
    PatternState pattern;
    PatternDirection direction = PatternDirection::Solve;
    std::vector<Move> allowed_moves = all_moves(false, false, false);
    int min_turns = 0;
    // -1 searches successive depths until cancelled; 0 means zero turns.
    int max_turns = -1;
    std::uint64_t max_nodes = 0;
    std::size_t max_results = 0;
    std::chrono::milliseconds time_limit{0};
    // Streaming callers may retain results externally without duplicating the
    // complete output in PatternReport. The report.results counter is always
    // maintained, regardless of collection.
    bool collect_solutions = true;
    // Accept goals that differ by a final turn of the modulo face: the face
    // physically on U in the input orientation (opposite the bottom color),
    // i.e. logical_face(pattern.frame, Face::U), unless modulo_u_face >= 0
    // names a logical face explicitly.
    bool modulo_u = true;
    int modulo_u_face = -1;
    bool remove_u_symmetric_prefix = true;
    bool forbid_consecutive_same_symbol = true;
    bool reject_alternating_triples = true;
    bool deduplicate_commuting = true;
    // Cache only completely explored subtrees having no eligible completion,
    // including the remaining budget and the move-grammar context in the key.
    bool memoize_dead_ends = true;
    // Only enabled after a mechanical reachability check proves that free
    // rotations can reset the notation context for every abstract paid move.
    bool quotient_free_rotations = true;
    // Designed for Cross / XCross solving: allows an initial y / y2 / y' (4
    // orientations) or full 24-orientation (x / y / z) pre-rotation before the
    // first turn only, without enabling mid-solve rotations unless rotations
    // are also in allowed_moves.
    PatternPreRotation pre_rotation = PatternPreRotation::None;
    bool pre_rotate_y = false;
    // When true, the terminal holding frame must place the initial physical D
    // center (logical_face(pattern.frame, Face::D)) back on physical Face::D
    // upon completion (e.g. an initial x/z pre-rotation combined with wide/slice
    // turns r/l/f/b/M/S that bring the Cross center onto physical D at the end).
    // Formulas end with a turn: rotating the cube upright afterwards does not
    // count, and optimality is meant among formulas of this form.
    bool require_d_on_d = false;
    // Optional fine-grained usage limits (-1 means unlimited; 0 forbids).
    int max_rotations = -1;
    std::array<int, 18> max_symbol_uses{-1, -1, -1, -1, -1, -1, -1, -1, -1,
                                        -1, -1, -1, -1, -1, -1, -1, -1, -1};
    PatternHeuristic heuristic = PatternHeuristic::Standard;
    std::function<bool()> cancelled;
};

struct PatternSolution {
    std::vector<Move> moves;
    int turn_cost = 0;
    int rotations = 0;
    int residual_u = 0;
    PatternState terminal;
    bool verified = false;
    // All shorter admissible depths were ruled out by lower bounds or complete
    // enumeration. Only results at that first proven depth carry the mark.
    bool optimality_proven = false;
};

struct PatternProgress {
    std::uint64_t nodes = 0;
    int depth = 0;
    std::size_t results = 0;
    std::chrono::milliseconds elapsed{};
    bool preparing = false;
    // Exactly one forced event at the beginning of each enumerated depth.
    bool depth_started = false;
};

struct PatternReport {
    std::vector<PatternSolution> solutions;
    std::size_t results = 0;
    PatternStop stop = PatternStop::Exhausted;
    std::string message;
    std::uint64_t nodes = 0;
    int completed_depth = -1;
    std::chrono::milliseconds elapsed{}, preparation_time{};
    std::size_t pruning_entries = 0;
    bool root_u_symmetric = false;
    bool free_rotation_quotient = false;
    // For a finite maximum: all canonical paths through that depth. With an
    // unlimited request, this is returned only for a finitely proved case
    // (already at a goal, no paid actions, or unreachable abstraction).
    [[nodiscard]] bool exhausted() const noexcept { return stop == PatternStop::Exhausted; }
};

using PatternSolutionCallback = std::function<void(const PatternSolution&)>;
using PatternProgressCallback = std::function<void(const PatternProgress&)>;

// Logical face whose turns form the modulo-U goal orbit of a request.
[[nodiscard]] PatternState pattern_start(const PatternRequest&);
[[nodiscard]] Face modulo_face(const PatternRequest&) noexcept;
[[nodiscard]] PatternReport enumerate_pattern(const PatternRequest&,
    PatternSolutionCallback on_solution = {}, PatternProgressCallback on_progress = {});
[[nodiscard]] Validation verify_pattern_solution(const PatternRequest&, const PatternSolution&);
[[nodiscard]] bool violates_alternating_triple(std::span<const Move>, Move next) noexcept;
// Equivalence only under adjacent swaps of commuting physical transformations;
// never reduces a word to its final cube state or changes the returned word.
[[nodiscard]] std::string commuting_key(std::span<const Move>);
[[nodiscard]] std::string_view pattern_stop_name(PatternStop) noexcept;

} // namespace cube
