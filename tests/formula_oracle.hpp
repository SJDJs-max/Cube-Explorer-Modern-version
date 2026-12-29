// Brute-force formula search written from the documented rules (README, pattern.hpp).
#pragma once
#include "independent_model.hpp"
#include <functional>
#include <numeric>
#include <random>
namespace independent {
using namespace cube;
struct Oracle {
    const PatternRequest &r;
    Cube start;
    std::array<int, 6> held;
    int dHome, uHome;
    std::array<bool, 54> ok{};
    struct Rot {
        std::vector<int> w;
        int tot;
        std::array<int, 3> ax;
    };
    std::map<std::array<int, 6>, std::vector<Rot>> seg,
        preseg;                       // net holding map (applied to solved) -> minimal words
    std::set<std::vector<int>> words; // normalized: paid index, or 100 + net rotation id
    std::set<std::vector<int>> literal;
    std::map<std::array<int, 6>, int> netId;
    long nodes = 0;
    bool tolerant = false;
    long cap = 400000;
    int maxDepth;
    static std::array<int, 6> net(const std::vector<int> &w) {
        Cube c;
        for (int m : w)
            c = independent::apply(c, m);
        return holding(c);
    }
    Oracle(const PatternRequest &q, int depth) : r(q), maxDepth(depth) {
        start = in_frame(q.pattern.frame);
        held = holding(start);
        dHome = held[3];
        uHome = q.modulo_u_face >= 0 ? q.modulo_u_face : held[0];
        for (auto m : q.allowed_moves)
            ok[move_index(m)] = true;
        for (auto &[h, w] : to_home()) {
            int n = int(netId.size());
            netId[h] = n;
        }
        std::vector<int> rots;
        for (int i = 45; i < 54; ++i)
            if (ok[i])
                rots.push_back(i);
        std::vector<int> all;
        for (int i = 45; i < 54; ++i)
            all.push_back(i);
        auto add = [&](auto &table, const std::vector<int> &w) {
            Rot n{w, int(w.size()), {}};
            for (int m : w)
                ++n.ax[(m - 45) / 3];
            auto &v = table[net(w)];
            for (auto &e : v)
                if (e.tot <= n.tot && e.ax[0] <= n.ax[0] && e.ax[1] <= n.ax[1] && e.ax[2] <= n.ax[2])
                    return false;
            v.push_back(n);
            return true;
        };
        const int longest = q.max_rotations >= 0 ? std::min(q.max_rotations, 12) : 12;
        std::vector<std::vector<int>> level{{}};
        add(seg, {});
        for (int len = 1; len <= longest && !level.empty(); ++len) {
            std::vector<std::vector<int>> next;
            for (auto &w : level)
                for (int m : rots) {
                    auto x = w;
                    x.push_back(m);
                    if (add(seg, x))
                        next.push_back(x);
                }
            level = next;
        }
        preseg = seg;
        auto pre = q.pre_rotation;
        if (pre == PatternPreRotation::None && q.pre_rotate_y)
            pre = PatternPreRotation::YOnly;
        if (pre == PatternPreRotation::YOnly)
            for (int p = 0; p < 3; ++p)
                add(preseg, {48 + p});
        if (pre == PatternPreRotation::All24) {
            for (int a : all)
                add(preseg, {a});
            for (int a : all)
                for (int b : all)
                    add(preseg, {a, b});
        }
    }
    // Does the cube c (labelled, any holding) satisfy the strict goal?
    bool strict(const Cube &any) const {
        const Cube c = homed(any);
        const auto &p = r.pattern;
        if (r.direction == PatternDirection::Solve) {
            std::array<int, 54> where{};
            for (int i = 0; i < 54; ++i)
                where[c.at[i]] = i;
            auto pieces = [&](const auto &fl, const auto &id, const auto &ori, int W) {
                for (std::size_t i = 0; i < id.size(); ++i) {
                    if (id[i] >= 0) { // slot j of position i shows sticker (j-ori) of the piece
                        if (ori[i] >= 0) {
                            for (int j = 0; j < W; ++j)
                                if (where[fl[i][j]] != fl[id[i]][((j - ori[i]) % W + W) % W])
                                    return false;
                        } else {
                            bool home = false;
                            for (int j = 0; j < W; ++j)
                                home |= where[fl[i][0]] == fl[id[i]][j];
                            if (!home)
                                return false;
                        }
                    } else if (ori[i] >= W) {
                        if (where[fl[i][ori[i] % W]] / 9 != ori[i] / W - 1)
                            return false;
                    } else if (ori[i] >= 0) {
                        int w = where[fl[i][ori[i]]];
                        bool ref = false;
                        for (std::size_t k = 0; k < id.size(); ++k)
                            ref |= fl[k][0] == w;
                        if (!ref)
                            return false;
                    }
                }
                return true;
            };
            if (!pieces(corner_facelets, p.cp, p.co, 3) || !pieces(edge_facelets, p.ep, p.eo, 2))
                return false;
            for (int f = 0; f < 6; ++f)
                if (p.center_ori[f] >= 0 && (p.center_ori[f] + arrow_turns(c, f)) % 4)
                    return false;
            return true;
        }
        auto pieces = [&](const auto &fl, const auto &id, const auto &ori, int W) {
            for (std::size_t i = 0; i < id.size(); ++i) {
                if (id[i] >= 0) {
                    if (ori[i] >= 0) {
                        for (int j = 0; j < W; ++j)
                            if (c.at[fl[i][j]] != fl[id[i]][((j - ori[i]) % W + W) % W])
                                return false;
                    } else {
                        bool here = false;
                        for (int j = 0; j < W; ++j)
                            here |= c.at[fl[i][0]] == fl[id[i]][j];
                        if (!here)
                            return false;
                    }
                } else if (ori[i] >= W) {
                    if (c.at[fl[i][ori[i] % W]] / 9 != ori[i] / W - 1)
                        return false;
                } else if (ori[i] >= 0) {
                    int s = c.at[fl[i][ori[i]]];
                    bool ref = false;
                    for (std::size_t k = 0; k < id.size(); ++k)
                        ref |= fl[k][0] == s;
                    if (!ref)
                        return false;
                }
            }
            return true;
        };
        if (!pieces(corner_facelets, p.cp, p.co, 3) || !pieces(edge_facelets, p.ep, p.eo, 2))
            return false;
        for (int f = 0; f < 6; ++f)
            if (p.center_ori[f] >= 0 && arrow_turns(c, f) != p.center_ori[f])
                return false;
        return true;
    }
    bool solvedAnyHolding(const Cube &c) const {
        if (strict(c))
            return true;
        if (!r.modulo_u)
            return false;
        Cube h = homed(c);
        for (int k = 1; k < 4; ++k)
            if (strict(independent::apply(h, uHome * 3 + k - 1)))
                return true;
        return false;
    }
    bool upright(const Cube &c) const {
        return holding(c)[3] == dHome;
    }
    bool goal(const Cube &c) const {
        return (!r.require_d_on_d || upright(c)) && solvedAnyHolding(c);
    }
    static int layer(char s) {
        switch (s) {
        case 'M':
            return 4;
        case 'E':
            return 3;
        case 'S':
            return 2;
        }
        return int(move_names.find(s)) % 6;
    }
    static bool commuting(int a, int b) {
        static std::map<std::pair<int, int>, bool> t;
        auto [it, fresh] = t.try_emplace({a, b}, false);
        if (fresh) {
            const auto p = independent::apply(independent::apply(Cube{}, a), b),
                       q = independent::apply(independent::apply(Cube{}, b), a);
            it->second = p.at == q.at && p.arrow == q.arrow;
        }
        return it->second;
    }
    struct Paid {
        int m;
        int home;
        int seg;
    }; // home: home face of the layer the turn is named after; seg: rotation segments passed
    bool grammar(const std::vector<Paid> &past, const Paid &n) const {
        const auto mv = move_from_index(n.m);
        const auto bad = [&](int p, bool zero) {
            p %= 4;
            return p ? !ok[move_index({mv.symbol, std::uint8_t(p)})] : zero;
        };
        if (!past.empty() && past.back().seg == n.seg && move_from_index(past.back().m).symbol == mv.symbol) {
            const int sum = move_from_index(past.back().m).power + mv.power;
            if (r.forbid_consecutive_same_symbol || sum % 4 == 0 ||
                ok[move_index({mv.symbol, std::uint8_t(sum % 4)})])
                return false;
        }
        if (past.size() >= 2 && past.back().seg == n.seg && past[past.size() - 2].seg == n.seg) {
            const auto a = move_from_index(past[past.size() - 2].m), b = move_from_index(past.back().m);
            if (r.reject_alternating_triples && !a.is_slice() && !b.is_slice() && a.symbol == mv.symbol &&
                b.symbol != mv.symbol && std::toupper(b.symbol) == std::toupper(mv.symbol))
                return false;
            if (r.forbid_consecutive_same_symbol && a.symbol == mv.symbol && b.symbol != mv.symbol &&
                commuting(past[past.size() - 2].m, past.back().m) && bad(a.power + mv.power, true))
                return false;
        }
        return true;
    }
    void run() {
        if (goal(start)) {
            if (r.min_turns == 0) {
                words.insert(std::vector<int>{});
                literal.insert(std::vector<int>{});
            }
            return;
        }
        std::vector<Paid> past;
        std::vector<int> norm, lit;
        std::array<int, 18> uses{};
        dfs(start, past, norm, lit, uses, 0);
    }
    void dfs(const Cube &c, std::vector<Paid> &past, std::vector<int> &norm, std::vector<int> &lit,
             std::array<int, 18> &uses, int rots) {
        if (++nodes > cap || int(past.size()) == maxDepth)
            return;
        const bool tilted = r.require_d_on_d && !upright(c) && solvedAnyHolding(c);
        for (const auto &[h, list] : past.empty() ? preseg : seg)
            for (const auto &rot : list) {
                if (r.max_rotations >= 0 && rots + rot.tot > r.max_rotations)
                    continue;
                bool fits = true;
                for (int a = 0; a < 3; ++a)
                    if (r.max_symbol_uses[15 + a] >= 0 &&
                        uses[15 + a] + rot.ax[a] > r.max_symbol_uses[15 + a])
                        fits = false;
                if (!fits)
                    continue;
                Cube o = c;
                bool passes = false;
                for (int m : rot.w) {
                    o = independent::apply(o, m);
                    passes |= tilted && upright(o);
                }
                if (tilted && !rot.w.empty())
                    tolerant = true;
                if (passes)
                    continue;
                const int id = netId.at(h);
                const bool turned = rot.tot > 0;
                const int seqNo = (past.empty() ? 0 : past.back().seg) + turned;
                for (int a = 0; a < 3; ++a)
                    uses[15 + a] += rot.ax[a];
                if (turned)
                    norm.push_back(100 + id);
                lit.insert(lit.end(), rot.w.begin(), rot.w.end());
                const auto hold = holding(o);
                for (int m = 0; m < 45; ++m)
                    if (ok[m]) {
                        const int s = m / 3;
                        if (r.max_symbol_uses[s] >= 0 && uses[s] >= r.max_symbol_uses[s])
                            continue;
                        Paid n{m, hold[layer(move_names[s])], seqNo};
                        if (!grammar(past, n))
                            continue;
                        const Cube next = independent::apply(o, m);
                        ++uses[s];
                        past.push_back(n);
                        norm.push_back(m);
                        lit.push_back(m);
                        if (goal(next)) {
                            if (int(past.size()) >= r.min_turns) {
                                words.insert(norm);
                                literal.insert(lit);
                            }
                        } else
                            dfs(next, past, norm, lit, uses, rots + rot.tot);
                        past.pop_back();
                        norm.pop_back();
                        lit.pop_back();
                        --uses[s];
                    }
                if (turned)
                    norm.pop_back();
                lit.resize(lit.size() - rot.w.size());
                for (int a = 0; a < 3; ++a)
                    uses[15 + a] -= rot.ax[a];
            }
    }
    std::vector<int> normalize(std::span<const Move> moves) const {
        std::vector<int> out, rot;
        auto flush = [&] {
            if (!rot.empty()) {
                const int id = netId.at(net(rot));
                if (id != netId.at(holding(Cube{})))
                    out.push_back(100 + id);
                else
                    out.push_back(999);
                rot.clear();
            }
        };
        for (auto m : moves) {
            if (m.is_rotation())
                rot.push_back(move_index(m));
            else {
                flush();
                out.push_back(move_index(m));
            }
        }
        flush();
        return out;
    }
};
} // namespace independent
