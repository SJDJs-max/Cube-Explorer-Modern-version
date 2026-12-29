// Two-phase and optimal search with slice turns, quarter-turn counting and
// center orientations. Follows Search.pas / CordCube.pas (GPL-3.0): the same
// subgroup, coordinates and three-axis bounds, with tables built per metric.
#include "cube/metric_solver.hpp"
#include "cube/runtime_config.hpp"
#include "cube/symmetry.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_set>

namespace cube {
namespace {
using Clock = std::chrono::steady_clock;
using Centers = std::array<std::uint8_t, 6>;

constexpr int kTwist = 2187, kFlip = 2048, kSlice = 495, kPerm8 = 40320, kSlicePerm = 24;
constexpr int kFlipSliceClasses = 64430, kCornerClasses = 2768;
constexpr int kSyms = 16;            // symmetries keeping the UD axis
constexpr int kTurns = 45;           // 3 axes x 15 combined turns of both opposite layers
constexpr int kNoAxis = 3;

// ---- Coordinates ---------------------------------------------------------
template <int First, int Count, std::size_t N> int rank_perm(const std::array<std::uint8_t, N>& p) noexcept {
    static_assert(First + Count <= int(N));
    int rank = 0;
    for (int i = 0; i < Count; ++i) {
        int smaller = 0;
        for (int j = Count - 1; j > i; --j) smaller += p[First + j] < p[First + i];
        rank = rank * (Count - i) + smaller;
    }
    return rank;
}
template <int First, int Count, std::size_t N> void set_perm(std::array<std::uint8_t, N>& p, int rank) noexcept {
    static_assert(First + Count <= int(N));
    std::array<int, Count> digits{};
    for (int i = Count - 1; i >= 0; --i) { digits[i] = rank % (Count - i); rank /= Count - i; }
    unsigned free = (1u << Count) - 1;
    for (int i = 0; i < Count; ++i) {
        unsigned rest = free;
        for (int k = 0; k < digits[i]; ++k) rest &= rest - 1;
        const int value = std::countr_zero(rest);
        p[First + i] = static_cast<std::uint8_t>(First + value);
        free &= ~(1u << value);
    }
}
int twist_of(const CubieState& c) noexcept {
    int x = 0;
    for (int i = 0; i < 7; ++i) x = 3 * x + c.co[i];
    return x;
}
void set_twist(CubieState& c, int x) noexcept {
    int sum = 0;
    for (int i = 6; i >= 0; --i) { c.co[i] = static_cast<std::uint8_t>(x % 3); sum += c.co[i]; x /= 3; }
    c.co[7] = static_cast<std::uint8_t>((3 - sum % 3) % 3);
}
constexpr int choose(int n, int k) noexcept {
    if (k < 0 || n < k) return 0;
    int r = 1;
    for (int i = 1; i <= k; ++i) r = r * (n - i + 1) / i;
    return r;
}
// Positions of the four middle-layer edges (0 when home) and all edge flips.
int flip_slice_of(const CubieState& c) noexcept {
    int slice = 0, k = 3, flip = 0;
    for (int n = 11; k >= 0; --n) {
        if (c.ep[n] >= 8) --k;
        else slice += choose(n, k);
    }
    for (int i = 0; i < 11; ++i) flip = 2 * flip + c.eo[i];
    return slice * kFlip + flip;
}
void set_flip_slice(CubieState& c, int x) noexcept {
    int slice = x / kFlip, flip = x % kFlip, sum = 0;
    std::array<bool, 12> middle{};
    for (int n = 11, k = 3; k >= 0; --n) {
        const int v = choose(n, k);
        if (slice < v) { --k; middle[n] = true; }
        else slice -= v;
    }
    std::uint8_t outer = 0, inner = 8;
    for (int i = 0; i < 12; ++i) c.ep[i] = middle[i] ? inner++ : outer++;
    for (int i = 10; i >= 0; --i) { c.eo[i] = flip & 1; sum += c.eo[i]; flip >>= 1; }
    c.eo[11] = static_cast<std::uint8_t>(sum & 1);
}

// ---- Turns ---------------------------------------------------------------
// One element U^a D^b of an axis (R^a L^b, F^a B^b), written in its cheapest
// way as slice^c U^a' D^b'. Searching whole axis turns, never two in a row on
// one axis, visits each sequence of commuting layers exactly once.
struct Turn {
    int cost = 0;
    std::array<std::uint8_t, 3> power{}; // slice, first face, second face
    CubieState delta;
    Centers centers{};
};
constexpr std::string_view kSliceNames = "EMS"; // E = U D', M = R L', S = F' B seen from the centers
constexpr int turn_index(int axis, int a, int b) noexcept { return axis * 15 + a * 4 + b - 1; }

struct TurnSet {
    std::array<Turn, kTurns> turns;
    std::vector<int> units, phase2;                               // cost-one turns; turns inside the subgroup
    std::array<std::array<std::uint8_t, kTurns>, 48> conjugated{}; // S t S^-1
    std::array<std::array<std::uint8_t, kSyms>, kSyms> product{};
    bool quarter;
    // Physical token that performs a logical turn in a given holding.
    std::array<std::array<Move, 27>, 24> token{};

