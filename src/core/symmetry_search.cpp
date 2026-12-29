// Migration of SymSearch.pas and the symmetry tables of CubeDefs.pas (GPL-3.0).
#include "cube/symmetry_search.hpp"

#include <algorithm>
#include <bit>
#include <set>
#include <stdexcept>

namespace cube {
namespace {
constexpr std::array<SymmetryType, 33> kTypes = {{
    {"Oh", 281474976710655, "4"}, {"O", 93824992236885, "4"}, {"Td", 168884986026393, "4"},
    {"D3d", 39621677884425, "16"}, {"Th", 56294995342131, "24"}, {"C3v", 38655295497, "48"},
    {"T", 18764998447377, "72"}, {"D4h", 65535, "128"}, {"D3", 4402408653825, "432"}, {"D4", 21845, "512"},
    {"D2d (face)", 39321, "512"}, {"C4v", 255, "1024"}, {"C4h", 43605, "1536"}, {"D2h (edge)", 26265, "2048"},
    {"D2d (edge)", 52275, "3072"}, {"S6", 35189204000769, "7776"}, {"D2h (face)", 13107, "12288"},
    {"C2v (a1)", 153, "65536"}, {"C2v (b)", 1665, "98304"}, {"C2h (b)", 9225, "98304"},
    {"D2 (edge)", 17425, "98304"}, {"C4", 85, "147,456"}, {"D2 (face)", 4369, "294,912"},
    {"S4", 34833, "442,368"}, {"C2h (a)", 8721, "589,824"}, {"C2v (a2)", 51, "1,179,648"},
    {"C3", 4295032833, "3,779,136"}, {"Cs (b)", 129, "424,673,280"}, {"C2 (b)", 1025, "2,548,039,680"},
    {"C2 (a)", 17, "15,288,238,080"}, {"Cs (a)", 513, "18,345,885,696"}, {"Ci", 8193, "45,864,714,240"},
    {"C1", 1, "4.3252*10^19"}}};
// Two subgroups lie differently inside their parent than the representative.
constexpr std::uint64_t kCsaTurned = 3, kCsbTurned = 9;
constexpr int kCsaIndex = 33, kCsbIndex = 34;

struct Piece { int id = -1, orientation = 0; };
template <std::size_t N> using Pieces = std::array<Piece, N>;

// Corner orientations 3..5 are mirrored ones, see symmetry_cubie().
int add_corner(int a, int b) noexcept {
    if (a < 3 && b < 3) return (a + b) % 3;
    if (a < 3) return 3 + (a + b) % 3;
    if (b < 3) return 3 + (a - b + 3) % 3;
    return (a - b + 3) % 3;
}
int inverse_corner(int o) noexcept { return o < 3 ? (3 - o) % 3 : o; }

struct Stopped { SymmetrySearchStop reason; };

struct Search {
    const SymmetrySearchRequest& request;
    SymmetrySearchReport& report;
    SymmetrySolutionCallback& found;
    SymmetryProgressCallback& progress;
    std::stop_token stop;
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now(), reported = started;
    SymmetryConstraint rule;
    std::vector<int> elements, normalizer;
    Pieces<8> corners;
    Pieces<12> edges;
    std::array<bool, 8> corner_used{};
    std::array<bool, 12> edge_used{};
    std::set<std::array<std::uint8_t, 40>> corner_seen, seen;
    int most_colors = 6;

