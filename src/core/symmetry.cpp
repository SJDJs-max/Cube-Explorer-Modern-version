#include "cube/symmetry.hpp"

#include <algorithm>
#include <stdexcept>

namespace cube {
namespace {

CubieState symmetry_multiply_raw(const CubieState &a, const CubieState &b) noexcept {
    CubieState out;
    for (int i = 0; i < 8; ++i) {
        out.cp[i] = a.cp[b.cp[i]];
        const int x = a.co[b.cp[i]], y = b.co[i];
        int o;
        if (x < 3 && y < 3)
            o = (x + y) % 3;
        else if (x < 3)
            o = 3 + (x + y) % 3;
        else if (y < 3)
            o = 3 + (x - y + 3) % 3;
        else
            o = (x - y + 3) % 3;
        out.co[i] = static_cast<std::uint8_t>(o);
    }
    for (int i = 0; i < 12; ++i) {
        out.ep[i] = a.ep[b.ep[i]];
        out.eo[i] = static_cast<std::uint8_t>((a.eo[b.ep[i]] + b.eo[i]) & 1);
    }
    return out;
}

std::array<std::uint8_t, 40> serialize_cubie(const CubieState &c) noexcept {
    std::array<std::uint8_t, 40> key{};
    std::copy(c.cp.begin(), c.cp.end(), key.begin());
    std::copy(c.co.begin(), c.co.end(), key.begin() + 8);
    std::copy(c.ep.begin(), c.ep.end(), key.begin() + 16);
    std::copy(c.eo.begin(), c.eo.end(), key.begin() + 28);
    return key;
}

struct SymmetryTables {
    std::array<CubieState, kSymmetryCount> syms{};
    std::array<std::uint8_t, kSymmetryCount> inv{};
    std::array<std::array<std::uint8_t, kSymmetryCount>, kSymmetryCount> mult{};
    std::array<std::array<std::uint8_t, 18>, kSymmetryCount> move_conj{};

    SymmetryTables() {
        CubieState g_urf3, g_f2, g_u4, g_lr2;
        g_urf3.cp = {0, 4, 5, 1, 3, 7, 6, 2};
        g_urf3.co = {1, 2, 1, 2, 2, 1, 2, 1};
        g_urf3.ep = {1, 8, 5, 9, 3, 11, 7, 10, 0, 4, 6, 2};
        g_urf3.eo = {1, 0, 1, 0, 1, 0, 1, 0, 1, 1, 1, 1};

        g_f2.cp = {5, 4, 7, 6, 1, 0, 3, 2};
        g_f2.ep = {6, 5, 4, 7, 2, 1, 0, 3, 9, 8, 11, 10};

        g_u4.cp = {3, 0, 1, 2, 7, 4, 5, 6};
        g_u4.ep = {3, 0, 1, 2, 7, 4, 5, 6, 11, 8, 9, 10};
        g_u4.eo = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1};

        g_lr2.cp = {1, 0, 3, 2, 5, 4, 7, 6};
        g_lr2.co.fill(3);
        g_lr2.ep = {2, 1, 0, 3, 6, 5, 4, 7, 9, 8, 11, 10};

        CubieState cur;
        int idx = 0;
        for (int urf3 = 0; urf3 < 3; ++urf3) {
            for (int f2 = 0; f2 < 2; ++f2) {
                for (int u4 = 0; u4 < 4; ++u4) {
                    for (int lr2 = 0; lr2 < 2; ++lr2) {
                        syms[idx++] = cur;
                        cur = symmetry_multiply_raw(cur, g_lr2);
                    }
                    cur = symmetry_multiply_raw(cur, g_u4);
                }
                cur = symmetry_multiply_raw(cur, g_f2);
            }
            cur = symmetry_multiply_raw(cur, g_urf3);
        }
        if (cur != CubieState{})
            throw std::logic_error("48-symmetry generators failed closure");

        for (int a = 0; a < kSymmetryCount; ++a) {
            bool found_inv = false;
            for (int b = 0; b < kSymmetryCount; ++b) {
                const auto prod = symmetry_multiply_raw(syms[a], syms[b]);
                const auto it = std::find(syms.begin(), syms.end(), prod);
                if (it == syms.end())
                    throw std::logic_error("48-symmetry group is not closed");
                mult[a][b] = static_cast<std::uint8_t>(it - syms.begin());
                if (prod == CubieState{}) {
                    inv[a] = static_cast<std::uint8_t>(b);
                    found_inv = true;
                }
            }
            if (!found_inv)
                throw std::logic_error("48-symmetry element lacks inverse");
        }

        std::array<CubieState, 18> om{};
        for (int m = 0; m < 18; ++m)
            om[m] = outer_move(static_cast<Face>(m / 3), m % 3 + 1);