    explicit TurnSet(TurnMetric metric) {
        quarter = metric == TurnMetric::Quarter || metric == TurnMetric::QuarterSlice;
        const auto cost = [this](int p) { return p == 0 ? 0 : quarter && p == 2 ? 2 : 1; };
        for (int axis = 0; axis < 3; ++axis) {
            const Move slice{kSliceNames[axis], 1};
            const int drift = move_transform(0, slice).center_delta[axis]; // turns of the first face per slice
            for (int a = 0; a < 4; ++a) for (int b = 0; b < 4; ++b) {
                if (!a && !b) continue;
                auto& t = turns[turn_index(axis, a, b)];
                t.cost = std::numeric_limits<int>::max();
                for (int c = 0; c < (allows_slices(metric) ? 4 : 1); ++c) {
                    const int first = (a + 4 - drift * c % 4) % 4, second = (b + drift * c) % 4;
                    const int total = cost(c) + cost(first) + cost(second);
                    if (total >= t.cost) continue;
                    t.cost = total;
                    t.power = {std::uint8_t(c), std::uint8_t(first), std::uint8_t(second)};
                }
                if (a) t.delta = outer_move(static_cast<Face>(axis), a);
                if (b) t.delta = compose(t.delta, outer_move(static_cast<Face>(axis + 3), b));
                t.centers[axis] = std::uint8_t(a);
                t.centers[axis + 3] = std::uint8_t(b);
            }
        }
        for (int t = 0; t < kTurns; ++t) {
            if (turns[t].cost == 1) units.push_back(t);
            if (t < 15 || (turns[t].centers[t / 15] % 2 == 0 && turns[t].centers[t / 15 + 3] % 2 == 0))
                phase2.push_back(t);
        }
        for (int a = 0; a < kSyms; ++a) for (int b = 0; b < kSyms; ++b)
            product[a][b] = std::uint8_t(multiply_symmetry(a, b));
        for (int s = 0; s < 48; ++s) for (int t = 0; t < kTurns; ++t) {
            const auto moved = conjugate_cubie(turns[t].delta, s);
            const auto it = std::ranges::find(turns, moved, &Turn::delta);
            if (it == turns.end()) throw std::logic_error("Symmetry leaves the turn set");
            conjugated[s][t] = std::uint8_t(it - turns.begin());
        }
        for (int frame = 0; frame < 24; ++frame) for (int g = 0; g < 27; ++g) {
            const Move logical{g < 18 ? face_names[g / 3] : kSliceNames[g / 3 - 6], std::uint8_t(g % 3 + 1)};
            const auto& wanted = move_transform(0, logical).delta;
            for (char symbol : std::string_view(g < 18 ? "URFDLB" : "EMS")) for (std::uint8_t p = 1; p < 4; ++p)
                if (move_transform(std::uint8_t(frame), Move{symbol, p}).delta == wanted) token[frame][g] = {symbol, p};
        }
    }
};

// ---- Exact distance tables -----------------------------------------------
class Nibbles {
    std::vector<std::uint8_t> data_;
public:
    Nibbles() = default;
    explicit Nibbles(const std::vector<std::uint8_t>& values) : data_((values.size() + 1) / 2) {
        for (std::size_t i = 0; i < values.size(); ++i) {
            // Unreachable combinations (wrong parity) keep the largest bound.
            const auto v = std::min<std::uint8_t>(values[i], 15);
            data_[i / 2] |= std::uint8_t(v << (i % 2 * 4));
        }
    }
    int operator[](std::size_t i) const noexcept { return data_[i / 2] >> (i % 2 * 4) & 15; }
};

template <class F> void parallel_chunks(int count, int step, F&& body) {
    std::atomic<int> next{0};
    std::exception_ptr error;
    std::atomic<bool> failed{false};
    {
        std::vector<std::jthread> pool;
        const auto workers = recommended_worker_count(true);
        for (std::size_t w = 0; w < workers; ++w) pool.emplace_back([&] {
            try {
                apply_worker_thread_priority();
                for (int begin; !failed.load() && (begin = next.fetch_add(step)) < count;)
                    body(begin, std::min(begin + step, count));
            } catch (...) {
                if (!failed.exchange(true)) error = std::current_exception();
            }
        });
    }
    if (error) std::rethrow_exception(error);
}

// A coordinate reduced by the 16 symmetries: raw -> (class << 4 | symmetry
// taking the state to the representative), plus the moves of representatives.
struct ReducedCoordinate {
    std::vector<std::uint32_t> of_raw;
    std::vector<std::array<std::uint32_t, kTurns>> move;
    std::vector<std::uint16_t> stabilizer;