    Search(const SymmetrySearchRequest& r, SymmetrySearchReport& out, SymmetrySolutionCallback& f,
           SymmetryProgressCallback& p, std::stop_token s)
        : request(r), report(out), found(f), progress(p), stop(s), rule(closed(r.constraint)) {
        for (int i = 0; i < kSymmetryCount; ++i)
            if ((rule.symmetries | rule.antisymmetries) >> i & 1) elements.push_back(i);
        // Symmetries that map the constraint to itself: conjugating a solution
        // with one of them gives a solution again.
        for (int s = 0; s < kSymmetryCount; ++s) {
            const auto image = [s](std::uint64_t set) {
                std::uint64_t out = 0;
                for (int i = 0; i < kSymmetryCount; ++i)
                    if (set >> i & 1) out |= std::uint64_t{1} << multiply_symmetry(multiply_symmetry(s, i), inverse_symmetry(s));
                return out;
            };
            if (image(rule.symmetries) == rule.symmetries && image(rule.antisymmetries) == rule.antisymmetries)
                normalizer.push_back(s);
        }
        for (most_colors = 6; most_colors > 1 && !request.color_counts[most_colors - 1];) --most_colors;
    }
    void node() {
        if ((++report.nodes & 255) != 0) return;
        if (stop.stop_requested()) throw Stopped{SymmetrySearchStop::Cancelled};
        const auto now = std::chrono::steady_clock::now();
        if (progress && now - reported >= std::chrono::milliseconds(100)) {
            reported = now;
            report.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - started);
            progress(report);
        }
    }
    // Colors showing on each face; wrong counts can only grow.
    bool colors_fit(bool complete) const {
        std::array<unsigned, 6> shown{1, 2, 4, 8, 16, 32};
        for (int p = 0; p < 8; ++p) if (corners[p].id >= 0) for (int n = 0; n < 3; ++n)
            shown[corner_facelets[p][(n + corners[p].orientation) % 3] / 9] |= 1u << corner_facelets[corners[p].id][n] / 9;
        for (int p = 0; p < 12; ++p) if (edges[p].id >= 0) for (int n = 0; n < 2; ++n)
            shown[edge_facelets[p][(n + edges[p].orientation) % 2] / 9] |= 1u << edge_facelets[edges[p].id][n] / 9;
        return std::ranges::all_of(shown, [&](unsigned s) {
            const int n = std::popcount(s);
            return complete ? request.color_counts[n - 1] : n <= most_colors;
        });
    }
    // Places every piece that the constraint derives from the one at `place`.
    // (A S A^-1)(A(p)) = A(S(p)); the anti case uses the inverse of S.
    template <std::size_t N, class Orient>
    bool propagate(Pieces<N>& pieces, std::array<bool, N>& used, int place, std::uint32_t& placed, Orient orient) const {
        for (int s : elements) {
            const bool anti = rule.antisymmetries >> s & 1;
            for (const bool inverse : {true, false}) {
                if (inverse ? !anti : !(rule.symmetries >> s & 1)) continue;
                const auto [to, piece] = orient(s, inverse, place, pieces[place]);
                auto& target = pieces[to];
                if (target.id < 0 && !used[piece.id]) {
                    target = piece;
                    used[piece.id] = true;
                    placed |= 1u << to;
                } else if (target.id != piece.id || target.orientation != piece.orientation) return false;
            }
        }
        return true;
    }
    template <std::size_t N> static void undo(Pieces<N>& pieces, std::array<bool, N>& used, std::uint32_t placed) {
        for (; placed; placed &= placed - 1) {
            auto& p = pieces[std::countr_zero(placed)];
            used[p.id] = false;
            p = {};
        }
    }
    CubieState state(bool with_edges) const {
        CubieState c;
        for (int i = 0; i < 8; ++i) { c.cp[i] = std::uint8_t(corners[i].id); c.co[i] = std::uint8_t(corners[i].orientation); }
        if (with_edges) for (int i = 0; i < 12; ++i) { c.ep[i] = std::uint8_t(edges[i].id); c.eo[i] = std::uint8_t(edges[i].orientation); }
        return c;
    }
    static std::array<std::uint8_t, 40> bytes(const CubieState& c) {
        std::array<std::uint8_t, 40> key{};
        auto at = std::ranges::copy(c.cp, key.begin()).out;
        at = std::ranges::copy(c.co, at).out;
        at = std::ranges::copy(c.ep, at).out;
        std::ranges::copy(c.eo, at);
        return key;
    }
    void set_corners() {
        const auto open = std::ranges::find(corners, -1, &Piece::id);
        if (open == corners.end()) { corners_done(); return; }
        const int place = int(open - corners.begin());
        const bool fixed = request.part == CubePart::Edges;
        for (int id = 0; id < 8; ++id) {
            if (corner_used[id] || (fixed && id != place)) continue;
            for (int o = 0; o < (fixed ? 1 : 3); ++o) {
                node();
                corners[place] = {id, o};
                corner_used[id] = true;
                std::uint32_t placed = 1u << place;
                const bool ok = propagate(corners, corner_used, place, placed, [](int s, bool inverse, int p, Piece here) {
                    const auto& a = symmetry_cubie(s);
                    const auto& back = symmetry_cubie(inverse_symmetry(s));
                    const int to = a.cp[inverse ? here.id : p], from = inverse ? p : here.id;
                    const int turn = inverse ? inverse_corner(here.orientation) : here.orientation;
                    return std::pair{to, Piece{a.cp[from], add_corner(add_corner(a.co[from], turn), back.co[to])}};
                });
                if (ok && colors_fit(false)) set_corners();
                undo(corners, corner_used, placed);
            }
        }
    }
    void corners_done() {
        int twist = 0;
        for (const auto& p : corners) twist += p.orientation;
        if (twist % 3) return;
        if (!request.allow_isomorphic) {
            // Equivalent corners would only repeat equivalent cubes.
            const auto c = state(false);
            auto key = bytes(c);
            for (int s : normalizer) key = std::min(key, bytes(conjugate_cubie(c, s)));
            if (!corner_seen.insert(key).second) return;
        }
        set_edges();
    }
    void set_edges() {
        const auto open = std::ranges::find(edges, -1, &Piece::id);
        if (open == edges.end()) { edges_done(); return; }
        const int place = int(open - edges.begin());
        const bool fixed = request.part == CubePart::Corners;
        for (int id = 0; id < 12; ++id) {
            if (edge_used[id] || (fixed && id != place)) continue;
            for (int o = 0; o < (fixed ? 1 : 2); ++o) {
                node();
                edges[place] = {id, o};
                edge_used[id] = true;
                std::uint32_t placed = 1u << place;
                const bool ok = propagate(edges, edge_used, place, placed, [](int s, bool inverse, int p, Piece here) {
                    const auto& a = symmetry_cubie(s);
                    const auto& back = symmetry_cubie(inverse_symmetry(s));
                    const int to = a.ep[inverse ? here.id : p], from = inverse ? p : here.id;
                    return std::pair{to, Piece{a.ep[from], (a.eo[from] + here.orientation + back.eo[to]) & 1}};
                });
                if (ok && colors_fit(false)) set_edges();
                undo(edges, edge_used, placed);
            }
        }
    }
    bool continues_across_edges(const CubieState& c) const {
        CubeState cube;
        cube.cubies = c;
        const auto raw = to_facelets(cube);
        for (const auto& edge : edge_facelets) for (const auto& corner : corner_facelets) {
            int first = -1, second = -1;
            for (int sticker : corner) {
                if (sticker / 9 == edge[0] / 9) first = sticker;
                if (sticker / 9 == edge[1] / 9) second = sticker;
            }
            if (first >= 0 && second >= 0 &&
                (raw.colors[edge[0]] == raw.colors[first]) != (raw.colors[edge[1]] == raw.colors[second])) return false;
        }
        return true;
    }
    void edges_done() {
        int flip = 0, odd = 0;
        for (const auto& p : edges) flip += p.orientation;
        if (flip % 2) return;
        for (int i = 0; i < 8; ++i) for (int j = i + 1; j < 8; ++j) odd ^= corners[i].id > corners[j].id;
        for (int i = 0; i < 12; ++i) for (int j = i + 1; j < 12; ++j) odd ^= edges[i].id > edges[j].id;
        const bool want_odd = request.odd && request.part != CubePart::All;
        if (odd != int(want_odd) || !colors_fit(true)) return;
        auto c = state(true);
        const auto actual = symmetries_of(c);
        if ((actual.symmetries & rule.symmetries) != rule.symmetries ||
            (actual.antisymmetries & rule.antisymmetries) != rule.antisymmetries)
            throw std::logic_error("Symmetry search produced a cube without the requested symmetry");
        if (request.exact_symmetries && actual.symmetries != rule.symmetries) return;
        if (request.exact_antisymmetries && actual.antisymmetries != rule.antisymmetries) return;
        if (request.exclude_self_inverse && (actual.antisymmetries & 1)) return;
        // An odd single part is not a legal cube yet, so test before completing it.
        if (request.continuous && request.part == CubePart::All && !continues_across_edges(c)) return;
        if (!request.allow_isomorphic &&
            !seen.insert(canonical_isomorphism_key(c, request.isomorphic_includes_inverse)).second) return;
        if (want_odd) {
            if (request.part == CubePart::Edges) std::swap(c.cp[0], c.cp[1]);
            else std::swap(c.ep[8], c.ep[9]);
        }
        CubeState cube;
        cube.cubies = c;
        if (const auto valid = validate(cube); !valid) throw std::logic_error("Symmetry search: " + valid.message);
        ++report.results;
        found(cube);
        if (stop.stop_requested()) throw Stopped{SymmetrySearchStop::Cancelled};
        if (request.max_results && report.results >= request.max_results) throw Stopped{SymmetrySearchStop::ResultLimit};
    }
};
} // namespace

