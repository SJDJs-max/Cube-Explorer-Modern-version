#pragma once
#include "cube/mcc.hpp"
#include "cube/metric_solver.hpp"
#include "cube/model.hpp"
#include "cube/pattern.hpp"
#include "cube/runtime_config.hpp"
#include "cube/symmetry.hpp"
#include "cube/twophase.hpp"
#include "ui_i18n.hpp"
#include <QtWidgets>
#include <QDesktopServices>
#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <stop_token>
#include <thread>

using namespace cube;
inline QString qstr(std::string_view s) {
    return QString::fromUtf8(s.data(), static_cast<qsizetype>(s.size()));
}
// Formats formula moves for GUI display: brackets any leading pre-rotation
// (e.g. [y'], [x' y]) and any initial U / pre-AUF (e.g. [U], [y'] [U]) when
// bracketInitial is true, without altering the underlying Move vector or costs.
inline QString formatDisplayMoves(std::span<const Move> moves, bool bracketInitial) {
    if (!bracketInitial)
        return qstr(format_moves(moves, false));
    std::string result;
    std::size_t i = 0;
    if (i < moves.size() && moves[i].is_rotation()) {
        result += '[';
        while (i < moves.size() && moves[i].is_rotation()) {
            if (result.back() != '[')
                result += ' ';
            result += format_move(moves[i]);
            ++i;
        }
        result += ']';
    }
    if (i < moves.size() && moves[i].symbol == 'U') {
        if (!result.empty())
            result += ' ';
        result += '[';
        result += format_move(moves[i]);
        result += ']';
        ++i;
    }
    for (; i < moves.size(); ++i) {
        if (!result.empty())
            result += ' ';
        result += format_move(moves[i]);
    }
    return qstr(result);
}
inline std::filesystem::path fsPath(const QString &value) {
    return std::filesystem::path(value.toStdWString());
}
inline QString baseDirectory() {
    return QCoreApplication::applicationDirPath();
}
inline QString tableDirectory() {
    const auto packaged = baseDirectory() + "/tables/original";
    return QFileInfo::exists(packaged + "/phase1PF.prun")
               ? packaged
               : QString::fromUtf8(CUBE_PROJECT_ROOT) + "/tables/original";
}
inline UiText stopText(PatternStop stop) {
    switch (stop) {
    case PatternStop::Exhausted:
        return {"已完成当前步数范围的搜索", "Search of this range completed"};
    case PatternStop::ResultLimit:
        return {"已达到结果数量上限", "Result limit reached"};
    case PatternStop::TimeLimit:
        return {"已达到时间上限，搜索未穷尽", "Time limit reached, search not exhausted"};
    case PatternStop::NodeLimit:
        return {"已达到节点上限，搜索未穷尽", "Node limit reached, search not exhausted"};
    case PatternStop::Cancelled:
        return {"搜索已停止，已有结果保留", "Search stopped, results kept"};
    case PatternStop::InvalidInput:
        return {"输入或搜索参数无效", "Invalid input or search settings"};
    case PatternStop::ResourceLimit:
        return {"已达到搜索工作空间上限，搜索未穷尽", "Working space limit reached, search not exhausted"};
    }
    return {};
}
// A core or file error in the words of the user interface.
inline UiText errorText(std::string_view error) {
    const auto text = qstr(error);
    if (text.contains("Specify an entire cubie"))
        return {"块的颜色尚未完整：请继续染色、启用自动修正，或使用特殊标记。",
                "A cubie is only partly colored: finish it, enable AutoFix or use a special marker."};
    if (text.contains("identity occurs more than once"))
        return {"有重复的角块或棱块，请检查颜色。", "A corner or edge occurs twice. Check the colors."};
    if (text.contains("parit"))
        return {"角、棱的朝向或置换奇偶不合法，请检查输入。",
                "Impossible orientation or permutation parity of corners and edges. Check the input."};
    if (text.contains("impossible color") || text.contains("reflection"))
        return {"块的颜色组合或排列不合法。", "A cubie has an impossible combination or order of colors."};
    if (text.startsWith("Cannot open two-phase table: "))
        return UiText("缺少求解所需的表文件，请保留完整的程序文件夹：", "A solver table is missing, keep the whole program folder: ") +
               text.section(": ", 1);
    return UiText(text);
}
inline QString friendlyError(std::string_view error) {
    return errorText(error).text();
}
// Whether all six center orientations belong to the cube to solve.
inline bool centersOriented(const PatternState &p) {
    return std::all_of(p.center_ori.begin(), p.center_ori.end(), [](int n) { return n >= 0; });
}
// A complete cube, with all of its centers oriented or none. Anything else,
// also a cube with only some centers constrained, needs the formula search.
inline bool ordinaryPattern(const PatternState &p) {
    const auto known = [](const auto &a) {
        return std::all_of(a.begin(), a.end(), [](int n) { return n >= 0; });
    };
    return known(p.cp) && known(p.co) && known(p.ep) && known(p.eo) &&
           (centersOriented(p) ||
            std::none_of(p.center_ori.begin(), p.center_ori.end(), [](int n) { return n >= 0; }));
}
inline CubeState completeCube(const PatternState &p) {
    if (!ordinaryPattern(p))
        throw std::invalid_argument(trText("不完整或只约束部分中心方向的魔方请使用公式求解。", "Incomplete cubes and cubes with only some centers constrained need the formula window."));
    CubeState c;
    if (centersOriented(p))
        std::copy(p.center_ori.begin(), p.center_ori.end(), c.center_ori.begin());
    c.frame = p.frame;
    std::copy(p.cp.begin(), p.cp.end(), c.cubies.cp.begin());
    std::copy(p.co.begin(), p.co.end(), c.cubies.co.begin());
    std::copy(p.ep.begin(), p.ep.end(), c.cubies.ep.begin());
    std::copy(p.eo.begin(), p.eo.end(), c.cubies.eo.begin());
    return c;
}
struct ResultData {
    PatternState target, start, terminal;
    std::vector<Move> moves;
    int turns = 0, rotations = 0;
    double mcc = -1.0;
    bool formula = true, generate = false, optimalityProven = false;
    QJsonObject search;
    int residualU = 0;
};
// Carries a solution over to `target`, a conjugate (symmetry >= 0) and/or the
// inverse of the cube it was found for, and replays it there.
inline std::optional<ResultData> transformedResult(std::optional<ResultData> data, const PatternState &target,
                                                   TurnMetric metric, bool invert, int symmetry = -1) {
    if (!data)
        return data;
    const auto cube = completeCube(target);
    // A maneuver from a file may end in another holding; undo that first.
    const auto restore = frame_rotations(data->terminal.frame, data->start.frame);
    data->moves.insert(data->moves.end(), restore.begin(), restore.end());
    if (invert)
        data->moves = cube::inverse(data->moves);
    if (symmetry >= 0)
        data->moves = conjugate_moves(data->moves, cube.frame, symmetry);
    const auto terminal = cube::apply(cube, data->moves);
    if (!is_solved(terminal, centersOriented(target)) || !verify_sequence(cube, data->moves, terminal))
        throw std::logic_error(trText("对称或逆置换公式回放验证失败", "Replay of the transformed maneuver failed"));
    data->target = data->start = target;
    data->terminal = pattern_from_cube(terminal, centersOriented(target));
    data->turns = metric_length(data->moves, metric);
    data->rotations = rotation_count(data->moves);
    return data;
}