    template <class Set, class Get>
    void build(int raw_count, int class_count, const TurnSet& set, Set set_raw, Get get_raw) {
        constexpr auto unset = std::numeric_limits<std::uint32_t>::max();
        of_raw.assign(std::size_t(raw_count), unset);
        std::vector<CubieState> representatives;
        for (int raw = 0; raw < raw_count; ++raw) {
            if (of_raw[raw] != unset) continue;
            CubieState c;
            set_raw(c, raw);
            std::uint16_t fixed = 0;
            for (int s = 0; s < kSyms; ++s) {
                const int image = get_raw(conjugate_cubie(c, s));
                if (image == raw) fixed |= std::uint16_t(1u << s);
                if (of_raw[image] == unset)
                    of_raw[image] = std::uint32_t(representatives.size()) << 4 | std::uint32_t(inverse_symmetry(s));
            }
            representatives.push_back(c);
            stabilizer.push_back(fixed);
        }
        if (int(representatives.size()) != class_count) throw std::logic_error("Unexpected symmetry class count");
        move.resize(representatives.size());
        parallel_chunks(class_count, 256, [&](int begin, int end) {
            for (int c = begin; c < end; ++c) for (int t = 0; t < kTurns; ++t)
                move[c][t] = of_raw[get_raw(compose(representatives[c], set.turns[t].delta))];
        });
    }
    // Moves an arbitrary (not only representative) state.
    std::uint32_t apply(std::uint32_t state, int turn, const TurnSet& set) const noexcept {
        const auto s = state & 15;
        const auto next = move[state >> 4][set.conjugated[s][turn]];
        return (next & ~15u) | set.product[next & 15][s];
    }
};

struct RawCoordinate {
    std::vector<std::array<std::uint16_t, kTurns>> move;
    std::vector<std::array<std::uint16_t, kSyms>> conjugate;
};

struct Step { int turn, cost; };

// Breadth-first distances of (class, raw) from the solved pair. Steps of cost
// two (half turns when counting quarters) come from two layers back.
Nibbles reduced_distances(const ReducedCoordinate& classes, const RawCoordinate& raw, std::span<const Step> steps,
                          std::stop_token stop) {
    const int class_count = int(classes.move.size()), raw_count = int(raw.move.size());
    std::vector<std::uint8_t> dist(std::size_t(class_count) * raw_count, 255);
    dist[0] = 0;
    const auto cell = [&](std::size_t i) { return std::atomic_ref<std::uint8_t>(dist[i]); };
    const bool halves = std::ranges::any_of(steps, [](Step s) { return s.cost == 2; });
    std::size_t known = 1;
    int idle = 0;
    for (int depth = 0; idle < (halves ? 2 : 1) && depth < 40; ++depth) {
        if (stop.stop_requested()) throw std::runtime_error("Two-phase table preparation cancelled");
        const bool backward = known > dist.size() / 8;
        std::atomic<std::size_t> found{0};
        parallel_chunks(class_count, 64, [&](int begin, int end) {
            if (stop.stop_requested()) return;
            std::size_t added = 0;
            const auto mark = [&](std::size_t i, int d) {
                // Another worker may reach the same state; the smaller value stays.
                auto old = cell(i).load(std::memory_order_relaxed);
                while (old > d)
                    if (cell(i).compare_exchange_weak(old, std::uint8_t(d), std::memory_order_relaxed)) {
                        if (old == 255) ++added;
                        return;
                    }
            };
            for (int c = begin; c < end; ++c) for (int r = 0; r < raw_count; ++r) {
                const auto here = std::size_t(c) * raw_count + r;
                const int d = cell(here).load(std::memory_order_relaxed);
                if (backward ? d <= depth + 1 : d != depth) continue;
                for (const auto [turn, cost] : steps) {
                    const auto next = classes.move[c][turn];
                    const int image = raw.conjugate[raw.move[r][turn]][next & 15];
                    const auto there = std::size_t(next >> 4) * raw_count + image;
                    if (backward) {
                        // Steps are closed under inversion, so a neighbour's
                        // distance bounds this one.
                        if (cell(there).load(std::memory_order_relaxed) + cost == depth + 1) {
                            mark(here, depth + 1);
                            break;
                        }
                    } else {
                        mark(there, depth + cost);
                        for (unsigned s = classes.stabilizer[next >> 4] & ~1u; s; s &= s - 1)
                            mark(std::size_t(next >> 4) * raw_count + raw.conjugate[image][std::countr_zero(s)], depth + cost);
                    }
                }
            }
            found.fetch_add(added, std::memory_order_relaxed);
        });
        known += found.load();
        idle = found.load() ? 0 : idle + 1;
    }
    return Nibbles(dist);
}

// The same for a plain product of two small coordinates.
template <class MoveA, class MoveB>
std::vector<std::uint8_t> product_distances(int na, int nb, MoveA&& move_a, MoveB&& move_b, std::span<const Step> steps) {
    std::vector<std::uint8_t> dist(std::size_t(na) * nb, 255);
    std::array<std::vector<std::uint32_t>, 3> layer; // states to expand at depth, depth + 1, depth + 2
    dist[0] = 0;
    layer[0].push_back(0);
    for (int depth = 0; !layer[0].empty() || !layer[1].empty(); ++depth) {
        for (const auto i : layer[0]) {
            if (dist[i] != depth) continue; // reached cheaper meanwhile
            const int a = int(i / nb), b = int(i % nb);
            for (const auto [turn, cost] : steps) {
                const auto j = std::uint32_t(move_a(a, turn)) * std::uint32_t(nb) + std::uint32_t(move_b(b, turn));
                if (dist[j] <= depth + cost) continue;
                dist[j] = std::uint8_t(depth + cost);
                layer[cost].push_back(j);
            }
        }
        layer[0].clear();
        std::rotate(layer.begin(), layer.begin() + 1, layer.end());
    }
    return dist;
}

bool complete_centers_solved(const Centers& c) noexcept {
    return std::ranges::all_of(c, [](int o) { return o == 0; });
}
} // namespace

bool allows_slices(TurnMetric m) noexcept { return m == TurnMetric::FaceSlice || m == TurnMetric::QuarterSlice; }
std::string_view metric_suffix(TurnMetric m) noexcept {
    switch (m) {
    case TurnMetric::Face: return "f";
    case TurnMetric::FaceSlice: return "s";
    case TurnMetric::Quarter: return "q";
    case TurnMetric::QuarterSlice: return "sq";
    }
    return "f";
}
int metric_length(std::span<const Move> moves, TurnMetric metric) noexcept {
    const bool quarter = metric == TurnMetric::Quarter || metric == TurnMetric::QuarterSlice;
    int total = 0;
    for (const auto m : moves)
        if (!m.is_rotation())
            total += (quarter && m.power == 2 ? 2 : 1) * (m.is_slice() && !allows_slices(metric) ? 2 : 1);
    return total;
}

struct MetricSolver::Tables {
    TurnMetric metric;
    TurnSet set;
    ReducedCoordinate flip_slice, corners;
    RawCoordinate twist, edges, side_parity;
    std::vector<std::array<std::uint8_t, kTurns>> slice_move;
    std::array<std::array<std::uint8_t, kTurns>, 256> center_move{};
    Nibbles phase1, phase2, corner_cube, side_flip; // (flip, slice, twist), (corners, edges), (corners, twist), (flip, slice, sides)
    std::vector<std::uint8_t> corner_slice, edge_slice, corner_centers, edge_centers;
    std::array<std::array<std::uint8_t, 3>, 6> axis_face{}; // image of a face when the UD axis search looks along axis a