        for (int s = 0; s < kSymmetryCount; ++s) {
            for (int m = 0; m < 18; ++m) {
                const auto conj = symmetry_multiply_raw(symmetry_multiply_raw(syms[s], om[m]), syms[inv[s]]);
                const auto it = std::find(om.begin(), om.end(), conj);
                if (it == om.end())
                    throw std::logic_error("Symmetry conjugation does not preserve 18 outer moves");
                move_conj[s][m] = static_cast<std::uint8_t>(it - om.begin());
            }
        }
    }
};

const SymmetryTables &tables() {
    static const SymmetryTables instance;
    return instance;
}

int check_sym(int s) {
    if (s < 0 || s >= kSymmetryCount)
        throw std::out_of_range("Symmetry index must be in 0..47");
    return s;
}

} // namespace

const CubieState &symmetry_cubie(int sym_index) {
    return tables().syms[check_sym(sym_index)];
}

CubieState conjugate_cubie(const CubieState &state, int sym_index) noexcept {
    const int s = (sym_index >= 0 && sym_index < kSymmetryCount) ? sym_index : 0;
    const auto &t = tables();
    return symmetry_multiply_raw(symmetry_multiply_raw(t.syms[s], state), t.syms[t.inv[s]]);
}

int conjugate_outer_move(int outer_move_index, int sym_index) noexcept {
    if (outer_move_index < 0 || outer_move_index >= 18 || sym_index < 0 || sym_index >= kSymmetryCount)
        return outer_move_index;
    return tables().move_conj[sym_index][outer_move_index];
}

std::vector<Move> conjugate_moves(std::span<const Move> moves, std::uint8_t frame, int sym_index) {
    const int s = check_sym(sym_index);
    const auto &t = tables();
    std::vector<Move> out;
    out.reserve(moves.size());
    // Every action is a turn seen from some face: wide turns from their own,
    // slices like L, D and F, whole-cube rotations like R, U and F.
    constexpr std::string_view faces = "URFDLB", wide = "urfdlb";
    const auto turned = [&](Face face, std::uint8_t power) {
        const int logical = static_cast<int>(logical_face(frame, face)) * 3 + (power - 1);
        const int mapped = t.move_conj[s][logical];
        return std::pair{static_cast<int>(physical_face(frame, static_cast<Face>(mapped / 3))),
                         static_cast<std::uint8_t>(mapped % 3 + 1)};
    };
    for (const auto m : moves) {
        (void)move_index(m); // validates the token
        if (const auto pos = faces.find(m.symbol); pos != std::string_view::npos) {
            const auto [face, power] = turned(static_cast<Face>(pos), m.power);
            out.push_back({faces[face], power});
        } else if (const auto lower = wide.find(m.symbol); lower != std::string_view::npos) {
            const auto [face, power] = turned(static_cast<Face>(lower), m.power);
            out.push_back({wide[face], power});
        } else {
            // Named by axis (UD, RL, FB); `reference` is the face they follow.
            const std::string_view names = m.is_slice() ? "EMS" : "yxz";
            const std::array<Face, 3> reference = m.is_slice() ? std::array{Face::D, Face::L, Face::F}
                                                               : std::array{Face::U, Face::R, Face::F};
            auto [face, power] = turned(reference[names.find(m.symbol)], m.power);
            const int axis = face % 3;
            if (static_cast<int>(reference[axis]) != face) power = static_cast<std::uint8_t>(4 - power);
            out.push_back({names[axis], power});
        }
    }
    return out;
}

CubeState conjugate_cube(const CubeState &state, int sym_index) noexcept {
    auto out = state;
    out.cubies = conjugate_cubie(state.cubies, sym_index);
    for (int f = 0; f < 6; ++f) {
        // A reflection turns clockwise twists into counterclockwise ones.
        const int image = conjugate_outer_move(f * 3, sym_index);
        const int twist = state.center_ori[f];
        out.center_ori[image / 3] = static_cast<std::uint8_t>(image % 3 == 0 ? twist : (4 - twist) % 4);
    }
    return out;
}

CubeState inverse_cube(const CubeState &state) noexcept {
    auto out = state;
    out.cubies = inverse(state.cubies);
    for (auto &twist : out.center_ori)
        twist = static_cast<std::uint8_t>((4 - twist) % 4);
    return out;
}

std::uint64_t symmetry_mask(const CubieState &state) noexcept {
    std::uint64_t mask = 0;
    for (int s = 0; s < kSymmetryCount; ++s)
        if (conjugate_cubie(state, s) == state)
            mask |= (std::uint64_t{1} << s);
    return mask;
}

