#pragma once
#include "app_common.hpp"

// Persist the request used to verify this result, independently of the current editor.
inline QJsonObject formulaSettings(const PatternRequest &r) {
    QJsonArray limits;
    for (int limit : r.max_symbol_uses)
        limits.append(limit);
    return {{"allowed", qstr(format_moves(r.allowed_moves))}, {"limits", limits},
            {"min", r.min_turns}, {"max", r.max_turns}, {"max_rotations", r.max_rotations},
            {"results", static_cast<qint64>(r.max_results)}, {"nodes", static_cast<qint64>(r.max_nodes)},
            {"seconds", static_cast<qint64>(r.time_limit.count() / 1000)},
            {"modulo_u", r.modulo_u}, {"face", static_cast<int>(modulo_face(r))},
            {"pre", static_cast<int>(r.pre_rotation)}, {"bottom", r.require_d_on_d},
            {"symmetry", r.remove_u_symmetric_prefix}, {"triples", r.reject_alternating_triples},
            {"dedup", r.deduplicate_commuting}, {"memo", r.memoize_dead_ends},
            {"quotient", r.quotient_free_rotations}, {"heuristic", static_cast<int>(r.heuristic)}};
}

inline PatternRequest readFormulaSettings(const QJsonObject &o) {
    auto number = [&](const char *key, int low, int high = INT_MAX) {
        int n = o.value(key).toInt(INT_MIN);
        if (n < low || n > high) throw std::invalid_argument("Invalid formula setting");
        return n;
    };
    auto flag = [&](const char *key) {
        if (!o.value(key).isBool()) throw std::invalid_argument("Missing formula flag");
        return o.value(key).toBool();
    };
    PatternRequest r;
    if (!o["allowed"].isString()) throw std::invalid_argument("Missing move set");
    r.allowed_moves = parse_moves(o["allowed"].toString().toStdString());
    auto limits = o["limits"].toArray();
    if (limits.size() != 18) throw std::invalid_argument("Missing move limits");
    for (int i = 0; i < 18; ++i) {
        int n = limits[i].toInt(-2);
        if (n < -1) throw std::invalid_argument("Invalid move limit");
        r.max_symbol_uses[i] = n;
    }
    r.min_turns = number("min", 0);
    r.max_turns = number("max", -1);
    r.max_rotations = number("max_rotations", -1);
    r.max_results = number("results", 0);
    auto nodes = o["nodes"].toInteger(-1);
    if (nodes < 0) throw std::invalid_argument("Invalid node limit");
    r.max_nodes = nodes;
    r.time_limit = std::chrono::seconds(number("seconds", 0));
    r.modulo_u = flag("modulo_u");
    r.modulo_u_face = number("face", 0, 5);
    r.pre_rotation = static_cast<PatternPreRotation>(number("pre", 0, 2));
    r.require_d_on_d = flag("bottom");
    r.remove_u_symmetric_prefix = flag("symmetry");
    r.reject_alternating_triples = flag("triples");
    r.deduplicate_commuting = flag("dedup");
    r.memoize_dead_ends = flag("memo");
    r.quotient_free_rotations = flag("quotient");
    r.heuristic = static_cast<PatternHeuristic>(number("heuristic", 0, 2));
    return r;
}

inline void validateWorkspaceFormula(ResultData &d, bool legacy) {
    PatternRequest r;
    if (legacy) {
        r.allowed_moves = all_moves();
        r.reject_alternating_triples = r.remove_u_symmetric_prefix = false;
    } else {
        r = readFormulaSettings(d.search);
    }
    r.pattern = d.target;
    r.direction = d.generate ? PatternDirection::Generate : PatternDirection::Solve;
    const auto start = pattern_start(r);
    if (legacy && d.generate) {
        // Old generators hid unconstrained centers in the start only.
        auto masked = start;
        for (int i = 0; i < 6; ++i)
            if (d.target.center_ori[i] < 0) masked.center_ori[i] = -1;
        if (d.start == masked) d.start = start;
    }
    if (d.start != start) throw std::invalid_argument(trText("文件公式起点与方向不一致", "The file's formula start does not match its direction"));
    PatternSolution solution{d.moves, d.turns, d.rotations, d.residualU, d.terminal};
    if (!legacy) {
        if (verify_pattern_solution(r, solution)) return;
    } else {
        // v2/v3 did not record the goal policy. Recover a verified interpretation.
        for (bool bottom : {false, true})
            for (int face : {-1, static_cast<int>(Face::U)})
                for (int u = 0; u < 4; ++u) {
                    r.require_d_on_d = bottom;
                    r.pre_rotation = bottom ? PatternPreRotation::All24 : PatternPreRotation::None;
                    r.modulo_u_face = face;
                    r.modulo_u = u != 0;
                    solution.residual_u = u;
                    if (verify_pattern_solution(r, solution)) {
                        d.residualU = u;
                        d.search = formulaSettings(r);
                        return;
                    }
                }
    }
    throw std::invalid_argument(trText("文件公式未满足图案与求解方向的目标", "The file's formula does not reach its goal"));
}