    Tables(TurnMetric m, const Progress& report, std::stop_token stop) : metric(m), set(m) {
        if (report) report("Building tables for this turn metric");
        const auto pause = [&] {
            if (stop.stop_requested()) throw std::runtime_error("Two-phase table preparation cancelled");
        };
        for (int f = 0; f < 6; ++f) for (int a = 0; a < 3; ++a)
            axis_face[f][a] = std::uint8_t(conjugate_outer_move(f * 3, a * 16) / 3);
        flip_slice.build(kSlice * kFlip, kFlipSliceClasses, set, set_flip_slice, flip_slice_of);
        pause();
        corners.build(kPerm8, kCornerClasses, set, [](CubieState& c, int x) { set_perm<0, 8>(c.cp, x); },
                      [](const CubieState& c) { return rank_perm<0, 8>(c.cp); });
        twist.move.resize(kTwist);
        twist.conjugate.resize(kTwist);
        for (int x = 0; x < kTwist; ++x) {
            CubieState c;
            set_twist(c, x);
            for (int t = 0; t < kTurns; ++t) twist.move[x][t] = std::uint16_t(twist_of(compose(c, set.turns[t].delta)));
            for (int s = 0; s < kSyms; ++s) twist.conjugate[x][s] = std::uint16_t(twist_of(conjugate_cubie(c, s)));
        }
        edges.move.resize(kPerm8);
        edges.conjugate.resize(kPerm8);
        parallel_chunks(kPerm8, 512, [&](int begin, int end) {
            for (int x = begin; x < end; ++x) {
                CubieState c;
                set_perm<0, 8>(c.ep, x);
                for (int t : set.phase2) edges.move[x][t] = std::uint16_t(rank_perm<0, 8>(compose(c, set.turns[t].delta).ep));
                for (int s = 0; s < kSyms; ++s) edges.conjugate[x][s] = std::uint16_t(rank_perm<0, 8>(conjugate_cubie(c, s).ep));
            }
        });
        slice_move.resize(kSlicePerm);
        for (int x = 0; x < kSlicePerm; ++x) {
            CubieState c;
            set_perm<8, 4>(c.ep, x);
            for (int t : set.phase2) slice_move[x][t] = std::uint8_t(rank_perm<8, 4>(compose(c, set.turns[t].delta).ep));
        }
        // Quarter-turn parity of the four side centers (R, F, L, B).
        constexpr std::array<int, 4> sides{1, 2, 4, 5};
        side_parity.move.resize(16);
        side_parity.conjugate.resize(16);
        for (int x = 0; x < 16; ++x) {
            for (int t = 0; t < kTurns; ++t) {
                int y = x;
                for (int i = 0; i < 4; ++i) y ^= (set.turns[t].centers[sides[i]] & 1) << i;
                side_parity.move[x][t] = std::uint16_t(y);
            }
            for (int s = 0; s < kSyms; ++s) {
                int y = 0;
                for (int i = 0; i < 4; ++i) if (x >> i & 1) {
                    const int face = conjugate_outer_move(sides[i] * 3, s) / 3;
                    y |= 1 << (std::ranges::find(sides, face) - sides.begin());
                }
                side_parity.conjugate[x][s] = std::uint16_t(y);
            }
        }
        for (int x = 0; x < 256; ++x) for (int t : set.phase2) {
            auto c = unpack_centers(x);
            for (int f = 0; f < 6; ++f) c[f] = (c[f] + set.turns[t].centers[f]) & 3;
            center_move[x][t] = std::uint8_t(pack_centers(c));
        }
        std::vector<Step> all, inner;
        for (int t : set.units) all.push_back({t, 1});
        // Counting quarters, R2 costs two but its halves leave the subgroup, so
        // phase two needs it as a step of its own.
        for (int t : set.phase2) if (set.turns[t].cost <= (set.quarter ? 2 : 1)) inner.push_back({t, set.turns[t].cost});
        phase1 = reduced_distances(flip_slice, twist, all, stop);
        pause();
        phase2 = reduced_distances(corners, edges, inner, stop);
        pause();
        corner_cube = reduced_distances(corners, twist, all, stop);
        side_flip = reduced_distances(flip_slice, side_parity, all, stop);
        pause();
        const auto raw_corner = [&](int c, int t) { return corner_perm_move(c, t); };
        const auto edge = [&](int e, int t) { return int(edges.move[e][t]); };
        const auto slice = [&](int s, int t) { return int(slice_move[s][t]); };
        const auto center = [&](int c, int t) { return int(center_move[c][t]); };
        corner_perm_moves.resize(kPerm8);
        parallel_chunks(kPerm8, 512, [&](int begin, int end) {
            for (int x = begin; x < end; ++x) {
                CubieState c;
                set_perm<0, 8>(c.cp, x);
                for (int t = 0; t < kTurns; ++t) corner_perm_moves[x][t] = std::uint16_t(rank_perm<0, 8>(compose(c, set.turns[t].delta).cp));
            }
        });
        std::array<std::function<void()>, 4> jobs = {
            [&] { corner_slice = product_distances(kPerm8, kSlicePerm, raw_corner, slice, inner); },
            [&] { edge_slice = product_distances(kPerm8, kSlicePerm, edge, slice, inner); },
            [&] { corner_centers = product_distances(kPerm8, 256, raw_corner, center, inner); },
            [&] { edge_centers = product_distances(kPerm8, 256, edge, center, inner); }};
        parallel_chunks(4, 1, [&](int begin, int) { jobs[begin](); });
        pause();
        if (report) report("Tables ready");
    }

    std::vector<std::array<std::uint16_t, kTurns>> corner_perm_moves;
    int corner_perm_move(int c, int t) const noexcept { return corner_perm_moves[c][t]; }

    // Centers inside the subgroup: U and D free, the sides only by half turns.
    static int pack_centers(const Centers& c) noexcept {
        return c[0] | c[3] << 2 | (c[1] >> 1) << 4 | (c[2] >> 1) << 5 | (c[4] >> 1) << 6 | (c[5] >> 1) << 7;
    }
    static Centers unpack_centers(int x) noexcept {
        const auto side = [x](int bit) { return std::uint8_t((x >> bit & 1) * 2); };
        return {std::uint8_t(x & 3), side(4), side(5), std::uint8_t(x >> 2 & 3), side(6), side(7)};
    }
    static int side_coordinate(const Centers& c) noexcept {
        return (c[1] & 1) | (c[2] & 1) << 1 | (c[4] & 1) << 2 | (c[5] & 1) << 3;
    }
    Centers turned_centers(const Centers& c, int axis) const noexcept {
        Centers out{};
        for (int f = 0; f < 6; ++f) out[axis_face[f][axis]] = c[f];
        return out;
    }

