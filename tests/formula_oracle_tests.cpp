// Random formula requests, answered by the search and by brute force over all
// words in an independent cube model with the rules written out a second time.
// formula_oracle_tests [seed requests]; one failing request: seed 0 number.
#include "formula_oracle.hpp"
#include <cstdio>
#include <cstring>
using namespace cube;
using independent::Oracle;
static std::string show(const std::vector<int> &w) {
    std::string s;
    for (int m : w)
        s += (m >= 999   ? "[id] "
              : m >= 100 ? "<" + std::to_string(m - 100) + "> "
                         : format_move(move_from_index(m)) + " ");
    return s;
}
static std::string describe(const PatternRequest &r) {
    std::string s = "allowed:";
    for (auto m : r.allowed_moves)
        s += " " + format_move(m);
    auto arr = [&](const char *n, const auto &a) {
        s += std::string(" ") + n + "=";
        for (int v : a)
            s += std::to_string(v) + ",";
    };
    s += "\n   ";
    arr("cp", r.pattern.cp);
    arr("co", r.pattern.co);
    arr("ep", r.pattern.ep);
    arr("eo", r.pattern.eo);
    arr("cen", r.pattern.center_ori);
    s += " frame=" + std::to_string(r.pattern.frame) + "\n    gen=" + std::to_string(int(r.direction)) +
         " min=" + std::to_string(r.min_turns) + " max=" + std::to_string(r.max_turns) +
         " modU=" + std::to_string(r.modulo_u) + " face=" + std::to_string(r.modulo_u_face) +
         " usym=" + std::to_string(r.remove_u_symmetric_prefix) +
         " forbid=" + std::to_string(r.forbid_consecutive_same_symbol) +
         " alt=" + std::to_string(r.reject_alternating_triples) +
         " dedup=" + std::to_string(r.deduplicate_commuting) +
         " memo=" + std::to_string(r.memoize_dead_ends) +
         " quot=" + std::to_string(r.quotient_free_rotations) +
         " pre=" + std::to_string(int(r.pre_rotation)) + " D=" + std::to_string(r.require_d_on_d) +
         " maxrot=" + std::to_string(r.max_rotations) + " heur=" + std::to_string(int(r.heuristic));
    arr(" uses", r.max_symbol_uses);
    return s;
}
// Classes of normalized words under swaps of neighbours that commute as cube actions.
struct Classes {
    std::map<std::vector<int>, std::vector<int>> root;
    std::vector<std::vector<int>> rotWord;
    std::map<std::array<int, 6>, int> id;
    static bool same(const independent::Cube &a, const independent::Cube &b) {
        return a.at == b.at && a.arrow == b.arrow;
    }
    std::map<std::pair<int, int>, bool> comm;
    std::map<std::pair<int, int>, int> merge;
    const Oracle &o;
    explicit Classes(const Oracle &q) : o(q) {
        rotWord.resize(24);
        for (auto &[h, w] : independent::to_home()) {
            std::vector<int> f = w;
            std::reverse(f.begin(), f.end());
            for (auto &x : f) {
                auto m = move_from_index(x);
                x = move_index({m.symbol, std::uint8_t(4 - m.power)});
            }
            rotWord[q.netId.at(h)] = f;
        }
    }
    independent::Cube act(independent::Cube c, int t) const {
        if (t < 100)
            return independent::apply(c, t);
        if (t < 200)
            for (int m : rotWord[t - 100])
                c = independent::apply(c, m);
        return c;
    }
    bool commute(int a, int b) {
        auto [it, fresh] = comm.try_emplace({a, b}, false);
        if (fresh)
            it->second = same(act(act(independent::Cube{}, a), b), act(act(independent::Cube{}, b), a));
        return it->second;
    }
    int none() const {
        return 100 + o.netId.at(independent::holding(independent::Cube{}));
    }
    int undo(int b) const {
        for (int c = 100; c < 124; ++c)
            if (independent::holding(act(act(independent::Cube{}, b), c)) ==
                independent::holding(independent::Cube{}))
                return c;
        return -1;
    }
    // Rewrites every turn for the first holding, tries all orders of commuting turns, and
    // looks for turns of one name and layer side by side that sum to a disabled turn.
    int moved(int m, int rot, bool back) {
        static std::map<std::array<int, 3>, int> memo;
        auto [it, fresh] = memo.try_emplace({m, rot, back}, -1);
        if (fresh)
            for (int h = 0; h < 45; ++h)
                if (same(act(act(independent::Cube{}, back ? h : rot), back ? rot : h),
                         act(act(independent::Cube{}, back ? rot : m), back ? m : rot)))
                    it->second = h;
        return it->second;
    }
    bool bypass(const std::vector<int> &w0) {
        struct T {
            int h, sym, rot;
            auto operator<=>(const T &) const = default;
        };
        std::vector<T> w;
        int rot = none();
        for (int t : w0) {
            if (t == 999)
                continue;
            if (t >= 100)
                rot = 100 + o.netId.at(independent::holding(act(act(independent::Cube{}, rot), t)));
            else
                w.push_back({moved(t, rot, true), t / 3, rot});
        }
        std::set<std::vector<T>> seen{w};
        std::vector<std::vector<T>> q{w};
        for (std::size_t i = 0; i < q.size(); ++i) {
            const auto x = q[i];
            for (std::size_t k = 0; k + 1 < x.size(); ++k)
                if (commute(x[k].h, x[k + 1].h)) {
                    auto y = x;
                    std::swap(y[k], y[k + 1]);
                    if (seen.insert(y).second)
                        q.push_back(y);
                }
            for (std::size_t a = 0; a < x.size(); ++a) {
                int sum = x[a].h % 3 + 1;
                for (std::size_t b = a + 1; b < x.size() && x[b].h / 3 == x[a].h / 3 && x[b].sym == x[a].sym;
                     ++b) {
                    sum = (sum + x[b].h % 3 + 1) % 4;
                    if (sum)
                        for (std::size_t c = a; c <= b; ++c) {
                            const int n = moved(x[a].h / 3 * 3 + sum - 1, x[c].rot, false);
                            if (n / 3 == x[c].sym && !o.ok[n])
                                return true;
                        }
                }
            }
        }
        return false;
    }
    std::vector<int> tidy(std::vector<int> w) {
        std::vector<int> out;
        const int none = 100 + o.netId.at(independent::holding(independent::Cube{}));
        for (int t : w) {
            if (t == 999 || t == none)
                continue;
            if (t >= 100 && !out.empty() && out.back() >= 100) {
                auto c = act(act(independent::Cube{}, out.back()), t);
                out.pop_back();
                const int n = 100 + o.netId.at(independent::holding(c));
                if (n != none)
                    out.push_back(n);
            } else
                out.push_back(t);
        }
        while (!out.empty() && out.back() >= 100)
            out.pop_back();
        return out;
    }
    std::set<std::vector<int>> spread(const std::vector<int> &w0) {
        const auto w = tidy(w0);
        const bool turned = std::ranges::any_of(w, [](int t) { return t >= 100; });
        std::set<std::vector<int>> seen{w};
        std::vector<std::vector<int>> q{w};
        for (std::size_t i = 0; i < q.size(); ++i) {
            for (std::size_t k = 0; k < q[i].size(); ++k)
                if (turned && q[i][k] < 100)
                    for (int b = 100; b < 124; ++b) {
                        if (b == none() || !commute(q[i][k], b))
                            continue;
                        auto x = q[i];
                        x.insert(x.begin() + k + 1, b);
                        x.insert(x.begin() + k, undo(b));
                        x = tidy(x);
                        if (seen.insert(x).second)
                            q.push_back(x);
                    }
            for (std::size_t k = 0; k + 1 < q[i].size(); ++k)
                if (commute(q[i][k], q[i][k + 1])) {
                    auto x = q[i];
                    std::swap(x[k], x[k + 1]);
                    x = tidy(x);
                    if (seen.insert(x).second)
                        q.push_back(x);
                }
        }
        return seen;
    }
};
static bool partialPowers(const PatternRequest &r) {
    std::array<int, 18> n{};
    for (auto m : r.allowed_moves)
        ++n[move_index(m) / 3];
    for (int s = 0; s < 15; ++s)
        if (n[s] == 1 || n[s] == 2)
            return true;
    return false;
}
int main(int argc, char **v) {
    const unsigned seed = argc > 1 ? atoi(v[1]) : 1;
    const long wanted = argc > 2 ? atol(v[2]) : 250;
    const bool single = argc > 3;
    long done = 0, skipped = 0, bad = 0, sols = 0, withSol = 0;
    for (unsigned n = single ? atoi(v[3]) : 0; done < wanted; ++n) {
        std::mt19937 g(seed * 1000003u + n);
        auto chance = [&](int k) { return g() % k == 0; };
        PatternRequest r;
        r.allowed_moves.clear();
        const bool deep = chance(3);
        const bool strictPowers = chance(2); // deep: few actions, reaches the parallel and cursor paths
        std::vector<int> pool;
        const int syms = deep ? 2 : 2 + g() % 3;
        std::string names;
        while (int(names.size()) < syms) {
            char c = move_names[g() % 15];
            if (names.find(c) == std::string::npos)
                names += c;
        }
        const bool rot = !deep ? !chance(3) : chance(4);
        if (rot)
            for (int k = 1 + g() % 2; k--;) {
                char c = "xyz"[g() % 3];
                if (names.find(c) == std::string::npos)
                    names += c;
            }
        for (char c : names)
            for (std::uint8_t p = 1; p < 4; ++p)
                if (strictPowers && c < 'x' ? (p != 2) : !chance(deep ? 3 : 4))
                    r.allowed_moves.push_back({c, p});
        int paid = 0;
        for (auto m : r.allowed_moves)
            paid += !m.is_rotation();
        if (!paid)
            continue;
        r.require_d_on_d = chance(4);
        r.pre_rotation = PatternPreRotation(chance(3) ? g() % 3 : 0);
        r.modulo_u = !chance(3);
        r.modulo_u_face = chance(5) ? int(g() % 6) : -1;
        r.remove_u_symmetric_prefix = chance(2);
        r.forbid_consecutive_same_symbol = !chance(4);
        r.reject_alternating_triples = !chance(4);
        r.deduplicate_commuting = chance(2);
        r.memoize_dead_ends = !chance(3);
        r.quotient_free_rotations = !chance(3);
        r.heuristic = PatternHeuristic(g() % 3);
        if (chance(2))
            r.max_rotations = g() % 4;
        for (int s = 0; s < 18; ++s)
            if (chance(12))
                r.max_symbol_uses[s] = g() % 3;
        r.direction = chance(2) ? PatternDirection::Generate : PatternDirection::Solve;
        int depth = deep ? 6 + g() % 3 : 2 + g() % 3;
        double est = 1;
        for (int i = 0; i < depth; ++i)
            est *= std::max(1.0, paid - 1.0) * (rot ? (r.max_rotations >= 0 && i ? 2 : 4) : 1);
        if (r.pre_rotation == PatternPreRotation::All24)
            est *= 20;
        while (est > 2e6 && depth > 2) {
            est /= std::max(1.0, paid - 1.0) * (rot ? 4 : 1);
            --depth;
        }
        if (est > 3e6) {
            ++skipped;
            continue;
        }
        r.max_turns = depth;
        if (chance(4))
            r.min_turns = g() % (depth + 1);
        // Target: reachable from some allowed word, then masked.
        std::vector<Move> w;
        const int len = g() % (depth + 1);
        std::vector<Move> gen = r.allowed_moves;
        if (r.pre_rotation != PatternPreRotation::None)
            w.push_back({'y', 1});
        for (int i = 0; i < len; ++i)
            w.push_back(gen[g() % gen.size()]);
        CubeState s;
        s.frame = chance(3) ? g() % 24 : 0;
        s = cube::apply(s, w);
        if (chance(8))
            s.frame = g() % 24;
        auto p = pattern_from_cube(s, chance(4));
        if (r.direction == PatternDirection::Generate && !chance(3)) { /* keep the reached cube */
        } else if (r.direction == PatternDirection::Solve) {
            CubeState q;
            q.frame = p.frame;
            q = cube::apply(q, cube::inverse(w));
            if (!chance(4)) {
                const auto f = p.frame;
                p = pattern_from_cube(q, p.center_ori[0] >= 0);
                if (chance(4))
                    p.frame = f;
            }
        }
        const int mask = g() % 4;
        if (mask) {
            for (int i = 0; i < 8; ++i) {
                const int k = g() % (mask == 3 ? 6 : 12);
                const int id = p.cp[i], o = p.co[i];
                if (k == 0)
                    p.cp[i] = p.co[i] = -1;
                if (k == 1)
                    p.co[i] = -1;
                if (k == 2)
                    p.cp[i] = -1;
                if (k == 3) {
                    p.cp[i] = -1;
                    const int slot = g() % 3;
                    p.co[i] = marker_value(corner_facelets[id][(slot + 3 - o) % 3] / 9, slot, 3);
                }
            }
            for (int i = 0; i < 12; ++i) {
                const int k = g() % (mask == 3 ? 6 : 12);
                const int id = p.ep[i], o = p.eo[i];
                if (k == 0)
                    p.ep[i] = p.eo[i] = -1;
                if (k == 1)
                    p.eo[i] = -1;
                if (k == 2)
                    p.ep[i] = -1;
                if (k == 3) {
                    p.ep[i] = -1;
                    const int slot = g() % 2;
                    p.eo[i] = marker_value(edge_facelets[id][(slot + 2 - o) % 2] / 9, slot, 2);
                }
            }
            if (chance(3))
                for (int i = 0; i < 6; ++i)
                    if (chance(2))
                        p.center_ori[i] = -1;
        }
        if (chance(10)) {
            p.cp.fill(-1);
            p.co.fill(-1);
        }
        if (chance(10)) {
            p.ep.fill(-1);
            p.eo.fill(-1);
        }
        r.pattern = p;
        if (!validate_pattern(p)) {
            printf("INVALID seed %u #%u %s\n", seed, n, validate_pattern(p).message.c_str());
            ++bad;
            continue;
        }
        Oracle o(r, depth);
        o.run();
        if (o.nodes > o.cap) {
            ++skipped;
            continue;
        }
        const auto rep = enumerate_pattern(r);
        ++done;
        sols += rep.results;
        withSol += rep.results > 0;
        std::string why;
        auto fail = [&](const std::string &m) {
            if (why.empty())
                why = m;
        };
        if (!rep.exhausted())
            fail("stop " + std::string(pattern_stop_name(rep.stop)) + " " + rep.message);
        std::set<std::vector<int>> got;
        std::set<std::vector<int>> lits;
        int best = 1 << 30, last = 0;
        for (auto &x : rep.solutions) {
            std::vector<int> l;
            for (auto m : x.moves)
                l.push_back(move_index(m));
            if (!lits.insert(l).second)
                fail("repeated formula " + format_moves(x.moves));
            const auto k = o.normalize(x.moves);
            if (!got.insert(k).second)
                fail("two spellings of " + show(k));
            if (!o.words.count(k))
                fail("not a solution by the rules: " + format_moves(x.moves));
            if (x.turn_cost != turn_count(x.moves) || x.turn_cost < last)
                fail("order/cost");
            last = x.turn_cost;
        }
        int shortest = 1 << 30;
        {
            auto q = r;
            q.min_turns = 0;
            if (r.min_turns) {
                Oracle z(q, depth);
                z.run();
                for (auto &w : z.words) {
                    int c = 0;
                    for (int t : w)
                        c += t < 100;
                    shortest = std::min(shortest, c);
                }
            } else
                for (auto &w : o.words) {
                    int c = 0;
                    for (int t : w)
                        c += t < 100;
                    shortest = std::min(shortest, c);
                }
        }
        for (auto &x : rep.solutions)
            if (x.optimality_proven && x.turn_cost != shortest)
                if (!(partialPowers(r)))
                    fail("false optimality of " + format_moves(x.moves) + " shortest " +
                         std::to_string(shortest));
        if (!r.min_turns)
            for (auto &x : rep.solutions)
                if (!x.optimality_proven && x.turn_cost == shortest)
                    if (!(partialPowers(r)))
                        fail("optimal formula not marked");
        bool partial = false;
        for (int s = 0; s < 15; ++s) {
            const int n = o.ok[3 * s] + o.ok[3 * s + 1] + o.ok[3 * s + 2];
            partial |= n == 1 || n == 2;
        }
        if (partial && r.forbid_consecutive_same_symbol) {
            long work = 0;
            for (auto &w : o.words)
                work += 1L << (2 * std::ranges::count_if(w, [](int t) { return t < 100; }));
            if (work > 6000) {
                ++skipped;
                continue;
            }
            Classes cl(o);
            for (auto &w : got)
                if (cl.bypass(w)) {
                    fail("disabled turn assembled in " + show(w));
                    break;
                }
            std::erase_if(o.words, [&](const auto &w) { return cl.bypass(w); });
            shortest = 1 << 30;
        }
        // Root U-symmetry: a dropped word must stay solvable without its first turn.
        std::set<std::vector<int>> want;
        for (auto &w : o.words) {
            if (r.modulo_u && r.remove_u_symmetric_prefix && !got.count(w)) {
                std::size_t i = 0;
                while (i < w.size() && w[i] >= 100)
                    ++i;
                auto x = w;
                if (i < x.size()) {
                    independent::Cube c = o.start;
                    for (std::size_t k = 0; k < i; ++k) {
                        Classes cl(o);
                        c = cl.act(c, w[k]);
                    }
                    const auto mv = move_from_index(w[i]);
                    if (move_names.find(mv.symbol) < 6 &&
                        independent::holding(c)[move_names.find(mv.symbol)] == o.uHome) {
                        x.erase(x.begin() + i);
                        Classes cl(o);
                        independent::Cube e = o.start;
                        for (int t : x)
                            e = cl.act(e, t);
                        if (o.goal(e))
                            continue;
                        bool shorter = false;
                        independent::Cube f = o.start;
                        for (int t : x) {
                            f = cl.act(f, t);
                            shorter |= o.solvedAnyHolding(f);
                        }
                        if (shorter)
                            continue;
                    }
                }
            }
            want.insert(w);
        }
        if (!r.deduplicate_commuting) {
            for (auto &w : want)
                if (!got.count(w)) {
                    fail("missing " + show(w));
                    break;
                }
        } else if (long work = 0; [&] {
                       for (auto &w : want)
                           work += std::ranges::any_of(w, [](int t) { return t >= 100; })
                                       ? 1L << (2 * std::ranges::count_if(w, [](int t) { return t < 100; }))
                                       : 4;
                       for (auto &w : got)
                           work += std::ranges::any_of(w, [](int t) { return t >= 100; })
                                       ? 1L << (2 * std::ranges::count_if(w, [](int t) { return t < 100; }))
                                       : 4;
                       return work > 6000;
                   }())
            ++skipped;
        else {
            Classes cl(o);
            std::set<std::vector<int>> have;
            std::map<std::string, int> keys;
            for (auto &x : rep.solutions)
                if (keys[commuting_key(x.moves)]++)
                    fail("equivalent formulas both listed: " + format_moves(x.moves));
            for (auto &w : got)
                have.merge(cl.spread(w));
            for (auto &w : want)
                if (!got.count(w)) {
                    bool found = false;
                    for (auto &x : cl.spread(w))
                        found |= have.count(x) > 0;
                    if (found)
                        continue;
                    fail("class missing: " + show(w));
                    break;
                }
        }
        if (!why.empty() && o.tolerant)
            printf("TOL seed %u #%u: %s\n", seed, n, why.c_str());
        if (!why.empty() && !o.tolerant) {
            if (++bad <= 6)
                printf("FAIL seed %u #%u: %s\n    engine %zu oracle %zu want %zu\n    %s\n", seed, n,
                       why.c_str(), rep.results, o.words.size(), want.size(), describe(r).c_str());
        }
        if (single) {
            for (auto &x : rep.solutions)
                printf("  E %s\n", format_moves(x.moves).c_str());
            for (auto &w : o.literal)
                printf("  O %s\n", show(w).c_str());
            break;
        }
    }
    printf("seed %u: %ld requests, %ld with solutions, %ld formulas, %ld skipped, %ld FAIL\n", seed, done,
           withSol, sols, skipped, bad);
    return bad != 0;
}