std::uint64_t antisymmetry_mask(const CubieState &state) noexcept {
    const CubieState inv = inverse(state);
    std::uint64_t mask = 0;
    for (int s = 0; s < kSymmetryCount; ++s)
        if (conjugate_cubie(state, s) == inv)
            mask |= (std::uint64_t{1} << s);
    return mask;
}

bool is_self_inverse(const CubieState &state) noexcept {
    return inverse(state) == state;
}

std::array<std::uint8_t, 40> canonical_isomorphism_key(const CubieState &state,
                                                       bool include_inverse) noexcept {
    auto best = serialize_cubie(state);
    for (int s = 1; s < kSymmetryCount; ++s) {
        const auto candidate = serialize_cubie(conjugate_cubie(state, s));
        if (candidate < best)
            best = candidate;
    }
    if (include_inverse) {
        const CubieState inv = inverse(state);
        for (int s = 0; s < kSymmetryCount; ++s) {
            const auto candidate = serialize_cubie(conjugate_cubie(inv, s));
            if (candidate < best)
                best = candidate;
        }
    }
    return best;
}

std::array<std::uint8_t, 46> isomorphism_key(const CubeState &state, bool centers, bool include_inverse) noexcept {
    std::array<std::uint8_t, 46> best{};
    if (!centers) {
        const auto key = canonical_isomorphism_key(state.cubies, include_inverse);
        std::copy(key.begin(), key.end(), best.begin());
        best[40] = 4; // never equal to a cube whose centers count
        return best;
    }
    best.fill(255);
    const auto consider = [&](const CubeState &c) {
        for (int s = 0; s < kSymmetryCount; ++s) {
            const auto image = conjugate_cube(c, s);
            std::array<std::uint8_t, 46> key{};
            const auto cubies = serialize_cubie(image.cubies);
            std::copy(image.center_ori.begin(), image.center_ori.end(),
                      std::copy(cubies.begin(), cubies.end(), key.begin()));
            best = std::min(best, key);
        }
    };
    consider(state);
    if (include_inverse)
        consider(inverse_cube(state));
    return best;
}

bool is_isomorphic(const CubieState &a, const CubieState &b, bool include_inverse) noexcept {
    return canonical_isomorphism_key(a, include_inverse) ==
           canonical_isomorphism_key(b, include_inverse);
}

int inverse_symmetry(int sym_index) noexcept {
    if (sym_index < 0 || sym_index >= kSymmetryCount)
        return 0;
    return tables().inv[sym_index];
}

int multiply_symmetry(int a, int b) noexcept {
    if (a < 0 || a >= kSymmetryCount || b < 0 || b >= kSymmetryCount)
        return 0;
    return tables().mult[a][b];
}

int canonical_symmetry_orientation(const CubieState &state) noexcept {
    // Score a symmetry mask by prioritizing UD-aligned generators so symmetric
    // patterns align their primary axis with UD and reflection plane with LR.
    auto score_mask = [](std::uint64_t mask) -> std::uint64_t {
        std::uint64_t score = 0;
        // Order-4 around UD (U4 = idx 2), order-2 around UD (idx 4), F2 (idx 8), LR2 reflection (idx 1),
        // URF3 (idx 16)
        if (mask & (std::uint64_t{1} << 2)) score += 1ull << 40;
        if (mask & (std::uint64_t{1} << 4)) score += 1ull << 36;
        if (mask & (std::uint64_t{1} << 8)) score += 1ull << 32;
        if (mask & (std::uint64_t{1} << 1)) score += 1ull << 28;
        if (mask & (std::uint64_t{1} << 16)) score += 1ull << 24;
        // Tie-break on the bit-reversed lower mask so lower-indexed symmetries dominate.
        for (int s = 1; s < 48; ++s)
            if (mask & (std::uint64_t{1} << s))
                score += (1ull << std::min(23, 47 - s) / 2);
        return score;
    };

    const auto base_score = score_mask(symmetry_mask(state));
    std::uint64_t best_score = base_score;
    int best_rot = 0;
    std::array<std::uint8_t, 40> best_key = serialize_cubie(state);

    for (int s = 2; s < kSymmetryCount; s += 2) {
        const CubieState rotated = conjugate_cubie(state, s);
        const std::uint64_t m = symmetry_mask(rotated);
        const std::uint64_t sc = score_mask(m);
        if (sc > best_score) {
            best_score = sc;
            best_rot = s;
            best_key = serialize_cubie(rotated);
        } else if (sc == best_score && best_score > base_score) {
            const auto k = serialize_cubie(rotated);
            if (k < best_key) {
                best_rot = s;
                best_key = k;
            }
        }
    }
    return best_rot;
}

} // namespace cube