    int phase1_distance(std::uint32_t fs, int tw) const noexcept {
        return phase1[std::size_t(fs >> 4) * kTwist + twist.conjugate[tw][fs & 15]];
    }
    int side_distance(std::uint32_t fs, int sides) const noexcept {
        return side_flip[std::size_t(fs >> 4) * 16 + side_parity.conjugate[sides][fs & 15]];
    }

    // Writes axis turns as physical tokens and undoes the drift of slices.
    std::vector<Move> write(std::span<const int> turns, std::uint8_t frame) const {
        std::vector<Move> out;
        const auto start = frame;
        for (int t : turns) {
            const int axis = t / 15;
            const auto& power = set.turns[t].power;
            for (int part = 0; part < 3; ++part) if (power[part]) {
                const int generator = part == 0 ? 18 + axis * 3 : (axis + (part == 2 ? 3 : 0)) * 3;
                const auto token = set.token[frame][generator + power[part] - 1];
                out.push_back(token);
                frame = move_transform(frame, token).next_frame;
            }
        }
        if (frame != start) {
            const auto back = frame_rotations(frame, start);
            out.insert(out.end(), back.begin(), back.end());
        }
        return out;
    }

    void verify(const CubeState& input, bool centers, std::span<const Move> moves, const CubeState& end, int length) const {
        if (!is_solved(end.cubies) || end.frame != input.frame || (centers && !complete_centers_solved(end.center_ori)) ||
            metric_length(moves, metric) != length || !verify_sequence(input, moves, end))
            throw std::logic_error("Metric solver result failed independent replay");
    }

    // ---- Two-phase search ------------------------------------------------
    struct Shared {
        const CubeState& input;
        bool centers;
        const TwoPhaseOptions& options;
        std::stop_token cancellation;
        const OnSolution& callback;
        Clock::time_point started = Clock::now();
        std::atomic<int> best;
        std::atomic<std::uint64_t> nodes{0};
        std::atomic<TwoPhaseStop> stop{TwoPhaseStop::depth_limit};
        std::mutex mutex;
        TwoPhaseResult result;

        Shared(const CubeState& c, bool oriented, const TwoPhaseOptions& o, std::stop_token s, const OnSolution& cb)
            : input(c), centers(oriented), options(o), cancellation(s), callback(cb), best(o.max_moves + 1) {}
        void halt(TwoPhaseStop reason) {
            auto expected = TwoPhaseStop::depth_limit;
            stop.compare_exchange_strong(expected, reason);
        }
        bool halted(bool check_time) {
            if (stop.load(std::memory_order_relaxed) != TwoPhaseStop::depth_limit) return true;
            if (cancellation.stop_requested()) halt(TwoPhaseStop::cancelled);
            else if (check_time && options.time_limit.count() > 0 && Clock::now() - started >= options.time_limit)
                halt(TwoPhaseStop::time_limit);
            return stop.load(std::memory_order_relaxed) != TwoPhaseStop::depth_limit;
        }
    };

    struct TwoPhase {
        const Tables& t;
        Shared& shared;
        int axis;
        CubieState start;
        Centers centers{};
        std::array<int, 64> path{};
        int length = 0;
        std::uint64_t nodes = 0;

        bool node() {
            if (shared.halted((nodes & 1023) == 0)) return false;
            if (shared.options.node_limit) {
                auto before = shared.nodes.load(std::memory_order_relaxed);
                do {
                    if (before >= shared.options.node_limit) { shared.halt(TwoPhaseStop::node_limit); return false; }
                } while (!shared.nodes.compare_exchange_weak(before, before + 1, std::memory_order_relaxed));
            }
            ++nodes;
            return true;
        }
        int subgroup_distance(std::uint32_t fs, int tw, int sides) const {
            const int d = t.phase1_distance(fs, tw);
            return shared.centers ? std::max(d, t.side_distance(fs, sides)) : d;
        }

