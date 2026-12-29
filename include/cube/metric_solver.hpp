#pragma once

#include "cube/optimal.hpp"
#include "cube/twophase.hpp"

#include <memory>
#include <span>

namespace cube {

// Turn metrics of the original program: its HTM and QTM builds, each with or
// without "Allow Slice Moves". Whole-cube rotations never count.
enum class TurnMetric {
    Face,         // HTM: any face turn is one move
    FaceSlice,    // HTM + slices: M/E/S by any power are one move
    Quarter,      // QTM: a half turn counts twice
    QuarterSlice, // QTM + slices: a slice half turn counts twice
};

[[nodiscard]] bool allows_slices(TurnMetric) noexcept;
// Original manSep tag: f, s, q or sq.
[[nodiscard]] std::string_view metric_suffix(TurnMetric) noexcept;
[[nodiscard]] int metric_length(std::span<const Move>, TurnMetric) noexcept;

// Two-phase and optimal search for complete cubes in any metric, optionally
// restoring the center orientations as well. TwoPhaseSolver / OptimalSolver
// stay the solvers for plain HTM cubes; this one covers everything the
// original program did with separate slice, QTM and center tables.
//
// Results restore the input's holding: solutions using slices end with the
// whole-cube rotation that undoes their drift, as the original did.
class MetricSolver {
public:
    using Progress = TwoPhaseSolver::Progress;
    using OnSolution = TwoPhaseSolver::OnSolution;
    using OnProgress = OptimalSolver::OnProgress;

    // The pruning tables are built in memory once per metric and process.
    explicit MetricSolver(TurnMetric metric, Progress progress = {}, std::stop_token preparation_stop = {});

    // `oriented_centers` also restores input.center_ori; otherwise it is ignored.
    // Lengths and limits in the options and results are measured in `metric`.
    [[nodiscard]] TwoPhaseResult solve(const CubeState& input, bool oriented_centers,
        const TwoPhaseOptions& options = {}, std::stop_token stop = {}, OnSolution on_solution = {}) const;
    [[nodiscard]] OptimalResult solve_optimal(const CubeState& input, bool oriented_centers,
        const OptimalOptions& options = {}, std::stop_token stop = {}, OnProgress on_progress = {}) const;

    [[nodiscard]] TurnMetric metric() const noexcept { return metric_; }

private:
    struct Tables;
    TurnMetric metric_;
    std::shared_ptr<const Tables> tables_;
};

} // namespace cube