std::span<const SymmetryType> symmetry_types() noexcept { return kTypes; }

std::vector<SymmetrySubgroup> index_two_subgroups(int index) {
    // CbSymmetriesChange: which picture (subgroup) belongs to each entry.
    static const std::array<std::vector<int>, 33> children = {{
        {1, 2, 4}, {6}, {6}, {5, 8, 15}, {6}, {26}, {}, {9, 10, 11, 12, 13, 14, 16}, {26}, {20, 21, 22},
        {17, 22, 23}, {17, 21, 25}, {21, 23, 24}, {17, 18, 19, 20, 24}, {20, 23, 25}, {26}, {22, 24, 25},
        {27, 29}, {27, 28, 30}, {kCsbIndex, 28, 31}, {28, 29}, {29}, {29}, {29}, {29, 30, 31}, {29, kCsaIndex},
        {}, {32}, {32}, {32}, {32}, {32}, {}}};
    std::vector<SymmetrySubgroup> out;
    if (index < 0 || index >= int(children.size())) return out;
    for (int child : children[index]) {
        if (child == kCsaIndex) out.push_back({kTypes[30].name, kCsaTurned});
        else if (child == kCsbIndex) out.push_back({kTypes[27].name, kCsbTurned});
        else out.push_back({kTypes[child].name, kTypes[child].mask});
    }
    return out;
}