        struct Inner { int corners, edges, slice, centers; std::uint32_t sym; };
        int inner_distance(const Inner& s) const {
            int d = std::max<int>(t.corner_slice[s.corners * kSlicePerm + s.slice], t.edge_slice[s.edges * kSlicePerm + s.slice]);
            d = std::max(d, t.phase2[std::size_t(s.sym >> 4) * kPerm8 + t.edges.conjugate[s.edges][s.sym & 15]]);
            if (shared.centers)
                d = std::max<int>({d, t.corner_centers[s.corners * 256 + s.centers], t.edge_centers[s.edges * 256 + s.centers]});
            return d;
        }
        bool phase2(const Inner& s, int remaining, int last_axis) {
            if (remaining == 0) return true; // the distance bound proved it solved
            for (const int m : t.set.phase2) {
                const int cost = t.set.turns[m].cost;
                if (m / 15 == last_axis || cost > remaining) continue;
                if (!node()) return false;
                Inner next{t.corner_perm_moves[s.corners][m], t.edges.move[s.edges][m], t.slice_move[s.slice][m],
                           t.center_move[s.centers][m], t.corners.apply(s.sym, m, t.set)};
                const int d = inner_distance(next);
                // An exact-length search: reaching the goal early was already tried.
                if (d > remaining - cost || (remaining > cost && d == 0)) continue;
                path[length++] = m;
                const bool found = phase2(next, remaining - cost, m / 15);
                if (found) return true;
                --length;
            }
            return false;
        }
        void accept(int first, int total) {
            std::vector<int> turns(path.begin(), path.begin() + length);
            // Back from the searched axis to the real one: S^-1 t S.
            for (int& m : turns) m = t.set.conjugated[inverse_symmetry(axis * 16)][m];
            TwoPhaseSolution solution;
            solution.moves = t.write(turns, shared.input.frame);
            solution.turn_count = total;
            solution.phase1_count = first;
            solution.phase2_count = total - first;
            solution.search_axis = axis;
            solution.final_state = cube::apply(shared.input, solution.moves);
            t.verify(shared.input, shared.centers, solution.moves, solution.final_state, total);
            std::lock_guard lock(shared.mutex);
            if (total >= shared.best.load() || shared.halted(false)) return;
            shared.best.store(total);
            shared.result.solved = true;
            shared.result.solution = solution;
            if (shared.callback) shared.callback(solution);
            if (total <= shared.options.target_moves) shared.halt(TwoPhaseStop::target_reached);
        }
        void finish(int first) {
            const int maximum = shared.best.load(std::memory_order_relaxed) - 1 - first;
            if (maximum < 0) return;
            auto c = start;
            auto ori = centers;
            for (int i = 0; i < length; ++i) {
                c = compose(c, t.set.turns[path[i]].delta);
                for (int f = 0; f < 6; ++f) ori[f] = (ori[f] + t.set.turns[path[i]].centers[f]) & 3;
            }
            Inner s{rank_perm<0, 8>(c.cp), rank_perm<0, 8>(c.ep), rank_perm<8, 4>(c.ep),
                    shared.centers ? pack_centers(ori) : 0, 0};
            s.sym = t.corners.of_raw[s.corners];
            const int prefix = length, last = length ? path[length - 1] / 15 : kNoAxis;
            const int h = inner_distance(s);
            for (int depth = h; depth <= maximum && !shared.halted(false); ++depth) {
                if (first + depth >= shared.best.load(std::memory_order_relaxed)) return;
                if (depth == 0 ? h == 0 : phase2(s, depth, last)) {
                    accept(first, first + depth);
                    length = prefix;
                    return;
                }
                length = prefix;
            }
        }
        void phase1(std::uint32_t fs, int tw, int sides, int remaining, int spent, int last_axis) {
            for (int m = 0; m < kTurns; ++m) {
                const int cost = t.set.turns[m].cost;
                if (m / 15 == last_axis || cost > remaining) continue;
                if (spent + remaining >= shared.best.load(std::memory_order_relaxed) || !node()) return;
                const auto next = t.flip_slice.apply(fs, m, t.set);
                const int next_tw = t.twist.move[tw][m], next_sides = t.side_parity.move[sides][m];
                const int d = subgroup_distance(next, next_tw, next_sides);
                // A prefix that already entered the subgroup is not extended.
                if (d > remaining - cost || (remaining > cost && d == 0)) continue;
                path[length++] = m;
                if (remaining == cost) finish(spent + cost);
                else phase1(next, next_tw, next_sides, remaining - cost, spent + cost, m / 15);
                --length;
                if (shared.halted(false)) return;
            }
        }
        void run() {
            const auto fs = t.flip_slice.of_raw[flip_slice_of(start)];
            const int tw = twist_of(start), sides = side_coordinate(centers);
            const int h = subgroup_distance(fs, tw, sides);
            for (int depth = h; depth <= shared.options.max_phase1_moves && depth < shared.best.load() && !shared.halted(true); ++depth) {
                length = 0;
                if (depth == 0) finish(0);
                else phase1(fs, tw, sides, depth, 0, kNoAxis);
            }
        }
    };

    TwoPhaseResult two_phase(const CubeState& input, bool centers, const TwoPhaseOptions& options, std::stop_token stop,
                             const OnSolution& callback) const {
        Shared shared{input, centers, options, stop, callback};
        shared.result.search_axes = options.use_triple_search ? 3 : 1;
        const auto run_axis = [&](int axis) {
            TwoPhase search{*this, shared, axis, conjugate_cubie(input.cubies, axis * 16), turned_centers(input.center_ori, axis)};
            search.run();
            std::lock_guard lock(shared.mutex);
            shared.result.nodes += search.nodes;
        };
        std::exception_ptr error;
        std::atomic<bool> failed{false};
        const auto guarded = [&](int axis) {
            try { run_axis(axis); }
            catch (...) {
                if (!failed.exchange(true)) error = std::current_exception();
                shared.halt(TwoPhaseStop::cancelled);
            }
        };
        if (!shared.halted(true)) {
            std::vector<std::jthread> pool;
            if (options.use_triple_search) for (int axis : {1, 2}) pool.emplace_back([&, axis] { guarded(axis); });
            guarded(0);
        }
        if (error) std::rethrow_exception(error);
        shared.result.stop_reason = shared.stop.load();
        shared.result.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - shared.started);
        shared.result.message = std::string(to_string(shared.result.stop_reason));
        return shared.result;
    }

    // ---- Optimal search --------------------------------------------------
    struct Node {
        std::array<std::uint32_t, 3> fs{};
        std::array<std::uint16_t, 3> tw{};
        std::array<std::uint8_t, 3> sides{};
        std::uint32_t corners = 0;
    };
    int bound(const Node& n, bool centers) const {
        std::array<int, 3> d{};
        for (int a = 0; a < 3; ++a) d[a] = phase1_distance(n.fs[a], n.tw[a]);
        int h = std::max({d[0], d[1], d[2]});
        // The last turn of a solution keeps one of the three subgroups.
        if (h > 0 && d[0] == d[1] && d[1] == d[2]) ++h;
        h = std::max(h, corner_cube[std::size_t(n.corners >> 4) * kTwist + twist.conjugate[n.tw[0]][n.corners & 15]]);
        if (centers) for (int a = 0; a < 3; ++a) h = std::max(h, side_distance(n.fs[a], n.sides[a]));
        return h;
    }
    // False as soon as one bound exceeds `remaining`.
    bool advance(const Node& n, int m, int remaining, bool centers, Node& out) const {
        std::array<int, 3> d{};
        for (int a = 0; a < 3; ++a) {
            const int k = set.conjugated[a * 16][m];
            out.fs[a] = flip_slice.apply(n.fs[a], k, set);
            out.tw[a] = twist.move[n.tw[a]][k];
            if ((d[a] = phase1_distance(out.fs[a], out.tw[a])) > remaining) return false;
            if (centers) {
                out.sides[a] = std::uint8_t(side_parity.move[n.sides[a]][k]);
                if (side_distance(out.fs[a], out.sides[a]) > remaining) return false;
            }
        }
        if (remaining > 0 && d[0] == remaining && d[1] == remaining && d[2] == remaining) return false;
        out.corners = corners.apply(n.corners, m, set);
        return corner_cube[std::size_t(out.corners >> 4) * kTwist + twist.conjugate[out.tw[0]][out.corners & 15]] <= remaining;
    }

