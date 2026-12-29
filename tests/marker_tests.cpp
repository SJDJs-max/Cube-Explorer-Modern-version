// Colored orientation markers (Ctrl paint in any of the six colors) and the
// modulo-U face anchored to the input's physical U. Every search result is
// checked by an oracle that only moves sticker labels geometrically and
// compares stickers with the center colors, independently of the cubie model.
#include "cube/pattern.hpp"
#include <algorithm>
#include <array>
#include <deque>
#include <iostream>
#include <random>
#include <set>
#include <stdexcept>
#include <string>

using namespace cube;
namespace {
std::size_t checks = 0;
void require(bool value, const std::string& message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}

const std::array<std::vector<Move>, 24>& frame_words() {
    static const auto words = [] {
        std::array<std::vector<Move>, 24> result;
        std::array<bool, 24> seen{};
        std::vector<std::uint8_t> queue{0};
        seen[0] = true;
        for (std::size_t i = 0; i < queue.size(); ++i)
            for (char symbol : std::string_view("xyz")) {
                const auto next = rotated_frame(queue[i], {symbol, 1});
                if (seen[next]) continue;
                seen[next] = true;
                result[next] = result[queue[i]];
                result[next].push_back({symbol, 1});
                queue.push_back(next);
            }
        return result;
    }();
    return words;
}

int center_of(const FaceletState& f, int face) { return f.colors[face * 9 + 4]; }

// Physical sticker colors of `cube`; -1 where the mask hides a sticker.
std::string masked_text(const CubeState& cube, const std::string& mask) {
    const auto colors = format_facelets(to_facelets(cube));
    std::string text = colors;
    for (int i = 0; i < 54; ++i) {
        if (i % 9 == 4) continue;
        if (mask[i] == '?') text[i] = '?';
        else if (mask[i] == '#') text[i] = static_cast<char>('0' + face_names.find(colors[i]));
    }
    return text;
}

// Specified color of each physical sticker of a pattern text, -1 if free.
FaceletState spec_of(const std::string& text) {
    FaceletState spec;
    for (int i = 0; i < 54; ++i) {
        const char c = text[i];
        if (c >= '0' && c <= '5') spec.colors[i] = static_cast<std::int8_t>(c - '0');
        else if (c == '?') spec.colors[i] = -1;
        else spec.colors[i] = static_cast<std::int8_t>(face_names.find(c));
    }
    return spec;
}

// Solve: every specified sticker ends on the face of its color, up to a
// final turn of the face whose center color was physically on U at input.
bool solve_oracle(const std::string& text, const std::vector<Move>& moves, bool modulo) {
    const auto spec = spec_of(text);
    FaceletState labels;
    for (int i = 0; i < 54; ++i) labels.colors[i] = static_cast<std::int8_t>(i);
    labels = apply_facelets(labels, moves);
    const int anchor_color = spec.colors[4];
    for (int k = 0; k < (modulo ? 4 : 1); ++k) {
        auto turned = labels;
        if (k) {
            int face = 0;
            while (spec.colors[turned.colors[face * 9 + 4]] != anchor_color) ++face;
            turned = apply_facelets(turned, Move{face_names[face], static_cast<std::uint8_t>(k)});
        }
        bool ok = true;
        for (int f = 0; f < 54 && ok; ++f) {
            const int color = spec.colors[turned.colors[f]];
            ok = color < 0 || color == spec.colors[turned.colors[(f / 9) * 9 + 4]];
        }
        if (ok) return true;
    }
    return false;
}

// Generate: the solved cube held like the input, after the moves, shows every
// specified sticker (relative to its centers), up to a turn of the input's U.
bool generate_oracle(const std::string& text, std::uint8_t frame, const std::vector<Move>& moves, bool modulo) {
    const auto spec = spec_of(text);
    CubeState start; start.frame = frame;
    auto after = apply_facelets(to_facelets(start), moves);
    // Re-hold the result like the input (only the centers decide the holding).
    bool aligned = false;
    for (const auto& word : frame_words()) {
        auto candidate = apply_facelets(after, word);
        bool same = true;
        for (int face = 0; face < 6; ++face) same &= center_of(candidate, face) == spec.colors[face * 9 + 4];
        if (same) { after = candidate; aligned = true; break; }
    }
    if (!aligned) return false;
    for (int k = 0; k < (modulo ? 4 : 1); ++k) {
        auto goal = k ? apply_facelets(spec, Move{'U', static_cast<std::uint8_t>(k)}) : spec;
        bool ok = true;
        for (int f = 0; f < 54 && ok; ++f) ok = goal.colors[f] < 0 || goal.colors[f] == after.colors[f];
        if (ok) return true;
    }
    return false;
}

std::set<std::string> keys(const PatternReport& report) {
    std::set<std::string> k;
    for (const auto& s : report.solutions) k.insert(format_moves(s.moves));
    return k;
}

PatternRequest base_request(const std::string& text, PatternDirection direction, std::string_view moves, int depth) {
    PatternRequest r;
    r.pattern = parse_pattern_facelets(text);
    r.direction = direction;
    r.allowed_moves = parse_moves(moves);
    r.max_turns = depth;
    r.max_results = 0;
    r.time_limit = std::chrono::seconds(120);
    return r;
}

void check_report(const PatternRequest& r, const std::string& text, const PatternReport& report, const std::string& label) {
    require(report.exhausted(), label + ": search did not finish (" + std::string(pattern_stop_name(report.stop)) + ") " + report.message);
    for (const auto& s : report.solutions) {
        require(s.verified && static_cast<bool>(verify_pattern_solution(r, s)), label + ": unverified result");
        const bool ok = r.direction == PatternDirection::Solve ? solve_oracle(text, s.moves, r.modulo_u)
                                                               : generate_oracle(text, r.pattern.frame, s.moves, r.modulo_u);
        require(ok, label + ": sticker oracle rejects " + format_moves(s.moves));
    }
}

// Searches with all heuristics; they must agree exactly and pass the oracle.
std::set<std::string> searched(PatternRequest r, const std::string& text, const std::string& label) {
    r.heuristic = PatternHeuristic::None;
    const auto plain = enumerate_pattern(r);
    check_report(r, text, plain, label + "/none");
    for (auto h : {PatternHeuristic::Standard, PatternHeuristic::Strong}) {
        r.heuristic = h;
        const auto pruned = enumerate_pattern(r);
        check_report(r, text, pruned, label + "/pdb");
        require(keys(pruned) == keys(plain), label + ": pruning changed the colored-marker solution set");
    }
    return keys(plain);
}

void roundtrip_and_validation() {
    {
        PatternState p;
        p.co = {3,3,3,3,6,6,6,6};
        require(!validate_pattern(p), "Eight U/R corner markers compete for only six pieces");
        p.co.fill(-1);
        p.eo = {2,2,2,2,4,4,4,4,-1,-1,-1,-1};
        require(!validate_pattern(p), "Eight U/R edge markers compete for only seven pieces");
        p = pattern_from_cube(CubeState{});
        p.cp[0] = -1;
        p.co[0] = marker_value(1, 0, 3);
        require(!validate_pattern(p), "Forced URF orientation violates the twist sum");
        p.co[0] = marker_value(1, 1, 3);
        require(bool(validate_pattern(p)), "Correct forced URF sticker was rejected");
    }
    // Start from real states and remove constraints. Each such mask has at
    // least one completion, even when both kinds of marker and arrows mix.
    std::mt19937 masks(603);
    CubeState witness;
    for (int round = 0; round < 512; ++round) {
        witness = cube::apply(witness, move_from_index(masks() % 54));
        auto p = pattern_from_cube(witness, true);
        auto hide = [&](auto& ids, auto& ori, const auto& stickers, int base) {
            for (std::size_t i = 0; i < ids.size(); ++i) {
                const int j = masks() % base;
                const int color = stickers[ids[i]][j] / 9;
                switch (masks() % 6) {
                case 0: break;
                case 1: ori[i] = -1; break;
                case 2: ids[i] = -1; break;
                case 3: ids[i] = ori[i] = -1; break;
                default: ids[i] = -1; ori[i] = marker_value(color, (j + ori[i]) % base, base);
                }
            }
        };
        hide(p.cp, p.co, corner_facelets, 3);
        hide(p.ep, p.eo, edge_facelets, 2);
        require(bool(validate_pattern(p)), "Rejected a partial pattern with a known legal completion");
    }
    // One colored marker per cubie in every holding frame.
    for (int frame = 0; frame < 24; ++frame) {
        CubeState cube = cube::apply(CubeState{}, parse_moves("R U F' L2 D B'"));
        cube = cube::apply(cube, frame_words()[frame]);
        std::string mask(54, '.');
        for (int i : {0, 1, 2, 3, 5, 6, 7, 8}) mask[i] = '#';           // U face: colored markers
        for (int i : {9, 10, 11, 18, 19, 20, 36, 37, 38, 45, 46, 47}) mask[i] = '?';
        const auto text = masked_text(cube, mask);
        const auto p = parse_pattern_facelets(text);
        require(format_pattern_facelets(p) == text, "Colored marker text roundtrip failed in frame " + std::to_string(frame));
        int colored = 0;
        for (auto o : p.co) colored += marker_color(o, 3) >= 0;
        for (auto o : p.eo) colored += marker_color(o, 2) >= 0;
        require(colored == 8, "Markers must decode as anonymous colored cubies");
        require(static_cast<bool>(validate_pattern(p)), "A real cube's colored markers must validate");
    }
    // Five corners cannot all carry the same color.
    auto text = format_facelets(solved_facelets());
    for (int i : {0, 2, 6, 8}) text[i] = '0';
    for (int i : {9, 11, 18, 20, 36, 38, 45, 47}) text[i] = '?';
    require(static_cast<bool>(validate_pattern(parse_pattern_facelets(text))), "Four U-colored corner markers are legal");
    text[27] = '0'; text[26] = '?'; text[15] = '?';
    bool rejected = false;
    try { (void)parse_pattern_facelets(text); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "A fifth U-colored corner must be rejected");
    // A marker plus another sticker on the same cubie is not a valid cubie spec.
    text = format_facelets(solved_facelets());
    text[8] = '0';
    rejected = false;
    try { (void)parse_pattern_facelets(text); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "A colored marker must be the only known sticker of its cubie");
}

void legacy_equivalence() {
    // In the standard holding, U-colored markers on the U layer over a solved
    // F2L mean the same as the original '@' orientation marker (OLL).
    auto oll = format_facelets(solved_facelets());
    for (int i : {9, 10, 11, 18, 19, 20, 36, 37, 38, 45, 46, 47}) oll[i] = '?';
    auto legacy = oll, colored = oll;
    for (int i : {0, 1, 2, 3, 5, 6, 7, 8}) { legacy[i] = '@'; colored[i] = '0'; }
    for (auto setup : {"R U2 R' U' R U' R'", "F R U R' U' F'", "R U R' U R U2 R'"}) {
        const auto moves = parse_moves(setup);
        auto permute = [&](const std::string& raw) {
            FaceletState labels;
            for (int i = 0; i < 54; ++i) labels.colors[i] = static_cast<std::int8_t>(i);
            labels = apply_facelets(labels, moves);
            std::string out = raw;
            for (int i = 0; i < 54; ++i) out[i] = raw[labels.colors[i]];
            return out;
        };
        const auto a = permute(legacy), b = permute(colored);
        auto ra = base_request(a, PatternDirection::Solve, "R R2 R' U U2 U' F F2 F'", 7);
        auto rb = base_request(b, PatternDirection::Solve, "R R2 R' U U2 U' F F2 F'", 7);
        const auto legacy_keys = keys(enumerate_pattern(ra));
        const auto colored_keys = searched(rb, b, std::string("oll ") + setup);
        require(!colored_keys.empty(), "Colored OLL markers found no algorithm for " + std::string(setup));
        require(legacy_keys == colored_keys, "Colored U markers disagree with legacy '@' for " + std::string(setup));
    }
}

void any_color_and_holding() {
    // Hold the cube with each color on top in turn; mark the top face with
    // markers of that top color (Ctrl + that color). Modulo U must follow
    // the physical top (opposite the bottom color), not logical U.
    for (const auto& holding : frame_words()) {
        CubeState held = cube::apply(CubeState{}, holding);
        const auto setup = parse_moves("R U R' U R U2 R'");
        CubeState state = cube::apply(held, setup);
        std::string mask(54, '.');
        for (int i : {0, 1, 2, 3, 5, 6, 7, 8}) mask[i] = '#';
        for (int i : {9, 10, 11, 18, 19, 20, 36, 37, 38, 45, 46, 47}) mask[i] = '?';
        // Mark the original top stickers: apply the setup to a mask carried with the stickers.
        FaceletState labels;
        for (int i = 0; i < 54; ++i) labels.colors[i] = static_cast<std::int8_t>(i);
        labels = apply_facelets(labels, setup);
        std::string moved(54, '.');
        for (int i = 0; i < 54; ++i) moved[i] = mask[labels.colors[i]];
        const auto text = masked_text(state, moved);
        auto r = base_request(text, PatternDirection::Solve, "R R2 R' U U2 U'", 7);
        r.modulo_u = true;
        const auto found = searched(r, text, "holding");
        require(found.count("R U2 R' U' R U' R'") == 1, "Anti-Sune must solve a Sune case in every holding (" +
                std::to_string(found.size()) + " results)");
        require(modulo_face(r) == logical_face(state.frame, Face::U), "Modulo face must be the input's physical U");
    }
}

void random_partial_cases() {
    std::mt19937 rng(20261220);
    const std::array<std::string_view, 4> sets = {"R R2 R' U U2 U' F F2 F'", "R R2 R' U U2 U' r r2 r'",
                                                  "R R2 R' U U2 U' M M2 M'", "R R2 R' U U2 U' D D2 D'"};
    for (int round = 0; round < 48; ++round) {
        const auto direction = round % 3 == 2 ? PatternDirection::Generate : PatternDirection::Solve;
        // Generation starts in the pattern's holding: keep its moves frame-preserving.
        const auto moves_text = direction == PatternDirection::Generate ? sets[(round / 3) % 2 ? 3 : 0]
                                                                        : sets[round % sets.size()];
        const auto allowed = parse_moves(moves_text);
        CubeState cube = cube::apply(CubeState{}, frame_words()[rng() % 24]);
        std::vector<Move> scramble;
        for (int i = 0; i < 4; ++i) {
            Move m;
            do m = allowed[rng() % allowed.size()]; while (!scramble.empty() && scramble.back().symbol == m.symbol);
            scramble.push_back(m);
        }
        cube = cube::apply(cube, scramble);
        // Each cubie: fully known, unknown, or one sticker with a colored marker.
        std::string mask(54, '.');
        auto mark = [&](const auto& facelets, int base) {
            const int kind = static_cast<int>(rng() % 3);
            if (kind == 0) return;
            for (int j = 0; j < base; ++j) mask[facelets[j]] = '?';
            if (kind == 2) mask[facelets[rng() % base]] = '#';
        };
        // Facelet triples follow the physical positions of the held cube.
        for (const auto& f : corner_facelets) mark(f, 3);
        for (const auto& f : edge_facelets) mark(f, 2);
        const auto text = masked_text(cube, mask);
        PatternState p;
        try { p = parse_pattern_facelets(text); } catch (const std::invalid_argument&) { continue; }
        auto r = base_request(text, direction, moves_text, 4);
        r.modulo_u = round % 2 == 0;
        const auto found = searched(r, text, "random " + std::to_string(round));
        require(!found.empty(), "A 4-move case found no solution in round " + std::to_string(round));
    }
}
// Dead-end memoization must never change the enumerated formula set: the
// grammar of the next actions depends on the exact last action (R M2 R' is a
// banned cancellation, R' M2 R' a legal R2), so the cache key must too.
void memo_is_exact() {
    std::mt19937 rng(7);
    const std::array<std::string_view, 5> sets = {
        "R R2 R' U U2 U' M M2 M'", "R R2 R' U U2 U' r r2 r'", "R R2 R' L L2 L' U U2 U'",
        "R R2 R' U U2 U' E E2 E' D D2 D'", "R R2 R' U U2 U' S S2 S' F F2 F'"};
    for (int round = 0; round < 20; ++round) {
        const auto moves_text = sets[round % sets.size()];
        const auto allowed = parse_moves(moves_text);
        std::vector<Move> scramble;
        for (int i = 0; i < 5; ++i) {
            Move m;
            do m = allowed[rng() % allowed.size()]; while (!scramble.empty() && scramble.back().symbol == m.symbol);
            scramble.push_back(m);
        }
        const auto cube = cube::apply(CubeState{}, scramble);
        std::string mask(54, '.');
        for (int i : {0, 2, 6, 8, 9, 10, 11, 18, 19, 20, 36, 37, 38, 45, 46, 47}) mask[i] = '?';
        for (int i : {1, 3, 5, 7}) mask[i] = '#';
        const auto text = masked_text(cube, mask);
        PatternState p;
        try { p = parse_pattern_facelets(text); } catch (const std::invalid_argument&) { continue; }
        for (bool dedup : {false, true}) {
            auto r = base_request(text, PatternDirection::Solve, moves_text, 7);
            r.deduplicate_commuting = dedup;
            r.memoize_dead_ends = false;
            const auto reference = keys(enumerate_pattern(r));
            r.memoize_dead_ends = true;
            for (int repeat = 0; repeat < 2; ++repeat)
                require(keys(enumerate_pattern(r)) == reference,
                        "Dead-end memoization changed the formula set for " + std::string(moves_text));
        }
    }
}
} // namespace

int main() {
    try {
        roundtrip_and_validation();
        legacy_equivalence();
        any_color_and_holding();
        random_partial_cases();
        memo_is_exact();
        std::cout << "Colored marker / modulo face tests passed: " << checks << " checks.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Colored marker / modulo face tests failed: " << e.what() << '\n';
        return 1;
    }
}