SymmetryConstraint closed(SymmetryConstraint c) noexcept {
    c.symmetries |= 1;
    for (bool grew = true; grew;) {
        grew = false;
        for (int i = 0; i < kSymmetryCount; ++i) for (int j = 0; j < kSymmetryCount; ++j) {
            const auto bit = std::uint64_t{1} << multiply_symmetry(i, j);
            const bool si = c.symmetries >> i & 1, sj = c.symmetries >> j & 1;
            const bool ai = c.antisymmetries >> i & 1, aj = c.antisymmetries >> j & 1;
            if (((si && sj) || (ai && aj)) && !(c.symmetries & bit)) { c.symmetries |= bit; grew = true; }
            if (((si && aj) || (ai && sj)) && !(c.antisymmetries & bit)) { c.antisymmetries |= bit; grew = true; }
        }
    }
    return c;
}

CubieState part_of(const CubieState& c, CubePart part) noexcept {
    auto out = c;
    const CubieState solved;
    if (part == CubePart::Corners) { out.ep = solved.ep; out.eo = solved.eo; }
    if (part == CubePart::Edges) { out.cp = solved.cp; out.co = solved.co; }
    return out;
}
SymmetryConstraint symmetries_of(const CubieState& c, CubePart part) noexcept {
    const auto p = part_of(c, part);
    return {symmetry_mask(p), antisymmetry_mask(p)};
}
SymmetryConstraint symmetries_of(const CubeState& c, bool centers, CubePart part) noexcept {
    auto own = symmetries_of(c.cubies, part);
    if (!centers) return own;
    const auto inverse = inverse_cube(c);
    for (int s = 0; s < kSymmetryCount; ++s) {
        const auto image = conjugate_cube(c, s).center_ori;
        if (image != c.center_ori) own.symmetries &= ~(std::uint64_t{1} << s);
        if (image != inverse.center_ori) own.antisymmetries &= ~(std::uint64_t{1} << s);
    }
    return own;
}
std::string symmetry_name(const SymmetryConstraint& own) {
    const auto name_of = [](std::uint64_t mask) -> std::string_view {
        if (mask == kCsaTurned) return kTypes[30].name;
        if (mask == kCsbTurned) return kTypes[27].name;
        const auto it = std::ranges::find(kTypes, mask, &SymmetryType::mask);
        return it == kTypes.end() ? std::string_view{} : it->name;
    };
    // Turn the pair of groups until both have a representative's position.
    for (int s = 0; s < kSymmetryCount; s += 2) {
        const auto turned = [s](std::uint64_t set) {
            std::uint64_t out = 0;
            for (int i = 0; i < kSymmetryCount; ++i)
                if (set >> i & 1) out |= std::uint64_t{1} << multiply_symmetry(multiply_symmetry(s, i), inverse_symmetry(s));
            return out;
        };
        const auto group = name_of(turned(own.symmetries));
        const auto both = name_of(turned(own.symmetries | own.antisymmetries));
        if (group.empty() || both.empty()) continue;
        std::string text(group);
        if (own.antisymmetries & 1) text += "{I}";
        else if (own.antisymmetries) text += "{" + std::string(both) + "}";
        return text;
    }
    throw std::logic_error("Symmetry group has no known type");
}

SymmetrySearchReport search_symmetric_cubes(const SymmetrySearchRequest& request, SymmetrySolutionCallback found,
                                            SymmetryProgressCallback progress, std::stop_token stop) {
    SymmetrySearchReport report;
    Search search(request, report, found, progress, stop);
    try {
        if (stop.stop_requested()) throw Stopped{SymmetrySearchStop::Cancelled};
        search.set_corners();
    }
    catch (const Stopped& s) { report.stop = s.reason; }
    report.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - search.started);
    return report;
}

} // namespace cube