    OptimalResult optimal(const CubeState& input, bool centers, const OptimalOptions& options, std::stop_token stop,
                          const OnProgress& progress) const {
        OptimalResult result;
        const auto started = Clock::now();
        const auto elapsed = [&] { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started); };
        std::unordered_set<std::string> excluded;
        for (const auto& word : options.excluded_solutions) excluded.insert(format_moves(parse_moves(word)));
        int shortest = std::numeric_limits<int>::max(); // any solution met, excluded ones included
        bool fallback = false;
        const auto adopt = [&](std::vector<Move> moves, int length) {
            OptimalSolution s;
            s.final_state = cube::apply(input, moves);
            verify(input, centers, moves, s.final_state, length);
            s.moves = std::move(moves);
            s.turn_count = length;
            return s;
        };
        if (options.initial_solution) {
            const int length = metric_length(*options.initial_solution, metric);
            const auto end = cube::apply(input, *options.initial_solution);
            if (!is_solved(end.cubies) || end.frame != input.frame || (centers && !complete_centers_solved(end.center_ori)))
                throw std::invalid_argument("Optimal candidate failed independent exact replay");
            shortest = length;
            fallback = length <= options.max_moves && !excluded.contains(format_moves(*options.initial_solution));
            if (fallback) { result.solution = adopt(*options.initial_solution, length); result.solved = true; }
        }
        Node root;
        for (int a = 0; a < 3; ++a) {
            const auto c = conjugate_cubie(input.cubies, a * 16);
            root.fs[a] = flip_slice.of_raw[flip_slice_of(c)];
            root.tw[a] = std::uint16_t(twist_of(c));
            root.sides[a] = std::uint8_t(side_coordinate(turned_centers(input.center_ori, a)));
        }
        root.corners = corners.of_raw[rank_perm<0, 8>(input.cubies.cp)];
        result.lower_bound = bound(root, centers);
        const bool odd = twist_parity(input.cubies);

        std::atomic<std::uint64_t> nodes{0};
        std::atomic<int> halt{0}; // OptimalStop + 1
        std::mutex mutex;
        auto last_report = started;
        int current = 0;
        const auto finish = [&](OptimalStop reason) { int none = 0; halt.compare_exchange_strong(none, int(reason) + 1); };
        const auto check = [&] {
            if (halt.load(std::memory_order_relaxed)) return false;
            if (stop.stop_requested()) finish(OptimalStop::cancelled);
            else if (options.time_limit.count() > 0 && elapsed() >= options.time_limit) finish(OptimalStop::time_limit);
            else if (progress) {
                std::unique_lock lock(mutex, std::try_to_lock);
                if (lock.owns_lock() && Clock::now() - last_report >= std::chrono::milliseconds(80)) {
                    last_report = Clock::now();
                    progress({current, result.completed_depth, nodes.load(std::memory_order_relaxed), elapsed()});
                }
            }
            return halt.load(std::memory_order_relaxed) == 0;
        };

        struct Task { Node node; std::array<int, 2> path; int count, left; };
        struct Walker {
            const Tables& t;
            const CubeState& input;
            bool centers;
            std::uint64_t limit, pending = 0;
            std::array<int, 64> path{};
            int length = 0;
            std::atomic<std::uint64_t>& nodes;
            const std::function<bool()>& check;
            const std::function<bool(std::span<const int>)>& solved;
            bool count() {
                if (limit) { // finite budgets run on one worker and stop exactly
                    if (nodes.load(std::memory_order_relaxed) >= limit) return false;
                    nodes.fetch_add(1, std::memory_order_relaxed);
                    return (++pending & 1023) || check();
                }
                if ((++pending & 4095) == 0) { nodes.fetch_add(4096, std::memory_order_relaxed); return check(); }
                return true;
            }
            // Returns false when the whole search has to stop.
            bool walk(const Node& n, int remaining, int last_axis) {
                if (remaining == 0) return solved(std::span(path.data(), length));
                for (int m = 0; m < kTurns; ++m) {
                    const int cost = t.set.turns[m].cost;
                    if (m / 15 == last_axis || cost > remaining) continue;
                    if (!count()) return false;
                    Node next;
                    if (!t.advance(n, m, remaining - cost, centers, next)) continue;
                    path[length++] = m;
                    const bool go_on = walk(next, remaining - cost, m / 15);
                    --length;
                    if (!go_on) return false;
                }
                return true;
            }
        };
        const std::function<bool()> check_fn = check;
        const std::function<bool(std::span<const int>)> solved_fn = [&](std::span<const int> turns) {
            auto c = input.cubies;
            auto ori = input.center_ori;
            for (int m : turns) {
                c = compose(c, set.turns[m].delta);
                for (int f = 0; f < 6; ++f) ori[f] = (ori[f] + set.turns[m].centers[f]) & 3;
            }
            if (!is_solved(c) || (centers && !complete_centers_solved(ori))) return true;
            auto moves = write(turns, input.frame);
            std::lock_guard lock(mutex);
            shortest = std::min(shortest, current);
            if (excluded.contains(format_moves(moves))) return true;
            if (halt.load()) return false;
            result.solution = adopt(std::move(moves), current);
            result.solved = true;
            finish(OptimalStop::found);
            return false;
        };

