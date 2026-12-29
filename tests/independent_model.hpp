// A second cube model for checking the first one: built from 3D coordinates,
// taking only the facelet numbering of the pieces from the library.
#pragma once
#include "cube/pattern.hpp"
#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <string>
#include <vector>
namespace independent {
using V3 = std::array<int, 3>;
inline V3 turn_vec(int axis, int sign, V3 v) { // quarter turn clockwise seen from +sign*axis
    static const int nxt[3][2] = {{1, 2}, {2, 0}, {0, 1}};
    const int a = nxt[axis][0], b = nxt[axis][1]; // clockwise from +axis: b -> a ... (a,b) -> (b,-a)
    V3 r = v;
    if (sign > 0) {
        r[a] = v[b];
        r[b] = -v[a];
    } else {
        r[a] = -v[b];
        r[b] = v[a];
    }
    return r;
}
struct Loc {
    V3 p, n;
    auto operator<=>(const Loc &) const = default;
};
inline const std::array<Loc, 54> &locs() {
    static const auto t = [] {
        std::array<Loc, 54> o;
        int k = 0;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                o[k++] = {{c - 1, 1, r - 1}, {0, 1, 0}}; // U
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                o[k++] = {{1, 1 - r, 1 - c}, {1, 0, 0}}; // R
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                o[k++] = {{c - 1, 1 - r, 1}, {0, 0, 1}}; // F
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                o[k++] = {{c - 1, -1, 1 - r}, {0, -1, 0}}; // D
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                o[k++] = {{-1, 1 - r, c - 1}, {-1, 0, 0}}; // L
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                o[k++] = {{1 - c, 1 - r, -1}, {0, 0, -1}}; // B
        return o;
    }();
    return t;
}
inline int loc_id(const Loc &l) {
    static const auto m = [] {
        std::map<Loc, int> m;
        for (int i = 0; i < 54; ++i)
            m[locs()[i]] = i;
        return m;
    }();
    return m.at(l);
}
// to[i]: where the sticker at i goes. arrow[f]: quarter turns the center at face f gains.
struct Perm {
    std::array<int, 54> to{};
    std::array<V3, 6> up{};
};
inline V3 face_up(int f) {
    return V3{locs()[f * 9 + 1].p[0] - locs()[f * 9 + 4].p[0],
              locs()[f * 9 + 1].p[1] - locs()[f * 9 + 4].p[1],
              locs()[f * 9 + 1].p[2] - locs()[f * 9 + 4].p[2]};
}
struct Turn {
    int axis, sign, lo, hi;
};
inline Turn turn_of(char s) {
    switch (s) {
    case 'U':
        return {1, 1, 1, 1};
    case 'D':
        return {1, -1, -1, -1};
    case 'R':
        return {0, 1, 1, 1};
    case 'L':
        return {0, -1, -1, -1};
    case 'F':
        return {2, 1, 1, 1};
    case 'B':
        return {2, -1, -1, -1};
    case 'u':
        return {1, 1, 0, 1};
    case 'd':
        return {1, -1, -1, 0};
    case 'r':
        return {0, 1, 0, 1};
    case 'l':
        return {0, -1, -1, 0};
    case 'f':
        return {2, 1, 0, 1};
    case 'b':
        return {2, -1, -1, 0};
    case 'M':
        return {0, -1, 0, 0};
    case 'E':
        return {1, -1, 0, 0};
    case 'S':
        return {2, 1, 0, 0};
    case 'x':
        return {0, 1, -1, 1};
    case 'y':
        return {1, 1, -1, 1};
    default:
        return {2, 1, -1, 1};
    }
}
// A cube as labelled stickers at physical places, with arrows on the centers.
struct Cube {
    std::array<int, 54> at{};  // at[i]: original (home) index of the sticker now at place i
    std::array<V3, 6> arrow{}; // arrow of the center sticker of home face f, as a vector
    Cube() {
        for (int i = 0; i < 54; ++i)
            at[i] = i;
        for (int f = 0; f < 6; ++f)
            arrow[f] = face_up(f);
    }
};
struct Table {
    std::array<int, 54> from;
    Turn t;
    int q;
};
inline const Table &table(int m) {
    static const auto all = [] {
        std::array<Table, 54> all;
        for (int m = 0; m < 54; ++m) {
            const auto mv = cube::move_from_index(m);
            auto t = turn_of(mv.symbol);
            all[m].t = t;
            all[m].q = mv.power;
            for (int i = 0; i < 54; ++i) {
                auto l = locs()[i];
                if (l.p[t.axis] >= t.lo && l.p[t.axis] <= t.hi)
                    for (int q = 0; q < mv.power; ++q) {
                        l.p = turn_vec(t.axis, t.sign, l.p);
                        l.n = turn_vec(t.axis, t.sign, l.n);
                    }
                all[m].from[loc_id(l)] = i;
            }
        }
        return all;
    }();
    return all[m];
}
inline Cube apply(const Cube &c, int m) {
    const auto &t = table(m);
    Cube o = c;
    for (int i = 0; i < 54; ++i)
        o.at[i] = c.at[t.from[i]];
    for (int f = 0; f < 6; ++f) { // is the center of home face f inside the turned slab?
        int place = 0;
        for (int g = 0; g < 6; ++g)
            if (c.at[g * 9 + 4] == f * 9 + 4)
                place = g;
        const auto l = locs()[place * 9 + 4];
        if (l.p[t.t.axis] >= t.t.lo && l.p[t.t.axis] <= t.t.hi)
            for (int q = 0; q < t.q; ++q)
                o.arrow[f] = turn_vec(t.t.axis, t.t.sign, o.arrow[f]);
    }
    return o;
}
// Holding: which home face is at each physical face.
inline std::array<int, 6> holding(const Cube &c) {
    std::array<int, 6> h;
    for (int g = 0; g < 6; ++g)
        h[g] = c.at[g * 9 + 4] / 9;
    return h;
}
// Turns the cube so that every center is home; returns the 24 rotation words on demand.
inline const std::map<std::array<int, 6>, std::vector<int>> &to_home() {
    static const auto m = [] {
        std::map<std::array<int, 6>, std::vector<int>> out;
        std::vector<std::pair<Cube, std::vector<int>>> q{{Cube{}, {}}};
        out[holding(q[0].first)] = {};
        for (std::size_t i = 0; i < q.size(); ++i)
            for (char s : std::string("xyz")) {
                const int mi = cube::move_index({s, 1});
                auto n = apply(q[i].first, mi);
                auto w = q[i].second;
                w.push_back(mi);
                if (!out.count(holding(n))) {
                    out[holding(n)] = w;
                    q.push_back({n, w});
                }
            }
        for (auto &[h, w] : out) {
            std::reverse(w.begin(), w.end());
            for (auto &x : w) {
                auto mv = cube::move_from_index(x);
                x = cube::move_index({mv.symbol, std::uint8_t(4 - mv.power)});
            }
        }
        return out;
    }();
    return m;
}
inline Cube homed(Cube c) {
    for (int m : to_home().at(holding(c)))
        c = apply(c, m);
    return c;
}
inline int arrow_turns(const Cube &home, int f) { // clockwise quarter turns of center f, cube held at home
    V3 up = face_up(f);
    const auto n = locs()[f * 9 + 4].n;
    int ax = n[0] ? 0 : n[1] ? 1 : 2;
    for (int q = 0; q < 4; ++q) {
        if (up == home.arrow[f])
            return q;
        up = turn_vec(ax, n[ax], up);
    }
    return -1;
}
inline Cube in_frame(int frame) { // solved cube held in a library frame number
    cube::CubeState s;
    s.frame = std::uint8_t(frame);
    const auto f = cube::to_facelets(s);
    std::array<int, 6> h;
    for (int g = 0; g < 6; ++g)
        h[g] = f.colors[g * 9 + 4];
    auto w = to_home().at(h);
    std::reverse(w.begin(), w.end());
    Cube c;
    for (int x : w) {
        auto mv = cube::move_from_index(x);
        c = apply(c, cube::move_index({mv.symbol, std::uint8_t(4 - mv.power)}));
    }
    return c;
}
} // namespace independent
