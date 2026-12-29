#pragma once
#include "app_common.hpp"
#include "cube_canvas.hpp"
#include "cube/optimal.hpp"
#include "cube/symmetry.hpp"
#include "cube/symmetry_search.hpp"
#include "ui_i18n.hpp"
#include "ui_icons.hpp"
#include <QClipboard>

// One original-style result entry owns its input and its independent searches.
// Switching the optimal checkbox never relabels a two-phase result as optimal.
class ResultRow final : public QFrame {
    PatternState input_;
    bool formula_ = false, generate_ = false, busy_ = false, selected_ = false;
    int number_ = 0;
    TurnMetric metric_ = TurnMetric::Face;
    CubePart part_ = CubePart::All; // pieces the pattern is about
    std::optional<ResultData> ordinary_, optimal_;
    std::vector<std::string> excluded_;
    std::jthread worker_;
    std::uint64_t generation_ = 0;
    double uiScale_ = 1.0;
    CubeCanvas *thumbnail_;
    QLabel *numberLabel_, *formulaLabel_, *nameLabel_;
    UiText statusText_{"状态：尚未运行", "Status: Idle"};
    QLineEdit *name_;
    QCheckBox *optimalBox_;
    QToolButton *run_ = nullptr, *copy_ = nullptr, *direction_;
    bool copiedFeedback_ = false;
    static QIcon runIcon(bool busy, double scale = 1.0) {
        QPixmap image(qRound(48 * scale), qRound(48 * scale));
        image.setDevicePixelRatio(2);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(4.0 / 3.0 * scale, 4.0 / 3.0 * scale);
        if (busy) {
            painter.setPen(QPen(QColor("#b03a37"), 0.85));
            painter.setBrush(QColor("#d9534f"));
            painter.drawRoundedRect(QRectF(4.2, 4.2, 9.6, 9.6), 1.8, 1.8);
        } else {
            QLinearGradient green(4, 2.5, 14, 15.5);
            green.setColorAt(0, QColor("#39c466"));
            green.setColorAt(1, QColor("#1e9649"));
            painter.setBrush(green);
            painter.setPen(QPen(QColor("#197c3c"), 0.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPolygon(QPolygonF{QPointF(5.2, 2.8), QPointF(14.2, 9.0), QPointF(5.2, 15.2)});
        }
        return QIcon(image);
    }
    void setStatus(UiText status) {
        statusText_ = std::move(status);
        render();
    }
    QRectF cubeHitRect() const {
        QRectF bounds;
        for (int sticker = 0; sticker < 54; ++sticker)
            bounds = bounds.united(thumbnail_->stickerPolygon(sticker).boundingRect());
        return bounds.translated(thumbnail_->mapTo(this, QPoint{}));
    }
    void stopAndJoin() {
        // Queued updates from the previous input must not touch a replacement.
        ++generation_;
        if (worker_.joinable()) {
            worker_.request_stop();
            worker_.join();
        }
        setBusy(false);
    }
    template <class F> void post(std::uint64_t generation, F fn) {
        QMetaObject::invokeMethod(
            this,
            [this, generation, fn = std::move(fn)]() mutable {
                if (generation == generation_)
                    fn();
            },
            Qt::QueuedConnection);
    }
    void setBusy(bool busy) {
        busy_ = busy;
        run_->setIcon(runIcon(busy, uiScale_));
        run_->setToolTip(busy ? trUi("停止搜索", "Stop search") : trUi("继续寻找下一条公式", "Find next solution"));
        if (onBusy)
            onBusy();
    }
    void finish(std::uint64_t generation, UiText status) {
        post(generation, [this, status] {
            if (worker_.joinable())
                worker_.join();
            setBusy(false);
            setStatus(status);
            if (onFinished)
                onFinished();
        });
    }
    ResultData ordinaryData(const CubeState &input, std::span<const Move> moves, bool proof = false) const {
        ResultData d;
        d.target = input_;
        d.start = input_;
        d.moves.assign(moves.begin(), moves.end());
        d.formula = false;
        d.generate = false;
        d.turns = metric_length(moves, metric_);
        d.rotations = rotation_count(moves);
        d.terminal = pattern_from_cube(cube::apply(input, moves), centersOriented(input_));
        d.optimalityProven = proof;
        return d;
    }
    // Slice turns, quarter counting and oriented centers have their own solver.
    bool needsMetricSolver() const {
        return metric_ != TurnMetric::Face || centersOriented(input_);
    }
    void showInput() {
        auto shown = input_;
        if (part_ == CubePart::Edges) {
            shown.cp.fill(-1);
            shown.co.fill(-1);
        } else if (part_ == CubePart::Corners) {
            shown.ep.fill(-1);
            shown.eo.fill(-1);
        }
        thumbnail_->setPattern(shown);
    }
    void transformInput(const CubeState &cube, bool invert, int symmetry, const UiText &status) {
        const auto target = pattern_from_cube(cube, centersOriented(input_));
        stopAndJoin();
        auto ordinary = transformedResult(ordinary_, target, metric_, invert, symmetry);
        auto optimal = transformedResult(optimal_, target, metric_, invert, symmetry);
        std::vector<std::string> excluded;
        excluded.reserve(excluded_.size());
        for (const auto &formula : excluded_) {
            auto moves = parse_moves(formula);
            if (invert)
                moves = cube::inverse(moves);
            if (symmetry >= 0)
                moves = conjugate_moves(moves, cube.frame, symmetry);
            excluded.push_back(format_moves(moves));
        }
        input_ = target;
        ordinary_ = std::move(ordinary);
        optimal_ = std::move(optimal);
        excluded_ = std::move(excluded);
        showInput();
        setStatus(status);
    }
    void updateCopyIcon() {
        if (!copy_)
            return;
        const int iconPx = qRound(15 * uiScale_);
        copy_->setIconSize(QSize(iconPx, iconPx));
        if (copiedFeedback_) {
            copy_->setIcon(uiIcon(UiIcon::Check, QColor("#1e9649"), iconPx));
        } else {
            const QColor ink = palette().color(QPalette::ButtonText);
            copy_->setIcon(uiIcon(UiIcon::Copy, ink, iconPx));
        }
    }
    void copyFormula() {
        const auto d = result();
        if (!d)
            return;
        const QString text = qstr(format_moves(d->moves, false));
        if (auto *cb = QGuiApplication::clipboard())
            cb->setText(text);
        copiedFeedback_ = true;
        updateCopyIcon();
        copy_->setToolTip(trUi("已复制：", "Copied: ") +
                          (text.isEmpty() ? trUi("（0 步空公式）", "(0-move empty formula)") : text));
        QPointer<ResultRow> guard(this);
        QTimer::singleShot(1100, this, [guard] {
            if (!guard)
                return;
            guard->copiedFeedback_ = false;
            guard->updateCopyIcon();
            guard->copy_->setToolTip(trUi("复制当前公式", "Copy formula"));
        });
    }
    void layoutChildren() {
        if (!run_)
            return;
        // Keep the original controls, with aligned labels and a compact row.
        // Qt applies monitor DPI after this logical content scale.
        const auto px = [this](double value) { return qRound(value * uiScale_); };
        const int copySpace = (copy_ && copy_->isVisible()) ? px(28) : 0;
        const int formulaWidth = std::max(px(50), width() - px(240) - px(12) - copySpace);
        formulaLabel_->ensurePolished();
        const int formulaHeight =
            std::max(formulaLabel_->fontMetrics().height(), formulaLabel_->heightForWidth(formulaWidth));
        const int extra = std::max(0, formulaHeight - px(42));
        const int bottom = px(64) + extra;
        thumbnail_->setGeometry(px(8), px(10), px(168), px(122));
        numberLabel_->setGeometry(px(5), px(10), px(40), px(24));
        direction_->setGeometry(px(186), px(10), px(50), px(28));
        formulaLabel_->setGeometry(px(240), px(14), formulaWidth, formulaHeight);
        if (copy_)
            copy_->setGeometry(std::max(px(552), width() - px(34)), px(10), px(24), px(24));
        nameLabel_->setGeometry(px(186), bottom, px(50), px(30));
        name_->setGeometry(px(240), bottom, px(210), px(30));
        optimalBox_->setGeometry(px(466), bottom, px(80), px(30));
        run_->setGeometry(px(552), bottom - px(2), px(30), px(30));
        if (height() != px(140) + extra)
            setFixedHeight(px(140) + extra);
    }
    void render() {
        direction_->setText(generate_ ? trUi("生成：", "Gen:") : trUi("求解：", "Solve:"));
        nameLabel_->setText(trUi("名称：", "Name:"));
        optimalBox_->setText(trUi("最优", "Opt"));
        const auto d = result();
        if (!d) {
            if (copy_)
                copy_->setVisible(false);
            formulaLabel_->setText(statusText_.text());
            formulaLabel_->setToolTip(statusText_.text());
            setToolTip(statusText_.text());
            layoutChildren();
            return;
        }
        if (copy_) {
            copy_->setVisible(!formula_);
            if (!formula_)
                updateCopyIcon();
        }
        const auto text = formatDisplayMoves(d->moves, d->formula);
        QString displayed = text + (text.isEmpty() ? "" : "  ") +
                            lengthText(*d);
        if (d->formula && d->mcc >= 0.0)
            displayed += QString("  [MCC %1]").arg(d->mcc, 0, 'f', 1);
        formulaLabel_->setText(displayed);
        layoutChildren();
        QString tip = trUi("%1 步 · %2", "%1 moves · %2")
                          .arg(d->turns)
                          .arg(d->optimalityProven ? trUi("已证明最优", "Optimal proven")
                                                   : trUi("已独立回放验证", "Independently verified"));
        if (d->formula && d->mcc >= 0.0)
            tip += QString(" · MCC %1").arg(d->mcc, 0, 'f', 1);
        formulaLabel_->setToolTip(tip + "\n" + statusText_.text());
        setToolTip(statusText_.text());
    }

  protected:
    void changeEvent(QEvent *event) override {
        QFrame::changeEvent(event);
        if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
            layoutChildren();
    }
    void resizeEvent(QResizeEvent *event) override {
        QFrame::resizeEvent(event);
        layoutChildren();
    }
    void paintEvent(QPaintEvent *event) override {
        QFrame::paintEvent(event);
        if (selected_) {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing, true);
            const auto accent = palette().color(QPalette::Highlight);
            QColor fill = accent;
            fill.setAlpha(20);
            painter.setPen(QPen(accent, std::max(1.2, 1.5 * uiScale_)));
            painter.setBrush(fill);
            painter.drawRoundedRect(
                cubeHitRect().adjusted(-2.5 * uiScale_, -2.5 * uiScale_, 2.5 * uiScale_, 2.5 * uiScale_),
                3.0 * uiScale_, 3.0 * uiScale_);
        }
    }
    void mousePressEvent(QMouseEvent *event) override {
        setFocus(Qt::MouseFocusReason);
        if (cubeHitRect().contains(event->position())) {
            if (event->button() == Qt::RightButton) {
                if (onContext)
                    onContext(this, event->globalPosition().toPoint());
            } else if (onSelect)
                onSelect(this, event->modifiers());
        } else if (event->button() == Qt::LeftButton) {
            if (onClearSelection)
                onClearSelection();
        } else if (event->button() == Qt::RightButton && onBackgroundContext)
            onBackgroundContext(event->globalPosition().toPoint());
        event->accept();
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override {
        // The source output paintbox handles a second click as a normal click.
        mousePressEvent(event);
    }

  public:
    std::function<void(ResultRow *, Qt::KeyboardModifiers)> onSelect;
    std::function<void(ResultRow *, QPoint)> onContext;
    std::function<void()> onClearSelection;
    std::function<void(QPoint)> onBackgroundContext;
    std::function<void(PatternState)> onLoad;
    std::function<void(ResultData)> onReplay;
    std::function<void()> onRun, onBusy, onFinished;
    ResultRow(PatternState input, bool generate, bool formula = false, QWidget *parent = nullptr)
        : QFrame(parent), input_(std::move(input)), formula_(formula), generate_(generate) {
        setObjectName("resultRow");
        setFrameShape(QFrame::NoFrame);
        setFocusPolicy(Qt::ClickFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMinimumWidth(590);
        setFixedHeight(140);
        thumbnail_ = new CubeCanvas(true, this);
        thumbnail_->setView(CubeCanvas::View::Classic);
        thumbnail_->setDrawingMargin(0);
        showInput();
        thumbnail_->setAttribute(Qt::WA_TransparentForMouseEvents);
        numberLabel_ = new QLabel(this);
        numberLabel_->setObjectName("muted");
        numberLabel_->setAttribute(Qt::WA_TransparentForMouseEvents);
        direction_ = new QToolButton(this);
        direction_->setObjectName("resultDirection");
        direction_->setAutoRaise(true);
        direction_->setCursor(Qt::PointingHandCursor);
        direction_->setEnabled(!formula_);
        formulaLabel_ = new QLabel(this);
        formulaLabel_->setObjectName("formulaText");
        formulaLabel_->setWordWrap(true);
        formulaLabel_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        formulaLabel_->setAttribute(Qt::WA_TransparentForMouseEvents);
        nameLabel_ = new QLabel(this);
        nameLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        nameLabel_->setAttribute(Qt::WA_TransparentForMouseEvents);
        name_ = new QLineEdit(this);
        name_->setMaxLength(30);
        optimalBox_ = new QCheckBox(this);
        optimalBox_->setVisible(!formula_);
        run_ = new QToolButton(this);
        run_->setObjectName("resultRun");
        run_->setAutoRaise(true);
        run_->setIconSize(QSize(24, 24));
        run_->setIcon(runIcon(false));
        run_->setVisible(!formula_);
        copy_ = new QToolButton(this);
        copy_->setObjectName("resultCopy");
        copy_->setAutoRaise(true);
        copy_->setCursor(Qt::PointingHandCursor);
        copy_->setToolTip(trUi("复制当前公式", "Copy formula"));
        copy_->setVisible(false);
        connect(copy_, &QToolButton::clicked, this, [this] { copyFormula(); });
        connect(run_, &QToolButton::clicked, this, [this] {
            if (busy_)
                stop();
            else if (onRun) {
                if (wantsOptimal() && optimal_ && optimal_->optimalityProven &&
                    QMessageBox::question(
                        this, trUi("继续搜索", "Find Next Solution"),
                        trUi("当前公式已证明最优，继续搜索得到的下一条公式可能不再最优。是否继续？",
                             "The maneuver already is optimal. If you proceed you may lose optimality. Proceed?"),
                        QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
                    return;
                onRun();
            }
        });
        connect(optimalBox_, &QCheckBox::toggled, this, [this] {
            stop();
            if (!optimalBox_->isChecked() && optimal_ && optimal_->optimalityProven) {
                QSignalBlocker blocked(optimalBox_);
                optimalBox_->setChecked(true);
            }
            render();
        });
        connect(direction_, &QToolButton::clicked, this, [this] {
            generate_ = !generate_;
            render();
        });
        setUiScale(1.0);
        retranslateUi();
    }
    ~ResultRow() override {
        stop();
        if (worker_.joinable())
            worker_.join();
    }
    void retranslateUi() {
        direction_->setToolTip(trUi("切换显示求解 / 生成公式", "Toggle Solve / Generator display"));
        optimalBox_->setToolTip(trUi("使用原版三轴下界的精确最优搜索；勾选后点击运行箭头",
                                     "Exact optimal solver with 3-axis bounds; check and click Run"));
        run_->setToolTip(busy_ ? trUi("停止搜索", "Stop search") : trUi("继续寻找下一条公式", "Find next solution"));
        if (copy_ && !copiedFeedback_)
            copy_->setToolTip(trUi("复制当前公式", "Copy formula"));
        render();
    }
    void setUiScale(double scale) {
        uiScale_ = std::clamp(scale, .75, 2.0);
        const auto px = [this](double value) { return qRound(value * uiScale_); };
        setMinimumWidth(px(590));
        setStyleSheet(QString("QFrame#resultRow { font-family:'Segoe UI','Microsoft YaHei UI','Microsoft YaHei'; } "
                              "QFrame#resultRow QLabel, QFrame#resultRow QLineEdit, "
                              "QFrame#resultRow QCheckBox, QFrame#resultRow QToolButton { font-size:%1px; } "
                              "QFrame#resultRow QLabel#formulaText { font-family:'Consolas','Segoe UI','Microsoft YaHei UI'; font-size:%1px; } "
                              "QFrame#resultRow QLabel#muted { font-size:%2px; } "
                              "QFrame#resultRow QLineEdit { padding:%3px %4px; min-height:%5px; } "
                              "QFrame#resultRow QCheckBox { spacing:%4px; } "
                              "QFrame#resultRow QCheckBox::indicator { width:%6px; height:%6px; }")
                          .arg(px(15))
                          .arg(px(13))
                          .arg(px(3))
                          .arg(px(6))
                          .arg(px(19))
                          .arg(px(13)));
        direction_->setStyleSheet(QString("QToolButton { padding:0; min-height:%1px; font-size:%2px; }")
                                      .arg(px(20))
                                      .arg(px(15)));
        run_->setStyleSheet(QString("QToolButton { padding:0; min-height:%1px; }").arg(px(20)));
        run_->setIconSize(QSize(px(24), px(24)));
        run_->setIcon(runIcon(busy_, uiScale_));
        if (copy_) {
            copy_->setStyleSheet(
                QString("QToolButton { padding:0; min-height:%1px; border-radius:%2px; }")
                    .arg(px(18))
                    .arg(px(4)));
            updateCopyIcon();
        }
        layoutChildren();
    }
    double uiScale() const noexcept {
        return uiScale_;
    }
    void setNumber(int n) {
        number_ = n;
        numberLabel_->setText(QString::number(n) + ".");
    }
    int number() const {
        return number_;
    }
    CubeCanvas *thumbnail() const {
        return thumbnail_;
    }
    const PatternState &input() const {
        return input_;
    }
    void replaceInput(PatternState input, bool resetControls = true) {
        if (!formula_)
            (void)completeCube(input);
        stopAndJoin();
        input_ = std::move(input);
        ordinary_.reset();
        optimal_.reset();
        excluded_.clear();
        if (resetControls) {
            QSignalBlocker blocked(optimalBox_);
            optimalBox_->setChecked(false);
            setSelected(false);
        }
        part_ = CubePart::All;
        showInput();
        setStatus({"状态：尚未运行", "Status: Idle"});
    }
    void invertInput() {
        if (formula_)
            throw std::invalid_argument(trText("不完整魔方结果不能使用逆置换。", "Results of incomplete cubes cannot be inverted."));
        transformInput(inverse_cube(completeCube(input_)), true, -1,
                       {"已逆置换；已有公式均已独立回放验证", "Inverted; solutions verified"});
    }
    void conjugateInput(int symIndex) {
        if (formula_)
            throw std::invalid_argument(trText("不完整魔方结果不能使用对称变换。", "Results of incomplete cubes cannot be transformed."));
        transformInput(conjugate_cube(completeCube(input_), symIndex), false, symIndex,
                       {"已对称变换；已有公式均已独立回放验证", "Transformed; solutions verified"});
    }
    const std::optional<ResultData> &ordinaryResultRaw() const noexcept {
        return ordinary_;
    }
    const std::optional<ResultData> &optimalResultRaw() const noexcept {
        return optimal_;
    }
    TurnMetric metric() const noexcept {
        return metric_;
    }
    // Set before the row has any result: lengths are not converted.
    void setMetric(TurnMetric metric) {
        metric_ = metric;
    }
    CubePart part() const noexcept {
        return part_;
    }
    void setPart(CubePart part) {
        part_ = part;
        showInput();
    }
    // Length as the original writes it, e.g. (20f*), (17s) or (24q).
    QString lengthText(const ResultData &data) const {
        const auto suffix = data.formula ? metric_suffix(TurnMetric::Face) : metric_suffix(metric_);
        return QString("(%1%2%3)").arg(data.turns).arg(qstr(suffix), data.optimalityProven ? "*" : "");
    }
    void restoreResultsRaw(std::optional<ResultData> ordinary, std::optional<ResultData> optimal) {
        ordinary_ = std::move(ordinary);
        optimal_ = std::move(optimal);
        if (optimal_ && optimal_->optimalityProven) {
            QSignalBlocker blocked(optimalBox_);
            optimalBox_->setChecked(true);
        }
        if (ordinary_ || optimal_)
            setStatus(optimal_ && optimal_->optimalityProven
                          ? UiText("已验证 · 已证明最优 (*)", "Verified · Optimal proven (*)")
                          : UiText("已验证", "Verified"));
        render();
    }
    bool isFormula() const {
        return formula_;
    }
    bool generated() const {
        return generate_;
    }
    bool busy() const {
        return busy_;
    }
    bool selected() const {
        return selected_;
    }
    void setSelected(bool selected) {
        selected_ = selected;
        setProperty("selected", selected);
        style()->unpolish(this);
        style()->polish(this);
        update();
    }
    QString patternName() const {
        return name_->text();
    }
    void setPatternName(const QString &name) {
        name_->setText(name);
    }
    bool wantsOptimal() const {
        return optimalBox_->isChecked();
    }
    void setOptimal(bool value) {
        optimalBox_->setChecked(value);
    }
    void setAppearance(bool dark, const std::array<QColor, 7> &colors) {
        thumbnail_->setDarkMode(dark);
        thumbnail_->setColors(colors);
        updateCopyIcon();
    }
    void setViewMode(CubeCanvas::View view) {
        thumbnail_->setView(view);
        thumbnail_->setDrawingMargin(view == CubeCanvas::View::Classic ? 0 : 3);
        update();
    }
    void setViewMode(int index) {
        const auto view = index == 1 ? CubeCanvas::View::Net2D
                        : index == 2 ? CubeCanvas::View::Cube3D
                                     : CubeCanvas::View::Classic;
        setViewMode(view);
    }
    void setCamera(double yaw, double pitch, double zoom = 1.0) {
        thumbnail_->setCamera(yaw, pitch, zoom);
        update();
    }
    void setFormulaResult(ResultData data) {
        ordinary_ = std::move(data);
        setStatus(UiText("已验证 · %1 步", "Verified · %1 moves").arg(ordinary_->turns));
        render();
    }
    std::optional<ResultData> result(bool bestAvailable = false) const {
        auto data = bestAvailable                   ? (optimal_ ? optimal_ : ordinary_)
                    : (!formula_ && wantsOptimal()) ? optimal_
                                                    : ordinary_;
        if (data && !formula_) {
            data->generate = generate_;
            if (generate_) {
                const bool centers = centersOriented(input_);
                data->moves = cube::inverse(data->moves);
                CubeState start;
                start.frame = data->terminal.frame; // the holding the solver ended in
                data->start = pattern_from_cube(start, centers);
                const auto end = cube::apply(start, data->moves);
                const auto wanted = completeCube(input_);
                if (end.cubies != wanted.cubies || (centers && end.center_ori != wanted.center_ori) ||
                    end.frame != wanted.frame || !verify_sequence(start, data->moves, end))
                    throw std::logic_error(trText("生成公式回放验证失败", "Replay of the generator failed"));
                data->terminal = pattern_from_cube(end, centers);
            }
        }
        return data;
    }
    void restoreResult(ResultData data) {
        if (data.formula) {
            setFormulaResult(std::move(data));
            return;
        }
        if (data.generate)
            data.moves = cube::inverse(data.moves);
        data.generate = false;
        data.start = input_;
        data.terminal = pattern_from_cube(cube::apply(completeCube(input_), data.moves), centersOriented(input_));
        if (data.optimalityProven) {
            optimal_ = data;
            optimalBox_->setChecked(true);
        } else
            ordinary_ = data;
        setStatus(data.optimalityProven ? UiText("已验证 · 已证明最优 (*)", "Verified · Optimal proven (*)")
                                        : UiText("已验证 · 从文件载入", "Verified · Loaded from file"));
        render();
    }
    void stop() {
        if (busy_) {
            worker_.request_stop();
            run_->setToolTip(trUi("正在停止…", "Stopping…"));
            setStatus({"正在停止…", "Stopping…"});
        }
    }
    void start(TwoPhaseOptions options, OptimalOptions optimum) {
        if (busy_ || formula_)
            return;
        if (worker_.joinable())
            worker_.join();
        const auto input = completeCube(input_);
        const bool optimal = wantsOptimal();
        const bool hadOrdinary = ordinary_.has_value();
        const std::optional<int> shownTurns = optimal_ ? std::optional(optimal_->turns) : std::nullopt;
        const auto generation = ++generation_;
        const auto tables = fsPath(tableDirectory());
        if (optimal) {
            optimum.excluded_solutions = excluded_;
            // One that came from a file has not been excluded by a search yet.
            if (optimal_ && optimal_->optimalityProven)
                if (const auto shown = format_moves(optimal_->moves); std::ranges::find(excluded_, shown) == excluded_.end())
                    optimum.excluded_solutions.push_back(shown);
            // Usable as an upper bound only in the notation this solver writes.
            if (ordinary_ && ordinary_->terminal.frame == input_.frame &&
                (needsMetricSolver() || std::ranges::all_of(ordinary_->moves, [](Move m) {
                     return face_names.find(m.symbol) != std::string_view::npos;
                 })))
                optimum.initial_solution = ordinary_->moves;
        } else if (ordinary_)
            options.max_moves = std::min(options.max_moves, std::max(0, ordinary_->turns - 1));
        setBusy(true);
        setStatus({"正在准备搜索…", "Preparing search…"});
        const bool special = needsMetricSolver(), centers = centersOriented(input_);
        worker_ = std::jthread([this, input, options, optimum, optimal, hadOrdinary, shownTurns, tables, special, centers,
                                metric = metric_, generation](std::stop_token stop) {
            try {
                auto preparation = [this, generation, special](std::string_view) {
                    post(generation, [this, special] {
                        setStatus(special ? UiText("正在生成此计步方式的剪枝表…", "Building the tables of this turn metric…")
                                          : UiText("正在载入原版剪枝表…", "Loading the original pruning tables…"));
                    });
                };
                if (optimal) {
                    const auto showProgress = [this, generation](const OptimalProgress &p) {
                        post(generation, [this, p] {
                            setStatus(UiText("最优搜索：深度 %1 · %2 节点 · %3 秒", "Optimal search: depth %1 · %2 nodes · %3 s")
                                          .arg(p.depth)
                                          .arg(p.nodes)
                                          .arg(p.elapsed.count() / 1000.0, 0, 'f', 1));
                        });
                    };
                    const auto report =
                        special ? MetricSolver(metric, preparation, stop)
                                      .solve_optimal(input, centers, optimum, stop, showProgress)
                                : OptimalSolver(tables, preparation, stop).solve(input, optimum, stop, showProgress);
                    // An interrupted search only hands back the ordinary solution.
                    const bool kept = shownTurns && report.stop_reason != OptimalStop::found &&
                                      (!report.solved || *shownTurns <= report.solution.turn_count);
                    if (report.solved && !kept) {
                        auto data = ordinaryData(input, report.solution.moves, report.optimality_proven);
                        data.turns = report.solution.turn_count;
                        post(generation, [this, data, reason = report.stop_reason] {
                            optimal_ = data;
                            if (reason == OptimalStop::found)
                                excluded_.push_back(format_moves(data.moves));
                            render();
                        });
                    }
                    auto status = report.optimality_proven ? UiText("已证明最优 (*)", "Optimality proved (*)")
                                  : kept ? UiText("没有新的公式，已有公式保留", "No new maneuver, the previous one is kept")
                                  : report.solved ? UiText("已有有效公式，尚未证明最优", "Maneuver found, not proved optimal")
                                                  : UiText("当前范围内未找到新公式", "No new maneuver within the limits");
                    if (report.stop_reason == OptimalStop::cancelled)
                        status += UiText(" · 已停止", " · stopped");
                    if (report.stop_reason == OptimalStop::time_limit ||
                        report.stop_reason == OptimalStop::node_limit)
                        status += UiText(" · 达到搜索限制", " · search limit reached");
                    finish(generation, status);
                } else {
                    const auto showSolution = [this, input, generation](const TwoPhaseSolution &solution) {
                        auto data = ordinaryData(input, solution.moves);
                        data.turns = solution.turn_count;
                        post(generation, [this, data] {
                            ordinary_ = data;
                            render();
                        });
                    };
                    const auto report =
                        special ? MetricSolver(metric, preparation, stop).solve(input, centers, options, stop, showSolution)
                                : TwoPhaseSolver(tables, preparation, stop).solve(input, options, stop, showSolution);
                    auto status = report.solved ? UiText("已独立回放验证", "Independently verified")
                                  : hadOrdinary ? UiText("当前搜索限制内未找到更短公式", "No shorter maneuver within the limits")
                                                : UiText("当前搜索限制内未找到公式", "No maneuver within the limits");
                    if (report.stop_reason == TwoPhaseStop::cancelled)
                        status = {"搜索已停止，已有公式保留", "Search stopped, maneuvers kept"};
                    finish(generation, status);
                }
            } catch (const std::exception &e) {
                finish(generation,
                       stop.stop_requested() ? UiText("搜索已停止", "Search stopped")
                                             : UiText("搜索失败：", "Search failed: ") + errorText(e.what()));
            }
        });
    }
};