        const bool parity_fixed = metric == TurnMetric::Quarter;
        for (current = result.lower_bound; current <= options.max_moves && check(); ++current) {
            if (fallback && current >= result.solution.turn_count) { finish(OptimalStop::found); break; }
            if (parity_fixed && (current % 2 != 0) != odd) { result.completed_depth = current; continue; }
            const auto walker = [&] {
                return Walker{*this, input, centers, options.node_limit, 0, {}, 0, nodes, check_fn, solved_fn};
            };
            if (options.node_limit || current < 7) {
                auto w = walker();
                const bool done = w.walk(root, current, kNoAxis);
                if (!options.node_limit) nodes.fetch_add(w.pending & 4095);
                if (!done && !halt.load()) finish(OptimalStop::node_limit);
            } else {
                std::vector<Task> tasks;
                for (int a = 0; a < kTurns; ++a) {
                    Node one;
                    const int left = current - set.turns[a].cost;
                    if (!advance(root, a, left, centers, one)) continue;
                    for (int b = 0; b < kTurns; ++b) {
                        Node two;
                        if (a / 15 == b / 15 || !advance(one, b, left - set.turns[b].cost, centers, two)) continue;
                        tasks.push_back({two, {a, b}, 2, left - set.turns[b].cost});
                    }
                }
                nodes.fetch_add(tasks.size());
                const auto automatic = recommended_worker_count(true);
                const auto workers = std::min<std::size_t>(tasks.size(),
                    options.max_threads > 0 ? std::min<std::size_t>(options.max_threads, automatic) : automatic);
                std::atomic<std::size_t> next{0};
                std::exception_ptr error;
                std::atomic<bool> failed{false};
                {
                    std::vector<std::jthread> pool;
                    for (std::size_t i = 0; i < workers; ++i) pool.emplace_back([&] {
                        auto w = walker();
                        try {
                            apply_worker_thread_priority();
                            for (std::size_t k; !halt.load() && (k = next.fetch_add(1)) < tasks.size();) {
                                const auto& task = tasks[k];
                                std::copy_n(task.path.begin(), task.count, w.path.begin());
                                w.length = task.count;
                                if (!w.walk(task.node, task.left, task.path[1] / 15)) break;
                            }
                        } catch (...) {
                            if (!failed.exchange(true)) error = std::current_exception();
                            finish(OptimalStop::cancelled);
                        }
                        nodes.fetch_add(w.pending & 4095);
                    });
                }
                if (error) std::rethrow_exception(error);
            }
            if (halt.load()) break;
            result.completed_depth = current;
        }
        result.nodes = nodes.load();
        result.elapsed = elapsed();
        const int reason = halt.load();
        result.stop_reason = reason ? static_cast<OptimalStop>(reason - 1) : OptimalStop::depth_limit;
        result.optimality_proven = result.stop_reason == OptimalStop::found && result.solution.turn_count == shortest;
        if (result.stop_reason != OptimalStop::found)
            result.message = result.solved ? "A verified candidate is retained; optimality has not been proved."
                                           : "No new solution was returned within the completed search and limits.";
        return result;
    }
    static bool twist_parity(const CubieState& c) noexcept {
        int p = 0;
        for (int i = 0; i < 8; ++i) for (int j = i + 1; j < 8; ++j) p ^= c.cp[i] > c.cp[j];
        return p;
    }
};

MetricSolver::MetricSolver(TurnMetric metric, Progress progress, std::stop_token stop) : metric_(metric) {
    static std::timed_mutex mutex;
    static std::map<TurnMetric, std::shared_ptr<const Tables>> cache;
    std::unique_lock lock(mutex, std::defer_lock);
    while (!lock.try_lock_for(std::chrono::milliseconds(10)))
        if (stop.stop_requested()) throw std::runtime_error("Two-phase table preparation cancelled");
    if (stop.stop_requested()) throw std::runtime_error("Two-phase table preparation cancelled");
    auto& tables = cache[metric];
    if (!tables) tables = std::make_shared<const Tables>(metric, progress, stop);
    tables_ = tables;
}

TwoPhaseResult MetricSolver::solve(const CubeState& input, bool centers, const TwoPhaseOptions& options,
                                   std::stop_token stop, OnSolution callback) const {
    const auto valid = validate(input);
    int center_sum = 0;
    for (int o : input.center_ori) center_sum += o;
    if (!valid || (centers && center_sum % 2 != int(Tables::twist_parity(input.cubies))) || options.max_moves < 0 ||
        options.max_moves > 60 || options.max_phase1_moves < 0 || options.max_phase1_moves > 40 ||
        options.target_moves < 0 || options.time_limit.count() < 0) {
        TwoPhaseResult result;
        result.stop_reason = TwoPhaseStop::invalid_input;
        result.message = valid ? "Invalid two-phase search limits or center orientations" : valid.message;
        return result;
    }
    return tables_->two_phase(input, centers, options, stop, callback);
}

OptimalResult MetricSolver::solve_optimal(const CubeState& input, bool centers, const OptimalOptions& options,
                                          std::stop_token stop, OnProgress progress) const {
    OptimalResult invalid;
    invalid.stop_reason = OptimalStop::invalid_input;
    int center_sum = 0;
    for (int o : input.center_ori) center_sum += o;
    if (const auto valid = validate(input); !valid) { invalid.message = valid.message; return invalid; }
    if ((centers && center_sum % 2 != int(Tables::twist_parity(input.cubies))) || options.max_moves < 0 ||
        options.max_moves > 60 || options.time_limit.count() < 0 || options.max_threads < 0) {
        invalid.message = "Invalid optimal search limits or center orientations";
        return invalid;
    }
    try { return tables_->optimal(input, centers, options, stop, progress); }
    catch (const std::invalid_argument& error) { invalid.message = error.what(); return invalid; }
}

} // namespace cube
