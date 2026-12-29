#pragma once
#include "app_common.hpp"
#include "app_theme.hpp"
#include "cube_canvas.hpp"
#include "editor_state.hpp"
#include "result_row.hpp"
#include "cube/symmetry.hpp"
#include "cube/symmetry_search.hpp"
#include "formula_window.hpp"
#include "formula_settings.hpp"
#include "original_editor_view.hpp"
#include "mode_choice.hpp"
#include "pattern_editor_dialog.hpp"
#include "symmetry_editor_dialog.hpp"
#include "theme_toggle.hpp"
#include "ui_i18n.hpp"
#include "ui_icons.hpp"
#include "web_server.hpp"
#include "xcross_dialog.hpp"
#include <QKeySequenceEdit>
#include <QPlainTextEdit>
#include <QPrintDialog>
#include <QPageSetupDialog>
#include <QPrinter>
#include <QShortcut>
#include <QTextDocument>
#include <QTextEdit>
#include <QScopeGuard>
#include <bit>
#include <set>
#include <map>
#include <deque>

class MoveButton final : public QPushButton {
    char symbol_;
    bool rightDown_ = false;

  protected:
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::RightButton) {
            rightDown_ = true;
            setText(QString(symbol_) + "'");
            setDown(true);
            e->accept();
        } else
            QPushButton::mousePressEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (e->button() == Qt::RightButton && rightDown_) {
            rightDown_ = false;
            setText(QString(symbol_));
            setDown(false);
            if (onMove)
                onMove({symbol_, 3});
            e->accept();
        } else
            QPushButton::mouseReleaseEvent(e);
    }

  public:
    std::function<void(Move)> onMove;
    explicit MoveButton(char symbol, QWidget *parent = nullptr)
        : QPushButton(QString(symbol), parent), symbol_(symbol) {
        setObjectName("moveButton");
        setProperty("symbol", QString(symbol));
        setMinimumSize(35, 25);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        connect(this, &QPushButton::clicked, this, [this] {
            if (onMove)
                onMove({symbol_, 1});
        });
    }
};

class MainWindow final : public QMainWindow {
    std::string raw_ = format_facelets(solved_facelets());
    std::array<std::int8_t, 6> centers_{};
    std::array<std::int8_t, 6> rememberedCenters_{};
    // User-specified default palette, in logical URFDLB order.
    std::array<QColor, 7> colors_ = {QColor(255, 255, 255), QColor(238, 0, 0),   QColor(0, 216, 0),
                                     QColor(254, 254, 0),   QColor(255, 161, 0), QColor(0, 0, 242),
                                     QColor("#808080")};
    char brush_ = 'U';
    bool dark_ = false, english_ = false, closing_ = false;
    int currentView_ = 0;
    bool dirty_ = false;
    bool loading_ = false, cancelLoad_ = false;
    QSettings preferences_;
    QString currentFile_;
    QSplitter *split_;
    QWidget *left_, *right_;
    QVBoxLayout *ordinaryRows_;
    QScrollArea *ordinaryScroll_;
    QPointer<FormulaWindow> formulaPanel_;
    QPointer<PatternEditorDialog> patternEditor_;
    QPointer<SymmetryEditorDialog> symmetryEditor_;
    WebServer *webServer_ = nullptr;
    std::map<ResultRow *, WebServer::Reply> webReplies_;
    OriginalEditorView *editorView_;
    struct EditorSnapshot {
        std::string raw;
        std::array<std::int8_t, 6> centers{};
        std::array<std::int8_t, 6> remembered{};
        bool operator==(const EditorSnapshot &) const = default;
    };
    std::vector<EditorSnapshot> undoStack_, redoStack_;
    static constexpr std::size_t kMaxUndoHistory = 100;
    bool skipIsoOnLoad_ = false, isoIncludeInverse_ = false;
    int runningSearches_ = 0;
    QWidget *cornerBar_ = nullptr;
    QToolButton *langToggle_ = nullptr;
    QToolButton *themeToggle_ = nullptr;
    double uiScale_ = 1.0;
    bool scalePending_ = false, scaling_ = false;
    struct LayoutScale {
        QLayout *layout;
        QMargins margins;
        int spacing;
    };
    std::vector<LayoutScale> scalableLayouts_;
    struct BilingualAction {
        QAction *action;
        const char *zh;
        const char *en;
    };
    std::vector<BilingualAction> menuTexts_;
    struct ShortcutBinding {
        QString id;
        const char *zh;
        const char *en;
        QKeySequence defaultKey;
        QKeySequence currentKey;
        std::function<void()> trigger;
        QShortcut *primary = nullptr;
        QShortcut *alt = nullptr;
    };
    std::vector<ShortcutBinding> shortcuts_;
    QMenu *fileMenu_ = nullptr, *editMenu_ = nullptr, *runMenu_ = nullptr, *optionsMenu_ = nullptr,
          *helpMenu_ = nullptr, *viewsMenu_ = nullptr, *perfMenu_ = nullptr;
    QAction *nightAction_ = nullptr, *toggleLeftAction_ = nullptr;
    QMenu *paletteMenu_ = nullptr;
    std::array<QAction *, 3> paletteActions_{};
    QAction *stickerLettersAction_ = nullptr;
    bool stickerLetters_ = false;
    std::array<QAction *, 3> viewActions_{};
    std::array<QAction *, 3> perfActions_{};
    QGroupBox *selectBox_ = nullptr, *moveBox_ = nullptr, *resetBox_ = nullptr, *inputBox_ = nullptr;
    QLineEdit *formulaInput_;
    // Recently applied formulas, newest first (Up / Down in the input box).
    QStringList formulaHistory_;
    int formulaHistoryIndex_ = -1;
    QString formulaHistoryDraft_;
    static constexpr int kMaxFormulaHistory = 30;
    QAction *undoAction_ = nullptr, *redoAction_ = nullptr;
    QPushButton *solve_, *generate_;
    QPushButton *applyButton_ = nullptr, *inverseButton_ = nullptr;
    std::array<QPushButton *, 9> resetButtons_{};
    QToolButton *presetZbls_ = nullptr, *presetOll_ = nullptr, *presetF2l_ = nullptr,
                *presetOllcp_ = nullptr, *presetXCross_ = nullptr;
    std::vector<ResultRow *> rows_;
    ResultRow *anchor_ = nullptr;
    TwoPhaseOptions twoPhase_;
    int quarterTarget_ = 26; // original stopAtQ; quarter-turn lengths are longer
    TurnMetric metric_ = TurnMetric::Face;
    QAction *sliceAction_ = nullptr, *quarterAction_ = nullptr;
    OptimalOptions optimal_;
    QTimer replayTimer_, autorunTimer_;
    std::optional<ResultData> replay_;
    std::size_t replayPosition_ = 0;
    bool autoRun_ = false, autoOptimal_ = false;
    int maxThreads_ = 4;
    std::set<ResultRow *> autoAttempted_;
    std::map<ResultRow *, int> autoLengths_;
    std::size_t autoIndex_ = 0;
    struct QueuedSearch {
        ResultRow *row = nullptr;
        TwoPhaseOptions options{};
        bool optimal = false;
    };
    std::deque<QueuedSearch> searchQueue_;
    bool pumpingSearches_ = false;
    QPrinter printer_;
    static QString settingsFile() {
        const auto path = QApplication::instance()->property("testMode").toBool()
                              ? QString::fromUtf8(CUBE_PROJECT_ROOT) + "/temp/ui-v2-test.ini"
                              : baseDirectory() + "/data/preferences.ini";
        QDir().mkpath(QFileInfo(path).absolutePath());
        return path;
    }
    void warn(const QString &message) {
        QMessageBox::warning(this, "Cube Explorer", message);
    }
    void refresh() {
        if (std::any_of(centers_.begin(), centers_.end(), [](int n) { return n >= 0; }))
            rememberedCenters_ = centers_;
        editorView_->setFacelets(raw_, centers_);
        editorView_->setBrush(brush_);
        updateUndoRedoUi();
    }
    EditorSnapshot currentSnapshot() const {
        return {raw_, centers_, rememberedCenters_};
    }
    void updateUndoRedoUi() {
        if (editorView_)
            editorView_->setUndoRedoEnabled(!undoStack_.empty(), !redoStack_.empty());
        if (undoAction_)
            undoAction_->setEnabled(!undoStack_.empty());
        if (redoAction_)
            redoAction_->setEnabled(!redoStack_.empty());
    }
    void pushUndoSnapshot() {
        const auto snap = currentSnapshot();
        if (!undoStack_.empty() && undoStack_.back() == snap)
            return;
        undoStack_.push_back(snap);
        if (undoStack_.size() > kMaxUndoHistory)
            undoStack_.erase(undoStack_.begin());
        redoStack_.clear();
        updateUndoRedoUi();
    }
    void applyEditorSnapshot(const EditorSnapshot &snap) {
        stopReplay();
        raw_ = snap.raw;
        centers_ = snap.centers;
        rememberedCenters_ = snap.remembered;
        dirty_ = true;
        refresh();
    }
    void undoEditor() {
        if (undoStack_.empty())
            return;
        redoStack_.push_back(currentSnapshot());
        const auto prev = std::move(undoStack_.back());
        undoStack_.pop_back();
        applyEditorSnapshot(prev);
    }
    void redoEditor() {
        if (redoStack_.empty())
            return;
        undoStack_.push_back(currentSnapshot());
        const auto next = std::move(redoStack_.back());
        redoStack_.pop_back();
        applyEditorSnapshot(next);
    }
    static bool isTextInputWidget(const QWidget *widget) {
        for (const QWidget *cur = widget; cur; cur = cur->parentWidget()) {
            if (qobject_cast<const QLineEdit *>(cur) || qobject_cast<const QTextEdit *>(cur) ||
                qobject_cast<const QPlainTextEdit *>(cur) || qobject_cast<const QAbstractSpinBox *>(cur))
                return true;
        }
        return false;
    }
    void applyEditorMoves(std::span<const Move> moves) {
        if (std::none_of(centers_.begin(), centers_.end(), [](int n) { return n >= 0; })) {
            auto shadow = raw_;
            editor::apply_moves_raw(shadow, rememberedCenters_, moves);
        }
        editor::apply_moves_raw(raw_, centers_, moves);
    }
    void showStatistics() {
        std::map<int, int> optimal, ordinary, formula;
        const auto suffix = qstr(metric_suffix(metric_));
        int unsolved = 0;
        for (const auto *row : rows_) {
            const auto result = row->result(true);
            if (!result) {
                ++unsolved;
                continue;
            }
            auto &distribution = result->formula ? formula : result->optimalityProven ? optimal : ordinary;
            ++distribution[result->turns];
        }
        QString text = trUi("魔方数量：%1\n尚未求解的魔方：%2\n", "Number of cubes: %1\nUnsolved cubes: %2\n").arg(rows_.size()).arg(unsolved);
        const auto append = [&text](const QString &title, const std::map<int, int> &counts, const QString &unit) {
            int total = 0;
            for (const auto &[depth, n] : counts)
                total += n;
            text += trUi("\n%1：%2\n\n", "\n%1: %2\n\n").arg(title).arg(total);
            for (const auto &[depth, n] : counts)
                text += trUi("%1%2：%3\n", "%1%2: %3\n").arg(depth).arg(unit).arg(n);
        };
        append(trUi("已最优求解的魔方", "Optimally solved cubes"), optimal, suffix + "*");
        append(trUi("已用二阶段算法求解的魔方", "Cubes solved by the Two-Phase-Algorithm"), ordinary, suffix);
        if (!formula.empty())
            append(trUi("公式求解结果", "Formula search results"), formula, "f");
        QDialog dialog(this);
        dialog.setWindowTitle(trUi("搜索统计", "Statistics"));
        dialog.resize(qRound(510 * uiScale_), qRound(520 * uiScale_));
        auto *layout = new QVBoxLayout(&dialog);
        auto *output = new QPlainTextEdit(text);
        output->setObjectName("searchStatistics");
        output->setReadOnly(true);
        layout->addWidget(output);
        auto *close = new QDialogButtonBox(QDialogButtonBox::Close);
        connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        layout->addWidget(close);
        dialog.exec();
    }
    void updateBusy() {
        int running = 0;
        for (auto *row : rows_)
            if (row->busy())
                ++running;
        if (formulaPanel_ && formulaPanel_->busy())
            ++running;
        runningSearches_ = running;
        updateStatusHint();
        pumpSearches();
    }
    // Idle status line: a short summary, or the one rule for the held modifier.
    QString statusHintText(Qt::KeyboardModifiers modifiers) const {
        if (modifiers.testFlag(Qt::ShiftModifier))
            return trUi("Shift＋左键：忽略朝向，只限定这是哪一块（与 Ctrl 同按时 Shift 优先）",
                        "Shift+Left: ignore orientation, constrain only which piece it is (wins over Ctrl)");
        if (modifiers.testFlag(Qt::ControlModifier))
            return trUi("Ctrl＋左键：仅标朝向，此贴纸必须显示画笔色，不限定是哪一块",
                        "Ctrl+Left: orientation only, this sticker must show the brush color, any piece");
        return trUi("左键染色 · 右键清空 · 1–6 选色 · 按住 Shift / Ctrl 查看标记说明",
                    "Left: paint · Right: clear · 1-6: pick color · Hold Shift / Ctrl for marker help");
    }
    void updateStatusHint() {
        if (!statusBar())
            return;
        statusBar()->showMessage(runningSearches_
                                     ? trUi("%1 个搜索正在运行", "%1 search(es) running").arg(runningSearches_)
                                     : statusHintText(QGuiApplication::queryKeyboardModifiers()));
    }
    bool countsQuarters() const {
        return metric_ == TurnMetric::Quarter || metric_ == TurnMetric::QuarterSlice;
    }
    // Two-phase limits in the current metric. The defaults suit face turns
    // without center orientations; other searches start with longer maneuvers.
    TwoPhaseOptions searchOptions(const ResultRow *row = nullptr) const {
        static const TwoPhaseOptions standard;
        auto options = twoPhase_;
        if (countsQuarters())
            options.target_moves = quarterTarget_;
        if (countsQuarters() || (row && centersOriented(row->input()))) {
            if (options.max_moves == standard.max_moves)
                options.max_moves = 50;
            if (options.max_phase1_moves == standard.max_phase1_moves)
                options.max_phase1_moves = 30;
        }
        return options;
    }
    // Lengths of different metrics cannot stand side by side, so the original
    // switches only while the main window is empty.
    bool setMetric(TurnMetric metric) {
        const bool changed = metric != metric_;
        const bool allowed = !changed || rows_.empty();
        if (allowed) {
            metric_ = metric;
            preferences_.setValue("Options/SliceMoves", allows_slices(metric_));
            preferences_.setValue("Options/QuarterTurns", countsQuarters());
        }
        for (auto [action, on] : {std::pair{sliceAction_, allows_slices(metric_)}, std::pair{quarterAction_, countsQuarters()}})
            if (action) {
                const QSignalBlocker blocked(action);
                action->setChecked(on);
            }
        return allowed;
    }
    void toggleMetric() {
        const bool slices = sliceAction_->isChecked(), quarters = quarterAction_->isChecked();
        if (!setMetric(quarters ? (slices ? TurnMetric::QuarterSlice : TurnMetric::Quarter)
                                : (slices ? TurnMetric::FaceSlice : TurnMetric::Face)))
            warn(trUi("切换计步方式前请先清空主窗口。", "Empty the Main Window before switching the search mode!"));
    }
    void queueSearch(ResultRow *row) {
        std::erase_if(searchQueue_, [row](const auto &j) { return j.row == row; });
        searchQueue_.push_back({row, searchOptions(row), row->wantsOptimal()});
        pumpSearches();
    }
    void pumpSearches() {
        if (closing_ || loading_ || pumpingSearches_ || searchQueue_.empty())
            return;
        pumpingSearches_ = true;
        auto guard = qScopeGuard([this] { pumpingSearches_ = false; });
        int running =
            static_cast<int>(std::count_if(rows_.begin(), rows_.end(), [](auto *r) { return r->busy(); }));
        while (!searchQueue_.empty() && running < maxThreads_) {
            const auto job = searchQueue_.front();
            searchQueue_.pop_front();
            if (std::find(rows_.begin(), rows_.end(), job.row) == rows_.end() || job.row->busy())
                continue;
            auto options = optimal_;
            if (job.optimal && running + searchQueue_.size() > 0)
                options.max_threads = std::max(1, int(recommended_worker_count(true)) /
                    std::min(maxThreads_, running + 1 + int(searchQueue_.size())));
            job.row->setOptimal(job.optimal);
            job.row->start(job.options, options);
            ++running;
        }
    }
    void updateToggleLeftText() {
        if (!toggleLeftAction_)
            return;
        const bool hidden = !left_ || left_->isHidden();
        toggleLeftAction_->setText(
            hidden ? trUi("展开主窗口", "Expand Main Window")
                   : trUi("收起主窗口", "Collapse Main Window"));
    }
    void showLeft(int = 0) {
        const bool wasHidden = left_->isHidden();
        setMinimumSize(840, 530);
        left_->show();
        updateToggleLeftText();
        if (wasHidden) {
            const auto available = screen()->availableGeometry();
            const auto desired = qRound(1120 * uiScale_);
            const auto desiredHeight = qRound(730 * uiScale_);
            resize(std::min(desired, std::max(minimumWidth(), available.width() - 36)),
                   std::min(desiredHeight, std::max(minimumHeight(), available.height() - 44)));
            split_->setSizes({std::max(540, width() - qRound(510 * uiScale_)), qRound(510 * uiScale_)});
            updateScale(true);
            QTimer::singleShot(0, this, [this] {
                const auto available = screen()->availableGeometry();
                move(available.center() - QPoint(frameGeometry().width() / 2, frameGeometry().height() / 2));
            });
        }
    }
    void hideLeft() {
        left_->hide();
        updateToggleLeftText();
        setMinimumSize(380, 530);
        resize(qRound(510 * uiScale_), qRound(730 * uiScale_));
        updateScale(true);
    }
    void updateScale(bool force = false) {
        if (scaling_ || scalableLayouts_.empty())
            return;
        const double scale =
            std::clamp(std::min(width() / (left_->isHidden() ? 510.0 : 1120.0), height() / 730.0), .75, 2.0);
        if (!force && std::abs(scale - uiScale_) < .01)
            return;
        scaling_ = true;
        auto guard = qScopeGuard([this] { scaling_ = false; });
        uiScale_ = scale;
        auto px = [scale](int value) { return qRound(value * scale); };
        right_->setMaximumWidth(px(510));
        for (const auto &item : scalableLayouts_) {
            const auto m = item.margins;
            item.layout->setContentsMargins(px(m.left()), px(m.top()), px(m.right()), px(m.bottom()));
            if (item.spacing >= 0)
                item.layout->setSpacing(px(item.spacing));
        }
        for (auto *button : right_->findChildren<QPushButton *>()) {
            if (dynamic_cast<MoveButton *>(button))
                button->setMinimumSize(px(35), px(25));
            else if (button->objectName() == "resetButton") {
                const bool narrow = button->property("resetPieces").toInt() != 0;
                button->setMinimumWidth(px(narrow ? 25 : 62));
                if (narrow)
                    button->setMaximumWidth(px(27));
                button->setStyleSheet(QString("padding:%1px %2px;").arg(px(2)).arg(px(1)));
            }
        }
        if (langToggle_) {
            langToggle_->setFixedHeight(px(26));
            langToggle_->setIconSize(QSize(px(14), px(14)));
        }
        if (themeToggle_) {
            themeToggle_->setFixedSize(px(28), px(26));
            themeToggle_->setIconSize(QSize(px(17), px(17)));
        }
        if (cornerBar_ && cornerBar_->layout()) {
            cornerBar_->layout()->setContentsMargins(0, px(2), px(6), px(2));
            cornerBar_->layout()->setSpacing(px(4));
            cornerBar_->adjustSize();
        }
        changeAppearance(dark_);
        if (!left_->isHidden())
            split_->setSizes({std::max(1, width() - px(510)), px(510)});
        right_->updateGeometry();
    }
    void updateActionIcons() {
        const auto px = [this](int value) { return std::max(12, qRound(value * uiScale_)); };
        const QColor ink = palette().color(QPalette::ButtonText);
        const QColor accentInk = palette().color(QPalette::Link);
        const QColor mutedInk = dark_ ? QColor("#9cb0c6") : QColor("#53687e");
        if (solve_) {
            solve_->setIcon(uiIcon(UiIcon::Sparkles, accentInk, px(16)));
            solve_->setIconSize(QSize(px(16), px(16)));
        }
        if (generate_) {
            generate_->setIcon(uiIcon(UiIcon::Generate, accentInk, px(16)));
            generate_->setIconSize(QSize(px(16), px(16)));
        }
        if (applyButton_) {
            applyButton_->setIcon(uiIcon(UiIcon::Apply, ink, px(14)));
            applyButton_->setIconSize(QSize(px(14), px(14)));
        }
        if (inverseButton_) {
            inverseButton_->setIcon(uiIcon(UiIcon::Inverse, mutedInk, px(14)));
            inverseButton_->setIconSize(QSize(px(14), px(14)));
        }
        if (resetButtons_[0]) {
            resetButtons_[0]->setIcon(uiIcon(UiIcon::Eraser, mutedInk, px(14)));
            resetButtons_[3]->setIcon(uiIcon(UiIcon::Clean, mutedInk, px(14)));
            resetButtons_[6]->setIcon(uiIcon(UiIcon::Random, mutedInk, px(14)));
            for (int row : {0, 3, 6})
                resetButtons_[row]->setIconSize(QSize(px(14), px(14)));
        }
        if (langToggle_)
            langToggle_->setIcon(uiIcon(UiIcon::Globe, mutedInk, px(14)));
        if (presetZbls_) {
            presetZbls_->setIcon(uiIcon(UiIcon::Layers, mutedInk, px(13)));
            presetOll_->setIcon(uiIcon(UiIcon::Layers, mutedInk, px(13)));
            presetF2l_->setIcon(uiIcon(UiIcon::Layers, mutedInk, px(13)));
            presetOllcp_->setIcon(uiIcon(UiIcon::Layers, mutedInk, px(13)));
            presetXCross_->setIcon(uiIcon(UiIcon::Crosshair, accentInk, px(13)));
            for (auto *chip : {presetZbls_, presetOll_, presetF2l_, presetOllcp_, presetXCross_})
                chip->setIconSize(QSize(px(13), px(13)));
        }
    }
    void retranslateUi() {
        if (fileMenu_)
            fileMenu_->setTitle(trUi("文件(&F)", "File(&F)"));
        if (editMenu_)
            editMenu_->setTitle(trUi("编辑(&Y)", "Edit(&Y)"));
        if (runMenu_)
            runMenu_->setTitle(trUi("运行(&Z)", "Run(&Z)"));
        if (optionsMenu_)
            optionsMenu_->setTitle(trUi("选项(&O)", "Options(&O)"));
        if (helpMenu_)
            helpMenu_->setTitle(trUi("帮助(&H)", "Help(&H)"));
        if (viewsMenu_)
            viewsMenu_->setTitle(trUi("魔方显示", "Cube View"));
        if (paletteMenu_)
            paletteMenu_->setTitle(trUi("配色方案", "Color Palette"));
        if (perfMenu_)
            perfMenu_->setTitle(trUi("性能模式", "Performance"));
        for (const auto &entry : menuTexts_)
            entry.action->setText(trUi(entry.zh, entry.en));
        updateToggleLeftText();
        updateStatusHint();
        if (selectBox_)
            selectBox_->setTitle(trUi("选择", "Solve"));
        if (moveBox_)
            moveBox_->setTitle(trUi("转动", "Moves"));
        if (resetBox_)
            resetBox_->setTitle(trUi("重置", "Reset"));
        updateFormulaInputState();
        if (solve_)
            solve_->setText(trUi("求解当前情况", "Solve Cube"));
        if (generate_)
            generate_->setText(trUi("生成当前情况", "Generate Cube"));
        if (applyButton_)
            applyButton_->setText(trUi("应用", "Apply"));
        if (inverseButton_) {
            inverseButton_->setText(trUi("逆", "Inv"));
            inverseButton_->setToolTip(
                trUi("应用输入公式的逆公式（便于快速还原或设置 Setup）",
                     "Apply the inverse of the entered formula (handy for setup/undo)"));
        }
        if (formulaInput_) {
            formulaInput_->setPlaceholderText(trUi("R U R' U' 或 RUR'U'", "R U R' U' / RUR'U'"));
            const auto hint = shortcutHintText("apply_formula");
            formulaInput_->setProperty(
                "defaultToolTip",
                (hint.isEmpty()
                     ? trUi("输入公式（支持无空格及 R'2，按 Enter 应用）",
                            "Enter formula (supports spaceless & R'2; Enter to apply)")
                     : trUi("输入公式（支持无空格及 R'2，按 Enter 或 %1 应用）",
                            "Enter formula (supports spaceless & R'2; Enter or %1 to apply)")
                           .arg(hint)) +
                    "\n" +
                    trUi("↑ / ↓ 调出最近应用过的公式 · 右侧 × 一键清空 · Ctrl+Z / Ctrl+Y 撤销 / 重做输入",
                         "Up / Down recall recent formulas · × clears · Ctrl+Z / Ctrl+Y undo / redo typing"));
            updateFormulaInputState();
        }
        refreshShortcutHints();
        const std::array<QString, 3> resetNames = {trUi("空白", "Empty"), trUi("复原", "Clean"),
                                                   trUi("随机", "Random")};
        const QString cornerShort = trUi("角", "C");
        const QString edgeShort = trUi("棱", "E");
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                if (auto *btn = resetButtons_[r * 3 + c])
                    btn->setText(c == 0 ? resetNames[r] : c == 1 ? cornerShort : edgeShort);
        if (presetZbls_) {
            presetZbls_->setText("ZBLS");
            presetZbls_->setToolTip(trUi("预存 ZBLS 标记：底两层复原，顶层涂灰，仅顶层 4 棱标为顶面颜色的 Ctrl 朝向",
                                         "ZBLS preset: F2L solved, LL gray, 4 U edges orientation-marked in the top color"));
            presetOll_->setText("OLL");
            presetOll_->setToolTip(trUi("预存 OLL 标记：底两层复原，顶面 8 块标为顶面颜色的 Ctrl 朝向，侧面涂灰",
                                        "OLL preset: F2L solved, all 8 U stickers orientation-marked in the top color"));
            presetF2l_->setText("F2L");
            presetF2l_->setToolTip(trUi("预存 F2L 标记：底两层复原，顶层全部涂灰",
                                        "F2L preset: F2L solved, entire top layer masked"));
            presetOllcp_->setText("OLLCP/COLL");
            presetOllcp_->setToolTip(
                trUi("预存 OLLCP / COLL 标记：底两层与顶层四角复原，顶层 4 棱仅标顶面颜色的 Ctrl 朝向",
                     "OLLCP / COLL preset: F2L & U corners solved, 4 U edges orientation-marked in the top color"));
            presetXCross_->setText(trUi("Cross 快速求解", "Cross Solver"));
            presetXCross_->setToolTip(
                trUi("支持选择任意底色与任意 F2L 槽位（Cross / XC / XXC / XXXC）快速求解",
                     "Quick Cross / XC / XXC / XXXC solver with selectable bottom color and F2L slots"));
        }
        if (langToggle_) {
            langToggle_->setText(english_ ? "EN" : "中文");
            langToggle_->setToolTip(english_ ? "切换到中文界面" : "Switch to English UI");
            langToggle_->setAccessibleName(langToggle_->toolTip());
        }
        if (themeToggle_) {
            themeToggle_->setToolTip(
                dark_ ? trUi("切换到白天模式", "Switch to Light Mode")
                      : trUi("切换到夜晚模式", "Switch to Dark Mode"));
            themeToggle_->setAccessibleName(themeToggle_->toolTip());
        }
        for (auto *button : right_->findChildren<QPushButton *>())
            if (dynamic_cast<MoveButton *>(button))
                button->setToolTip(
                    trUi("左键：顺时针 90°；右键：逆时针 90°。半转可连按两次，或输入 2。",
                         "Left click: CW 90°; Right click: CCW 90°. Click twice or type 2 for half turns."));
        if (editorView_)
            editorView_->retranslateUi();
        for (auto *row : rows_)
            row->retranslateUi();
        if (formulaPanel_)
            formulaPanel_->retranslateUi();
        if (patternEditor_)
            patternEditor_->retranslateUi();
        if (symmetryEditor_)
            symmetryEditor_->retranslateUi();
        if (cornerBar_)
            cornerBar_->adjustSize();
    }
    void setLanguage(bool english) {
        english_ = english;
        setUiEnglish(english_);
        preferences_.setValue("Appearance/English", english_);
        retranslateUi();
    }
    void changeAppearance(bool dark) {
        dark_ = dark;
        applyAppTheme(*qApp, dark_, uiScale_);
        if (nightAction_)
            nightAction_->setChecked(dark_);
        editorView_->setDarkMode(dark_);
        editorView_->setColors(colors_);
        if (themeToggle_) {
            themeToggle_->setIcon(themeToggleIcon(dark_));
            themeToggle_->setToolTip(
                dark_ ? trUi("切换到白天模式", "Switch to Light Mode")
                      : trUi("切换到夜晚模式", "Switch to Dark Mode"));
            themeToggle_->setAccessibleName(themeToggle_->toolTip());
        }
        updateActionIcons();
        for (auto *widget : findChildren<QWidget *>())
            if (auto *canvas = dynamic_cast<CubeCanvas *>(widget)) {
                canvas->setDarkMode(dark_);
                canvas->setColors(colors_);
                canvas->setColorLetters(stickerLetters_);
            }
        for (auto *row : rows_) {
            row->setAppearance(dark_, colors_);
            row->setUiScale(uiScale_);
        }
        if (formulaPanel_) {
            formulaPanel_->setFaceColors(colors_);
            formulaPanel_->refreshAppearance();
        }
        if (stickerLettersAction_)
            stickerLettersAction_->setChecked(stickerLetters_);
        updatePaletteChecks();
        preferences_.setValue("Appearance/Dark", dark_);
        refresh();
    }
    static QKeySequence alternateEnterSequence(const QKeySequence &seq) {
        if (seq.count() != 1)
            return {};
        const QKeyCombination combo = seq[0];
        if (combo.key() == Qt::Key_Return)
            return QKeySequence(QKeyCombination(combo.keyboardModifiers(), Qt::Key_Enter));
        if (combo.key() == Qt::Key_Enter)
            return QKeySequence(QKeyCombination(combo.keyboardModifiers(), Qt::Key_Return));
        return {};
    }
    QString shortcutHintText(const QString &id) const {
        for (const auto &binding : shortcuts_)
            if (binding.id == id && !binding.currentKey.isEmpty())
                return binding.currentKey.toString(QKeySequence::NativeText).replace("Return", "Enter");
        return {};
    }
    QString shortcutHintSuffix(const QString &id) const {
        const auto text = shortcutHintText(id);
        return text.isEmpty() ? QString{} : QString(" (%1)").arg(text);
    }
    void refreshShortcutHints() {
        if (applyButton_)
            applyButton_->setToolTip(trUi("应用输入公式", "Apply entered formula") +
                                     shortcutHintSuffix("apply_formula"));
        if (inverseButton_)
            inverseButton_->setToolTip(
                trUi("应用输入公式的逆公式（便于快速还原或设置 Setup）",
                     "Apply the inverse of the entered formula (handy for setup/undo)") +
                shortcutHintSuffix("apply_inverse"));
        if (solve_)
            solve_->setToolTip(trUi("求解当前魔方", "Solve current cube") + shortcutHintSuffix("solve_cube"));
        if (generate_)
            generate_->setToolTip(trUi("生成当前魔方", "Generate current cube") +
                                  shortcutHintSuffix("generate_cube"));
        if (presetXCross_)
            presetXCross_->setToolTip(
                trUi("支持选择任意底色与任意 F2L 槽位（Cross / XC / XXC / XXXC）快速求解",
                     "Quick Cross / XC / XXC / XXXC solver with selectable bottom color and F2L slots") +
                shortcutHintSuffix("xcross_solver"));
    }
    void applyShortcutKey(ShortcutBinding &binding, const QKeySequence &seq, bool persist) {
        binding.currentKey = seq;
        if (binding.primary)
            binding.primary->setKey(seq);
        if (binding.alt)
            binding.alt->setKey(alternateEnterSequence(seq));
        if (persist)
            preferences_.setValue("Shortcuts/" + binding.id, seq.toString(QKeySequence::PortableText));
    }
    void setupShortcuts() {
        auto addBinding = [this](const char *id, const char *zh, const char *en, QKeySequence defaultKey,
                                 std::function<void()> trigger) {
            ShortcutBinding binding;
            binding.id = QString::fromLatin1(id);
            binding.zh = zh;
            binding.en = en;
            binding.defaultKey = std::move(defaultKey);
            binding.trigger = std::move(trigger);
            const QString prefKey = "Shortcuts/" + binding.id;
            if (preferences_.contains(prefKey))
                binding.currentKey = QKeySequence::fromString(preferences_.value(prefKey).toString(),
                                                              QKeySequence::PortableText);
            else
                binding.currentKey = binding.defaultKey;
            binding.primary = new QShortcut(binding.currentKey, this);
            binding.primary->setContext(Qt::WindowShortcut);
            binding.alt = new QShortcut(alternateEnterSequence(binding.currentKey), this);
            binding.alt->setContext(Qt::WindowShortcut);
            const std::size_t index = shortcuts_.size();
            auto fire = [this, index] {
                if (index < shortcuts_.size() && shortcuts_[index].trigger)
                    shortcuts_[index].trigger();
            };
            connect(binding.primary, &QShortcut::activated, this, fire);
            connect(binding.alt, &QShortcut::activated, this, fire);
            shortcuts_.push_back(std::move(binding));
        };
        addBinding("apply_formula", "应用当前公式", "Apply Formula", QKeySequence(Qt::CTRL | Qt::Key_Return),
                   [this] {
                       applyFormulaInput(false);
                   });
        addBinding("apply_inverse", "应用当前公式的逆", "Apply Inverse Formula",
                   QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Return), [this] { applyFormulaInput(true); });
        addBinding("solve_cube", "求解当前情况", "Solve Current Cube", QKeySequence(Qt::Key_F5),
                   [this] { chooseMode(false); });
        addBinding("generate_cube", "生成当前情况", "Generate Current Cube", QKeySequence(Qt::Key_F6),
                   [this] { chooseMode(true); });
        addBinding("xcross_solver", "Cross 快速求解", "Cross Quick Solver",
                   QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_X), [this] { openXCrossDialog(); });
        addBinding("cycle_view", "切换魔方显示视图（经典 / 2D / 3D）", "Cycle Cube View (Classic / 2D / 3D)",
                   QKeySequence(Qt::Key_F2), [this] { setView((currentView_ + 1) % 3); });
        addBinding("toggle_dark", "切换白天 / 夜晚模式", "Toggle Dark / Light Mode",
                   QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D), [this] { changeAppearance(!dark_); });
        addBinding("toggle_lang", "切换中 / 英文界面", "Toggle Chinese / English UI",
                   QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L), [this] { setLanguage(!english_); });
        addBinding("reset_clean", "重置为复原状态", "Reset to Solved", QKeySequence(Qt::CTRL | Qt::Key_R),
                   [this] { resetEditor(editor::Reset::Clean); });
        addBinding("reset_random", "随机打乱魔方", "Random Scramble",
                   QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R),
                   [this] { resetEditor(editor::Reset::Random); });
        addBinding("focus_formula", "聚焦公式输入框", "Focus Formula Input", QKeySequence(Qt::CTRL | Qt::Key_L),
                   [this] {
                       formulaInput_->setFocus(Qt::ShortcutFocusReason);
                       formulaInput_->selectAll();
                   });
    }
    void shortcutsDialog() {
        QDialog dialog(this);
        dialog.setObjectName("shortcutsDialog");
        dialog.setWindowTitle(trUi("快捷键设置", "Keyboard Shortcuts"));
        dialog.setMinimumWidth(qRound(470 * uiScale_));
        auto *layout = new QVBoxLayout(&dialog);
        auto *tip = new QLabel(
            trUi("点击右侧输入框并直接按下组合键即可修改（例如 Ctrl+Enter 应用公式）；支持主回车与小键盘回车。",
                 "Click any box and press a key combination to rebind (e.g. Ctrl+Enter to apply formula)."));
        tip->setWordWrap(true);
        layout->addWidget(tip);
        auto *form = new QFormLayout;
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        std::vector<QKeySequenceEdit *> edits;
        edits.reserve(shortcuts_.size());
        for (const auto &binding : shortcuts_) {
            auto *rowWidget = new QWidget;
            auto *rowLayout = new QHBoxLayout(rowWidget);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            rowLayout->setSpacing(6);
            auto *edit = new QKeySequenceEdit(binding.currentKey);
            edit->setObjectName("shortcutEdit_" + binding.id);
            edit->setMaximumSequenceLength(1);
            edit->setMinimumWidth(qRound(150 * uiScale_));
            auto *clearBtn = new QPushButton(trUi("清除", "Clear"));
            clearBtn->setAutoDefault(false);
            clearBtn->setCursor(Qt::PointingHandCursor);
            connect(clearBtn, &QPushButton::clicked, edit, &QKeySequenceEdit::clear);
            rowLayout->addWidget(edit, 1);
            rowLayout->addWidget(clearBtn);
            form->addRow(trUi(binding.zh, binding.en), rowWidget);
            edits.push_back(edit);
        }
        layout->addLayout(form);
        auto *bottom = new QHBoxLayout;
        auto *resetBtn = new QPushButton(trUi("恢复默认", "Reset Defaults"));
        resetBtn->setAutoDefault(false);
        resetBtn->setCursor(Qt::PointingHandCursor);
        connect(resetBtn, &QPushButton::clicked, &dialog, [&] {
            for (std::size_t i = 0; i < shortcuts_.size(); ++i)
                edits[i]->setKeySequence(shortcuts_[i].defaultKey);
        });
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        bottom->addWidget(resetBtn);
        bottom->addStretch();
        bottom->addWidget(buttons);
        layout->addLayout(bottom);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            // Keys with a fixed meaning, in the menus and in this window.
            const std::array fixed = {QKeySequence("Ctrl+Z"), QKeySequence("Ctrl+Y"), QKeySequence("Ctrl+Shift+Z"),
                                      QKeySequence("Ctrl+F"), QKeySequence("Alt+X"), QKeySequence("F1"),
                                      QKeySequence("Del"), QKeySequence("1"), QKeySequence("2"), QKeySequence("3"),
                                      QKeySequence("4"), QKeySequence("5"), QKeySequence("6")};
            for (std::size_t i = 0; i < edits.size(); ++i) {
                const auto a = edits[i]->keySequence();
                if (a.isEmpty())
                    continue;
                if (std::ranges::find(fixed, a) != fixed.end()) {
                    QMessageBox::warning(
                        &dialog, trUi("快捷键冲突", "Shortcut Conflict"),
                        trUi("%2 已有固定用途，不能用于“%1”，请换一个组合键。",
                             "%2 has a fixed meaning and cannot be used for \"%1\". Please choose another key.")
                            .arg(trUi(shortcuts_[i].zh, shortcuts_[i].en), a.toString(QKeySequence::NativeText)));
                    return;
                }
                for (std::size_t j = i + 1; j < edits.size(); ++j) {
                    const auto b = edits[j]->keySequence();
                    if (!b.isEmpty() && (a == b || alternateEnterSequence(a) == b)) {
                        QMessageBox::warning(
                            &dialog, trUi("快捷键冲突", "Shortcut Conflict"),
                            trUi("“%1”与“%2”使用了相同的快捷键 %3，请修改后再保存。",
                                 "\"%1\" and \"%2\" share the same shortcut (%3). Please choose distinct keys.")
                                .arg(trUi(shortcuts_[i].zh, shortcuts_[i].en))
                                .arg(trUi(shortcuts_[j].zh, shortcuts_[j].en))
                                .arg(a.toString(QKeySequence::NativeText)));
                        return;
                    }
                }
            }
            dialog.accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() == QDialog::Accepted) {
            for (std::size_t i = 0; i < shortcuts_.size(); ++i)
                applyShortcutKey(shortcuts_[i], edits[i]->keySequence(), true);
            preferences_.sync();
            retranslateUi();
        }
    }
    // Built-in sticker palettes in logical URFDLB order. Index 0 is the
    // program default (the user's own palette); the others are optional.
    static const std::array<std::array<QColor, 6>, 3> &palettePresets() {
        static const std::array<std::array<QColor, 6>, 3> presets = {{
            {QColor(255, 255, 255), QColor(238, 0, 0), QColor(0, 216, 0), QColor(254, 254, 0),
             QColor(255, 161, 0), QColor(0, 0, 242)},
            // Soft standard: lower saturation, easier on the eyes on light UI.
            {QColor("#ffffff"), QColor("#c41e3a"), QColor("#009e60"), QColor("#ffd500"), QColor("#ff5800"),
             QColor("#0051ba")},
            // High contrast: wide lightness spread between neighbouring hues.
            {QColor("#ffffff"), QColor("#d0021b"), QColor("#00b36b"), QColor("#ffe135"), QColor("#ff9f1c"),
             QColor("#1e4fd8")},
        }};
        return presets;
    }
    int currentPalettePreset() const {
        const auto &presets = palettePresets();
        for (std::size_t p = 0; p < presets.size(); ++p)
            if (std::equal(presets[p].begin(), presets[p].end(), colors_.begin()))
                return static_cast<int>(p);
        return -1;
    }
    void updatePaletteChecks() {
        const int current = currentPalettePreset();
        for (std::size_t p = 0; p < paletteActions_.size(); ++p)
            if (paletteActions_[p])
                paletteActions_[p]->setChecked(static_cast<int>(p) == current);
    }
    void applyPalettePreset(int preset) {
        const auto &presets = palettePresets();
        if (preset < 0 || preset >= static_cast<int>(presets.size()))
            return;
        if (currentPalettePreset() < 0 && !QApplication::instance()->property("testMode").toBool() &&
            QMessageBox::question(this, trUi("切换配色方案", "Switch Palette"),
                                  trUi("当前使用的是自定义颜色，切换后会被替换。是否继续？",
                                       "Your custom sticker colors will be replaced. Continue?")) !=
                QMessageBox::Yes) {
            updatePaletteChecks();
            return;
        }
        for (int i = 0; i < 6; ++i) {
            colors_[i] = presets[preset][i];
            const auto key = QString("Colors/%1").arg(face_names[i]);
            if (preset == 0)
                preferences_.remove(key);
            else
                preferences_.setValue(key, colors_[i].name());
        }
        changeAppearance(dark_);
    }
    void setStickerLetters(bool show) {
        stickerLetters_ = show;
        preferences_.setValue("Appearance/StickerLetters", stickerLetters_);
        changeAppearance(dark_);
    }
    void customColor() {
        const auto index = face_names.find(brush_);
        const auto chosen =
            QColorDialog::getColor(colors_[index], this, trUi("自定义选中颜色", "Customize Selected Color"), QColorDialog::DontUseNativeDialog);
        if (!chosen.isValid())
            return;
        colors_[index] = chosen;
        preferences_.setValue(QString("Colors/%1").arg(brush_), chosen.name());
        changeAppearance(dark_);
    }
    void centersDialog() {
        stopReplay();
        QDialog dialog(this);
        dialog.setWindowTitle(trUi("编辑中心方向", "Edit Center Orientations"));
        auto *layout = new QVBoxLayout(&dialog);
        auto *form = new QFormLayout;
        std::array<QComboBox *, 6> boxes;
        for (int i = 0; i < 6; ++i) {
            boxes[i] = new QComboBox;
            boxes[i]->addItems({trUi("不约束", "unconstrained"), "0°", trUi("顺时针 90°", "90° clockwise"), "180°",
                                trUi("顺时针 270°", "270° clockwise")});
            boxes[i]->setCurrentIndex(centers_[i] + 1);
            form->addRow(QString(face_names[i]), boxes[i]);
        }
        layout->addLayout(form);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() == QDialog::Accepted) {
            pushUndoSnapshot();
            for (int i = 0; i < 6; ++i)
                centers_[i] = static_cast<std::int8_t>(boxes[i]->currentIndex() - 1);
            dirty_ = true;
            refresh();
        }
    }
    void chooseMode(bool generate) {
        try {
            stopReplay();
            const auto fixed = editor::check_all(raw_);
            refresh();
            if (!fixed.accepted) {
                warn(trUi("输入中的冲突已按原版规则修正。请检查魔方，再次点击求解或生成。", "Some inconsistent facelet colors have been corrected. Please check the cube, then click Solve or Generate again."));
                return;
            }
            const auto p = pattern();
            if (!ordinaryPattern(p)) {
                openFormula(p, generate);
                return;
            }
            ModeChoiceDialog choice(uiScale_, this);
            const auto method = choice.exec();
            if (method == 1) {
                if (!confirmIsomorphic(p))
                    return;
                auto *row = addOrdinary(p, generate);
                queueSearch(row);
            } else if (method == 2)
                openFormula(p, generate);
        } catch (const std::exception &e) {
            warn(friendlyError(e.what()));
        }
    }
    // Asks before adding a cube the main window already has in another position.
    bool confirmIsomorphic(const PatternState &p) {
        const bool centers = centersOriented(p);
        const auto key = isomorphism_key(completeCube(p), centers, isoIncludeInverse_);
        for (const auto *row : rows_)
            if (!row->isFormula() && centersOriented(row->input()) == centers &&
                isomorphism_key(completeCube(row->input()), centers, isoIncludeInverse_) == key)
                return QMessageBox::question(
                           this, trUi("添加魔方", "Add Cube"),
                           trUi("第 %1 个魔方与要添加的魔方同构，仍要添加吗？",
                                "Cube %1 is isomorphic to the cube you want to add. Proceed?")
                               .arg(row->number())) == QMessageBox::Yes;
        return true;
    }
    void selectRow(ResultRow *row, Qt::KeyboardModifiers mods) {
        auto first = std::find(rows_.begin(), rows_.end(), anchor_),
             last = std::find(rows_.begin(), rows_.end(), row);
        if (!anchor_) {
            row->setSelected(!row->selected());
            if (row->selected())
                anchor_ = row;
            return;
        }
        if (mods.testFlag(Qt::ShiftModifier) && first != rows_.end()) {
            if (!mods.testFlag(Qt::ControlModifier))
                for (auto *r : rows_)
                    r->setSelected(false);
            if (first > last)
                std::swap(first, last);
            for (auto it = first; it <= last; ++it)
                (*it)->setSelected(true);
            if (!mods.testFlag(Qt::ControlModifier))
                anchor_ = row;
        } else if (mods.testFlag(Qt::ControlModifier)) {
            row->setSelected(!row->selected());
            anchor_ = row->selected() ? row : nullptr;
        } else {
            for (auto *r : rows_)
                r->setSelected(r == row);
            anchor_ = row;
        }
    }
    void attachRow(ResultRow *row) {
        dirty_ = true;
        rows_.push_back(row);
        row->setNumber(static_cast<int>(rows_.size()));
        row->setMetric(metric_);
        row->setAppearance(dark_, colors_);
        row->setViewMode(currentView_);
        row->setCamera(editorView_->canvas()->yaw(), editorView_->canvas()->pitch(), 1.0);
        row->setUiScale(uiScale_);
        row->onSelect = [this](ResultRow *row, Qt::KeyboardModifiers mods) { selectRow(row, mods); };
        row->onContext = [this](ResultRow *row, QPoint position) { rowMenu(row, position); };
        row->onClearSelection = [this] { clearSelection(); };
        row->onBackgroundContext = [this](QPoint position) { backgroundMenu(position); };
        row->onLoad = [this](PatternState p) { restore(p); };
        row->onReplay = [this](ResultData r) { startReplay(std::move(r)); };
        row->onRun = [this, row] { queueSearch(row); };
        connect(row->findChild<QLineEdit *>(), &QLineEdit::textEdited, this, [this] { dirty_ = true; });
        row->onBusy = [this] { updateBusy(); };
        row->onFinished = [this, row] {
            if (!closing_) {
                dirty_ = true;
                if (auto previous = autoLengths_.find(row); previous != autoLengths_.end()) {
                    if (auto result = row->result(true); result && result->turns < previous->second)
                        autoAttempted_.erase(row);
                    autoLengths_.erase(previous);
                }
                answerWeb(row);
                updateBusy();
            }
        };
        auto *list = ordinaryRows_;
        list->insertWidget(list->count() - 1, row);
    }
    void clearSelection() {
        for (auto *row : rows_)
            row->setSelected(false);
        anchor_ = nullptr;
    }
    void backgroundMenu(QPoint position) {
        QMenu menu(this);
        const bool selected = std::any_of(rows_.begin(), rows_.end(), [](auto *r) { return r->selected(); });
        auto *remove = menu.addAction(trUi("删除选中魔方", "Delete Selected Cubes"));
        menu.addSeparator();
        auto *start = menu.addAction(trUi("开始搜索选中魔方…", "Start Search for Selected…"));
        auto *stop = menu.addAction(trUi("停止搜索选中魔方", "Stop Search for Selected"));
        menu.addSeparator();
        auto *arrange = menu.addAction(trUi("整理选中对称魔方", "Arrange Selected Symmetric Cubes"));
        auto *symInfo = menu.addAction(trUi("标注选中魔方对称信息", "Add Symmetry Info for Selected"));
        for (auto *a : {remove, start, stop, arrange, symInfo})
            a->setEnabled(selected);
        menu.addSeparator();
        auto *clear = menu.addAction(trUi("清空主窗口", "Clear Main Window"));
        clear->setEnabled(!rows_.empty());
        const auto chosen = menu.exec(position);
        if (chosen == remove)
            removeRows([](auto *r) { return r->selected(); });
        else if (chosen == start)
            startSelected();
        else if (chosen == stop)
            stopSelected();
        else if (chosen == arrange)
            arrangeSelectedSymmetric();
        else if (chosen == symInfo)
            addSymmetryInfoSelected();
        else if (chosen == clear)
            clearMainWindow();
    }
    void clearMainWindow() {
        if (dirty_ &&
            QMessageBox::question(
                this, trUi("清空主窗口", "Clear Main Window"),
                trUi("主窗口有尚未保存的内容，仍要清空吗？", "Unsaved cubes exist. Clear main window anyway?"),
                QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
            return;
        stopReplay();
        autoRun_ = false;
        autorunTimer_.stop();
        removeRows([](auto *) { return true; });
        currentFile_.clear();
        setWindowTitle("untitled - Cube Explorer Modern");
    }
    void rowMenu(ResultRow *row, QPoint point) {
        QMenu menu(this);
        auto *rotUD = menu.addAction(trUi("绕 UD 轴旋转 90°", "Rotate 1/4 about UD-axis"));
        auto *rotURF = menu.addAction(trUi("绕 URF 角旋转 120°", "Rotate 1/3 about URF-corner"));
        auto *rotFB = menu.addAction(trUi("绕 FB 轴旋转 180°", "Rotate 1/2 about FB-axis"));
        auto *refRL = menu.addAction(trUi("沿 RL 平面镜像", "Reflect at RL-plane"));
        menu.addSeparator();
        auto *inverse = menu.addAction(trUi("逆置换", "Invert Cube"));
        auto *multiply = menu.addAction(trUi("与编辑器魔方相乘", "Multiply with Editor Cube"));
        auto *multiplyInverse =
            menu.addAction(trUi("与编辑器魔方的逆相乘", "Multiply with Inverse of Editor Cube"));
        const bool ordinaryRow = !row->isFormula() && ordinaryPattern(row->input());
        for (auto *a : {rotUD, rotURF, rotFB, refRL, inverse, multiply, multiplyInverse})
            a->setEnabled(ordinaryRow);
        menu.addSeparator();
        auto *solver = menu.addAction(trUi("复制求解公式", "Copy Solver Maneuver"));
        auto *generator = menu.addAction(trUi("复制生成公式", "Copy Generator Maneuver"));
        solver->setEnabled(!row->isFormula() && row->result(true).has_value());
        generator->setEnabled(solver->isEnabled());
        menu.addSeparator();
        auto *remove = menu.addAction(trUi("删除此魔方", "Delete This Cube"));
        menu.addSeparator();
        auto *load = menu.addAction(trUi("传送到贴纸编辑器", "Transfer to Editor"));
        auto *transferSymmetry = menu.addAction(trUi("传送对称到对称编辑器", "Transfer Symmetry to Symmetry Editor"));
        transferSymmetry->setEnabled(ordinaryRow && !(symmetryEditor_ && symmetryEditor_->busy()));
        menu.addSeparator();
        auto *copy = menu.addAction(trUi("复制当前公式", "Copy Displayed Formula"));
        auto *play = menu.addAction(trUi("回放公式", "Replay Formula"));
        copy->setEnabled(row->result().has_value());
        play->setEnabled(copy->isEnabled());
        const auto action = menu.exec(point);
        if (!action)
            return;
        try {
            if (action == load)
                restore(row->input(), true);
            else if (action == transferSymmetry) {
                openSymmetryEditor();
                symmetryEditor_->setConstraint(
                    symmetries_of(completeCube(row->input()), centersOriented(row->input()), row->part()));
            } else if (action == play) {
                if (auto data = row->result())
                    startReplay(*data);
            } else if (action == remove)
                removeRows([row](ResultRow *r) { return r == row; });
            else if (action == copy || action == solver || action == generator) {
                if (auto data = row->result(action != copy)) {
                    auto moves = data->moves;
                    if (action != copy && data->generate != (action == generator))
                        moves = cube::inverse(moves);
                    auto text = qstr(format_moves(moves, data->formula));
                    if (action != copy)
                        text += " " + row->lengthText(*data);
                    QApplication::clipboard()->setText(text);
                }
            } else if (action == rotUD || action == rotURF || action == rotFB || action == refRL) {
                const int sym = action == rotUD    ? static_cast<int>(SymmetryGen::U4)
                                : action == rotURF ? static_cast<int>(SymmetryGen::URF3)
                                : action == rotFB  ? static_cast<int>(SymmetryGen::F2)
                                                   : static_cast<int>(SymmetryGen::LR2);
                dirty_ = true;
                row->conjugateInput(sym);
                if (anchor_ == row)
                    anchor_ = nullptr;
            } else if (action == inverse || action == multiply || action == multiplyInverse) {
                dirty_ = true;
                if (action == inverse) {
                    row->invertInput();
                } else {
                    auto c = completeCube(row->input());
                    auto other = completeCube(pattern());
                    if (action == multiplyInverse)
                        other = inverse_cube(other);
                    const bool centers = centersOriented(row->input());
                    c.cubies = compose(c.cubies, other.cubies);
                    for (int f = 0; f < 6; ++f)
                        c.center_ori[f] = static_cast<std::uint8_t>((c.center_ori[f] + other.center_ori[f]) % 4);
                    // Unknown centers of the editor cube keep the row's own unknown too.
                    row->replaceInput(pattern_from_cube(c, centers && centersOriented(pattern())));
                    if (anchor_ == row)
                        anchor_ = nullptr;
                }
            }
        } catch (const std::exception &e) {
            warn(friendlyError(e.what()));
        }
    }
    template <class Predicate> void removeRows(Predicate predicate) {
        autoAttempted_.clear();
        autoLengths_.clear();
        for (auto it = rows_.begin(); it != rows_.end();) {
            auto *row = *it;
            if (predicate(row)) {
                dirty_ = true;
                std::erase_if(searchQueue_, [row](const QueuedSearch &j) { return j.row == row; });
                answerWeb(row);
                if (anchor_ == row)
                    anchor_ = nullptr;
                row->onBusy = {};
                row->onFinished = {};
                it = rows_.erase(it);
                delete row;
            } else
                ++it;
        }
        for (std::size_t i = 0; i < rows_.size(); ++i)
            rows_[i]->setNumber(static_cast<int>(i + 1));
        updateBusy();
    }
    void startSelected() {
        if (std::none_of(rows_.begin(), rows_.end(), [](auto *r) { return r->selected(); }))
            return;
        QDialog dialog(this);
        dialog.setWindowTitle(trUi("搜索选中魔方", "Start Search for Selected Cubes"));
        auto *layout = new QVBoxLayout(&dialog);
        auto *algorithm = new QComboBox;
        algorithm->addItems({trUi("二阶段求解", "Two-Phase-Algorithm"), trUi("最优求解", "Optimal Solver")});
        algorithm->setCurrentIndex(1);
        layout->addWidget(algorithm);
        auto *threshold = new QComboBox;
        threshold->addItem(trUi("当前公式超过 0 步（含尚未求解）", "Current length exceeds 0 (or unsolved)"));
        for (int length : {18, 19, 20})
            threshold->addItem(trUi("当前公式超过 %1 步", "Current length exceeds %1").arg(length));
        layout->addWidget(threshold);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        if (std::any_of(rows_.begin(), rows_.end(), [](auto *r) { return r->selected() && r->busy(); })) {
            warn(trUi("选中的魔方仍在搜索。请先停止这些搜索，再开始批量搜索。", "The search for some selected cubes is already running. Stop it first."));
            return;
        }
        const int length = threshold->currentIndex() ? 17 + threshold->currentIndex() : 0;
        const auto eligible = [length](ResultRow *r) {
            if (!r->selected() || r->isFormula() || r->busy()) return false;
            const auto d = r->result(true);
            return d ? !d->optimalityProven && d->turns > length : length == 0;
        };
        const int eligibleCount = static_cast<int>(std::count_if(rows_.begin(), rows_.end(), eligible));
        if (eligibleCount > 500) {
            warn(trUi("一次最多启动 500 个选中魔方的搜索，请减少选择或使用自动运行。", "You may not start more than 500 searches at the same time. Select fewer cubes or use autorun."));
            return;
        }
        for (auto *row : rows_)
            if (eligible(row)) {
                std::erase_if(searchQueue_, [row](const auto &j) { return j.row == row; });
                searchQueue_.push_back({row, searchOptions(row), algorithm->currentIndex() == 1});
            }
        pumpSearches();
    }
    void stopSelected() {
        for (auto *row : rows_)
            if (row->selected()) {
                std::erase_if(searchQueue_, [row](const QueuedSearch &j) { return j.row == row; });
                row->stop();
            }
    }
    void autorun(bool optimal) {
        autoRun_ = !autoRun_ || autoOptimal_ != optimal;
        autoOptimal_ = optimal;
        autoAttempted_.clear();
        autoLengths_.clear();
        const auto selected = std::find_if(rows_.begin(), rows_.end(), [](auto *r) { return r->selected(); });
        autoIndex_ = selected == rows_.end() ? 0 : static_cast<std::size_t>(selected - rows_.begin());
        if (autoRun_) {
            autorunTimer_.start(100);
            autorunTick();
        } else
            autorunTimer_.stop();
    }
    void autorunTick() {
        if (loading_ || !autoRun_ || rows_.empty() || !searchQueue_.empty())
            return;
        int running = 0;
        for (auto *row : rows_)
            if (row->busy())
                ++running;
        OptimalOptions batchOpt = optimal_;
        if (autoOptimal_) {
            const int totalWorkers = static_cast<int>(recommended_worker_count(true));
            batchOpt.max_threads = std::max(1, totalWorkers / std::max(1, maxThreads_));
        }
        for (std::size_t scanned = 0; scanned < rows_.size() && running < maxThreads_; ++scanned) {
            auto *row = rows_[autoIndex_++ % rows_.size()];
            if (row->isFormula() || row->busy() || autoAttempted_.contains(row)) continue;
            const auto result = row->result(true);
            const auto options = searchOptions(row);
            if (!result || (!result->optimalityProven && (autoOptimal_ || result->turns > options.target_moves))) {
                autoAttempted_.insert(row);
                autoLengths_[row] = result ? result->turns : 999;
                row->setOptimal(autoOptimal_);
                row->start(options, batchOpt);
                ++running;
            }
        }
    }
    void reorder(int kind) {
        if (!rows_.empty())
            dirty_ = true;
        std::stable_sort(rows_.begin(), rows_.end(), [kind](ResultRow *a, ResultRow *b) {
            const int names = a->patternName().localeAwareCompare(b->patternName());
            const auto ad = a->result(true), bd = b->result(true);
            const int al = ad ? ad->turns : 999, bl = bd ? bd->turns : 999;
            if (kind == 0)
                return names ? names < 0 : al < bl;
            if (kind == 1)
                return al == bl ? names < 0 : al < bl;
            const auto id = [](const PatternState &p) {
                const auto rank = [](const auto &permutation) {
                    std::int64_t value = 0;
                    for (int i = static_cast<int>(permutation.size()) - 1; i > 0; --i) {
                        int count = 0;
                        for (int j = i - 1; j >= 0; --j)
                            count += permutation[j] > permutation[i];
                        value = (value + count) * i;
                    }
                    return value;
                };
                int co = 0, eo = 0;
                for (int i = 0; i < 7; ++i)
                    co = 3 * co + p.co[i];
                for (int i = 0; i < 11; ++i)
                    eo = 2 * eo + p.eo[i];
                return std::pair{rank(p.ep) + 40320 * rank(p.cp), eo + 2048 * co};
            };
            const bool afull = ordinaryPattern(a->input()), bfull = ordinaryPattern(b->input());
            if (afull != bfull)
                return afull;
            return afull ? id(a->input()) < id(b->input()) : names < 0;
        });
        for (auto *row : rows_) {
            auto *layout = ordinaryRows_;
            layout->removeWidget(row);
            layout->insertWidget(layout->count() - 1, row);
        }
        for (std::size_t i = 0; i < rows_.size(); ++i)
            rows_[i]->setNumber(static_cast<int>(i + 1));
    }
    void addRandom() {
        bool ok = false;
        const int count = QInputDialog::getInt(this, trUi("添加随机魔方", "Add Random Cubes"),
                                               trUi("数量", "Number of cubes"), 10, 1, 100000, 1, &ok);
        if (!ok)
            return;
        for (int i = 0; i < count; ++i) {
            std::string raw = raw_;
            auto centers = centers_;
            editor::reset(raw, centers, editor::Reset::Random, editor::Pieces::All, std::random_device{}());
            auto p = parse_pattern_facelets(raw);
            p.center_ori = centers;
            if (ordinaryPattern(p))
                addOrdinary(p, true);
            else {
                auto *row = new ResultRow(p, true, true);
                attachRow(row);
                showLeft(1);
            }
        }
    }
    void legacyWcaScrambles() {
        // Generate 5 random WCA-style 21-move generators without clobbering
        // the user's designed palette or global Two-Phase target_moves.
        TwoPhaseOptions wcaOpts = searchOptions();
        wcaOpts.target_moves = countsQuarters() ? quarterTarget_ : 21;
        autoRun_ = false;
        autorunTimer_.stop();
        removeRows([](auto *) { return true; });
        for (int i = 0; i < 5; ++i) {
            resetEditor(editor::Reset::Random, editor::Pieces::All, false);
            auto p = parse_pattern_facelets(raw_);
            p.center_ori.fill(-1);
            auto *row = addOrdinary(p, true);
            searchQueue_.push_back({row, wcaOpts});
        }
        pumpSearches();
    }
    void solverOptions(bool optimal) {
        QDialog dialog(this);
        dialog.setWindowTitle(optimal ? trUi("最优求解设置", "Optimal Solver") : trUi("二阶段算法设置", "Two-Phase Algorithm"));
        auto *layout = new QVBoxLayout(&dialog);
        auto *form = new QFormLayout;
        auto spin = [form](const QString &label, int value, int maximum) {
            auto *box = new QSpinBox;
            box->setRange(0, maximum);
            box->setValue(value);
            form->addRow(label, box);
            return box;
        };
        auto *depth = spin(trUi("最大步数", "Maximum length"), optimal ? optimal_.max_moves : twoPhase_.max_moves, 60);
        auto *target = optimal ? nullptr
                               : spin(trUi("达到此步数自动停止", "Stop automatic search at"), countsQuarters() ? quarterTarget_ : twoPhase_.target_moves, 60);
        auto *phase = optimal ? nullptr : spin(trUi("第一阶段深度上限", "Maximum phase 1 length"), twoPhase_.max_phase1_moves, 30);
        auto *time = spin(
            trUi("搜索秒数（0 不限）", "Seconds (0 = unlimited)"),
            static_cast<int>((optimal ? optimal_.time_limit : twoPhase_.time_limit).count() / 1000), 86400);
        auto *nodes = new QDoubleSpinBox;
        nodes->setDecimals(0);
        nodes->setRange(0, 1e12);
        nodes->setValue(static_cast<double>(optimal ? optimal_.node_limit : twoPhase_.node_limit));
        form->addRow(trUi("节点上限（0 不限）", "Node limit (0 = unlimited)"), nodes);
        layout->addLayout(form);
        QCheckBox *triple = nullptr;
        if (!optimal) {
            triple = new QCheckBox(trUi("使用三轴搜索（UD / RL / FB）", "Use Triple Search (UD / RL / FB)"));
            triple->setObjectName("useTripleSearch");
            triple->setChecked(twoPhase_.use_triple_search);
            layout->addWidget(triple);
        }
        if (optimal) {
            auto *note = new QLabel(
                trUi("使用原版三轴剪枝下界进行精确搜索。只有证明没有更短公式后才标记 "
                     "*；深层搜索可能耗时较长，可随时停止。原版“巨型最优求解器”只为加速同一搜索，"
                     "本版以内存中的角块表代替，无需生成大表文件。",
                     "Exact search with the original three-axis bounds. Only a maneuver proved shortest is "
                     "marked *. Deep searches may take long and can be stopped at any time. The original Huge "
                     "Optimal Solver only speeds up this search; a corner table in memory replaces its file here."));
            note->setWordWrap(true);
            note->setMaximumWidth(420);
            layout->addWidget(note);
        }
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() == QDialog::Accepted) {
            if (optimal) {
                optimal_.max_moves = depth->value();
                optimal_.time_limit = std::chrono::seconds(time->value());
                optimal_.node_limit = static_cast<std::uint64_t>(nodes->value());
            } else {
                twoPhase_.max_moves = depth->value();
                (countsQuarters() ? quarterTarget_ : twoPhase_.target_moves) = target->value();
                twoPhase_.max_phase1_moves = phase->value();
                twoPhase_.time_limit = std::chrono::seconds(time->value());
                twoPhase_.node_limit = static_cast<std::uint64_t>(nodes->value());
                twoPhase_.use_triple_search = triple->isChecked();
            }
            saveSolverOptions();
        }
    }
    // The original keeps the stop length and triple search in cube.ini.
    void saveSolverOptions() {
        const auto save = [this](const char *key, auto value) {
            preferences_.setValue(QString("Solver/") + key, static_cast<qlonglong>(value));
        };
        save("TwoPhaseMax", twoPhase_.max_moves);
        save("TwoPhaseTarget", twoPhase_.target_moves);
        save("TwoPhaseTargetQuarter", quarterTarget_);
        save("TwoPhasePhase1", twoPhase_.max_phase1_moves);
        save("TwoPhaseMilliseconds", twoPhase_.time_limit.count());
        save("TwoPhaseNodes", twoPhase_.node_limit);
        save("TwoPhaseTriple", twoPhase_.use_triple_search);
        save("OptimalMax", optimal_.max_moves);
        save("OptimalMilliseconds", optimal_.time_limit.count());
        save("OptimalNodes", optimal_.node_limit);
    }
    void loadSolverOptions() {
        const auto load = [this](const char *key, auto &value, qlonglong high) {
            const auto stored = preferences_.value(QString("Solver/") + key);
            bool ok = false;
            const auto number = stored.toLongLong(&ok);
            if (ok && number >= 0 && number <= high)
                value = static_cast<std::remove_reference_t<decltype(value)>>(number);
        };
        qlonglong phase = twoPhase_.time_limit.count(), exact = optimal_.time_limit.count();
        load("TwoPhaseMax", twoPhase_.max_moves, 60);
        load("TwoPhaseTarget", twoPhase_.target_moves, 60);
        load("TwoPhaseTargetQuarter", quarterTarget_, 60);
        load("TwoPhasePhase1", twoPhase_.max_phase1_moves, 30);
        load("TwoPhaseMilliseconds", phase, 86400000);
        load("TwoPhaseNodes", twoPhase_.node_limit, 1000000000000);
        load("TwoPhaseTriple", twoPhase_.use_triple_search, 1);
        load("OptimalMax", optimal_.max_moves, 60);
        load("OptimalMilliseconds", exact, 86400000);
        load("OptimalNodes", optimal_.node_limit, 1000000000000);
        twoPhase_.time_limit = std::chrono::milliseconds(phase);
        optimal_.time_limit = std::chrono::milliseconds(exact);
    }
    static QJsonObject patternJson(const PatternState &p) {
        auto array = [](const auto &values) {
            QJsonArray a;
            for (auto v : values)
                a.append(static_cast<int>(v));
            return a;
        };
        return {{"cp", array(p.cp)},
                {"co", array(p.co)},
                {"ep", array(p.ep)},
                {"eo", array(p.eo)},
                {"center_ori", array(p.center_ori)},
                {"frame", p.frame}};
    }
    static PatternState readPattern(const QJsonObject &json) {
        PatternState p;
        auto array = [&](const char *name, auto &values) {
            const auto a = json.value(name).toArray();
            if (a.size() != static_cast<int>(values.size()))
                throw std::invalid_argument(trText("工程图案数组长度错误", "Workspace pattern array has a wrong length"));
            for (int i = 0; i < a.size(); ++i) {
                if (!a[i].isDouble() || a[i].toDouble() != a[i].toInt() || a[i].toInt() < -1 ||
                    a[i].toInt() > 127)
                    throw std::invalid_argument(trText("工程图案数字错误", "Workspace pattern has an invalid number"));
                values[i] = static_cast<std::int8_t>(a[i].toInt());
            }
        };
        array("cp", p.cp);
        array("co", p.co);
        array("ep", p.ep);
        array("eo", p.eo);
        array("center_ori", p.center_ori);
        const auto frame = json.value("frame");
        if (!frame.isDouble() || frame.toDouble() != frame.toInt() || frame.toInt() < 0 || frame.toInt() > 23)
            throw std::invalid_argument(trText("工程朝向编号无效", "Workspace has an invalid holding"));
        p.frame = static_cast<std::uint8_t>(frame.toInt());
        const auto valid = validate_pattern(p);
        if (!valid)
            throw std::invalid_argument(valid.message);
        return p;
    }
    bool saveFile(bool legacy = false) {
        auto suggested = currentFile_.isEmpty() ? baseDirectory() + "/data/untitled.cex" : currentFile_;
        if (legacy) // never over the open workspace
            suggested = QFileInfo(suggested).path() + "/" + QFileInfo(suggested).completeBaseName() + ".txt";
        const auto path = QFileDialog::getSaveFileName(
            this, legacy ? trUi("保存原版公式文本", "Save Maneuvers") : trUi("保存工作区", "Save Workspace"),
            suggested,
            legacy ? trUi("原版公式文本 (*.txt)", "Maneuver text (*.txt)")
                   : trUi("Cube Explorer 工作区 (*.cex)", "Cube Explorer workspace (*.cex)"));
        if (path.isEmpty())
            return false;
        try {
            savePath(path, legacy);
            if (legacy) return true;
            currentFile_ = path;
            setWindowTitle(QFileInfo(path).fileName() + " - Cube Explorer Modern");
            return true;
        } catch (const std::exception &e) {
            warn(friendlyError(e.what()));
            return false;
        }
    }
    void saveDefaultSolver() {
        if (rows_.empty())
            return;
        auto data = rows_.back()->result(true);
        if (!data)
            return;
        if (data->formula && data->generate) {
            warn(trUi("公式生成与求解的模 U 目标不同，请先生成对应求解结果。", "Generators and solvers have different modulo-U goals. Search for a solver first."));
            return;
        }
        auto moves = data->generate ? cube::inverse(data->moves) : data->moves;
        QDir().mkpath(baseDirectory() + "/data");
        QFile file(baseDirectory() + "/data/ctrlFsave.txt");
        if (file.open(QIODevice::WriteOnly))
            file.write(qstr(format_moves(moves)).toUtf8());
    }
    void loadFile() {
        const auto path = QFileDialog::getOpenFileName(this, trUi("加载公式 / 工作区", "Load Maneuvers / Workspace"), baseDirectory() + "/data",
                                                       trUi("Cube Explorer (*.cex *.txt);;所有文件 (*)", "Cube Explorer (*.cex *.txt);;All files (*)"));
        if (path.isEmpty())
            return;
        bool append = false;
        if (!rows_.empty() || dirty_) {
            QMessageBox question(this);
            question.setWindowTitle(trUi("加载公式", "Load Maneuvers"));
            question.setText(trUi("主窗口已有魔方，选择替换或追加。", "The main window has cubes. Replace them or append?"));
            auto *replace = question.addButton(trUi("替换", "Replace"), QMessageBox::AcceptRole);
            auto *add = question.addButton(trUi("追加", "Append"), QMessageBox::ActionRole);
            question.addButton(QMessageBox::Cancel);
            question.exec();
            if (question.clickedButton() != replace && question.clickedButton() != add)
                return;
            append = question.clickedButton() == add;
        }
        try {
            loadPath(path, append);
            if (append) return;
            currentFile_ = QFileInfo(path).suffix().compare("cex", Qt::CaseInsensitive) == 0 ? path : QString{};
            setWindowTitle(QFileInfo(path).fileName() + " - Cube Explorer Modern");
        } catch (const std::exception &e) {
            warn(friendlyError(e.what()));
        }
    }
    QString html(bool selectedOnly = false) {
        QString text =
            "<!doctype html><meta charset='utf-8'><title>Cube Explorer</title><style>body{font:15px "
            "sans-serif}article{display:flex;gap:20px;border-bottom:1px solid "
            "#ccc;padding:12px}img{width:190px}code{white-space:pre-wrap}</style>";
        for (auto *row : rows_)
            if (!selectedOnly || row->selected()) {
                QByteArray bytes;
                QBuffer buffer(&bytes);
                buffer.open(QIODevice::WriteOnly);
                row->thumbnail()->grab().save(&buffer, "PNG");
                auto d = row->result(true);
                // The paragraph keeps the picture on a line of its own in print, which has no flex layout.
                text += "<article><p><img src='data:image/png;base64," + QString::fromLatin1(bytes.toBase64()) +
                        "'></p><div><h3>" + row->patternName().toHtmlEscaped() + "</h3><p>" +
                        (row->generated() ? "Generator" : "Solver") + "</p><code>" +
                        (d ? formatDisplayMoves(d->moves, d->formula).toHtmlEscaped() : trUi("尚未运行", "not solved yet")) +
                        "</code>" +
                        (d ? trUi("<p>%1 步%2</p>", "<p>%1 moves%2</p>").arg(d->turns).arg(d->optimalityProven ? trUi(" · 最优", " · optimal") : QString{})
                           : QString{}) +
                        "</div></article>";
            }
        return text;
    }
    void exportHtml() {
        const auto path = QFileDialog::getSaveFileName(this, trUi("保存为 HTML", "Save as HTML"),
                                                       baseDirectory() + "/data/cubes.html", "HTML (*.html)");
        if (path.isEmpty())
            return;
        QSaveFile file(path);
        const auto bytes = html().toUtf8();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            warn(trUi("无法写入文件。", "Cannot write the file."));
    }
    void printRows(bool selectedOnly) {
        QPrintDialog dialog(&printer_, this);
        if (dialog.exec() == QDialog::Accepted) {
            QTextDocument doc;
            doc.setHtml(html(selectedOnly));
            doc.print(&printer_);
        }
    }
    void importState() {
        bool ok = false;
        const auto text = QInputDialog::getMultiLineText(
            this, trUi("输入贴纸状态", "Input Facelet String"),
            trUi("54 个贴纸按 URFDLB 排列。? 未知，小写忽略朝向，@ 仅朝向，0–5 仅朝向且该贴纸为 URFDLB 对应颜色。",
                 "54 URFDLB stickers. ? unknown, lowercase ignores orientation, @ orientation only, "
                 "0-5 orientation only with that sticker in color URFDLB[digit]."),
            qstr(raw_),
            &ok);
        if (!ok)
            return;
        try {
            restore(parse_pattern_facelets(text.toStdString()), true);
        } catch (const std::exception &e) {
            warn(friendlyError(e.what()));
        }
    }
    void arrangeSelectedSymmetric() {
        bool changed = false;
        for (auto *row : rows_) {
            if (!row->selected() || row->isFormula() || !ordinaryPattern(row->input()))
                continue;
            const auto c = completeCube(row->input());
            const int rot = canonical_symmetry_orientation(c.cubies);
            if (rot != 0) {
                row->conjugateInput(rot);
                changed = true;
            }
        }
        if (changed)
            dirty_ = true;
    }
    void addSymmetryInfoSelected() {
        // A tag from an earlier run (or of the older [S.. A..] form) is replaced.
        static const QRegularExpression existingTag = [] {
            QStringList names;
            for (const auto &type : symmetry_types())
                names << QRegularExpression::escape(qstr(type.name));
            const auto any = "(?:" + names.join('|') + ")";
            return QRegularExpression("(?:(?:^|,\\s*)" + any + "(?:\\{(?:I|" + any + ")\\})?|\\s*\\[S\\d+[^\\]]*\\])$");
        }();
        bool changed = false;
        for (auto *row : rows_) {
            if (!row->selected() || row->isFormula() || !ordinaryPattern(row->input()))
                continue;
            // As the original: group name, {I} for self-inverse cubes, else
            // the antisymmetry group in braces.
            const auto tag = qstr(symmetry_name(
                symmetries_of(completeCube(row->input()), centersOriented(row->input()), row->part())));
            QString name = row->patternName();
            name.remove(existingTag);
            name = name.trimmed();
            QString updated = name.isEmpty() ? tag : (name + ", " + tag);
            if (updated.size() > 30)
                updated = tag;
            row->setPatternName(updated);
            changed = true;
        }
        if (changed)
            dirty_ = true;
    }
    void addAllNonisomorphicInverses() {
        const auto keyOf = [](const CubeState &cube, const PatternState &pattern) {
            // Must check isomorphism WITHOUT inversion, otherwise every cube is isomorphic to its own inverse.
            return isomorphism_key(cube, centersOriented(pattern));
        };
        std::set<std::array<std::uint8_t, 46>> seenKeys;
        for (auto *row : rows_)
            if (!row->isFormula() && ordinaryPattern(row->input()))
                seenKeys.insert(keyOf(completeCube(row->input()), row->input()));
        const std::size_t snapshotCount = rows_.size();
        std::size_t added = 0;
        for (std::size_t i = 0; i < snapshotCount; ++i) {
            auto *row = rows_[i];
            if (row->isFormula() || !ordinaryPattern(row->input()))
                continue;
            const auto invCube = inverse_cube(completeCube(row->input()));
            if (!seenKeys.insert(keyOf(invCube, row->input())).second)
                continue;
            const auto target = pattern_from_cube(invCube, centersOriented(row->input()));
            auto *invRow = addOrdinary(target, row->generated());
            invRow->setPart(row->part());
            QString name = row->patternName().trimmed();
            if (!name.isEmpty())
                invRow->setPatternName((name + "'").left(30));
            invRow->restoreResultsRaw(transformedResult(row->ordinaryResultRaw(), target, metric_, true),
                                      transformedResult(row->optimalResultRaw(), target, metric_, true));
            ++added;
        }
        if (added > 0) {
            showLeft(0);
            dirty_ = true;
        }
    }
    void expandFirstCube() {
        if (rows_.empty())
            return;
        auto *first = rows_.front();
        if (first->isFormula() || !ordinaryPattern(first->input())) {
            warn(trUi("第一个魔方必须是不含未知贴纸的完整魔方。",
                      "The first cube must be a complete ordinary cube."));
            return;
        }
        const auto baseCube = completeCube(first->input());
        const bool centers = centersOriented(first->input());
        const auto ordBase = first->ordinaryResultRaw();
        const auto optBase = first->optimalResultRaw();
        std::vector<CubeState> seenExact{baseCube};
        std::size_t added = 0;
        for (int s = 1; s < kSymmetryCount; ++s) {
            const auto conjCube = conjugate_cube(baseCube, s);
            if (std::ranges::find(seenExact, conjCube) != seenExact.end())
                continue;
            seenExact.push_back(conjCube);
            const auto target = pattern_from_cube(conjCube, centers);
            auto *conjRow = addOrdinary(target, first->generated());
            conjRow->setPart(first->part());
            if (!first->patternName().isEmpty())
                conjRow->setPatternName(first->patternName());
            conjRow->restoreResultsRaw(transformedResult(ordBase, target, metric_, false, s),
                                       transformedResult(optBase, target, metric_, false, s));
            ++added;
        }
        if (added > 0) {
            showLeft(0);
            dirty_ = true;
        }
    }
    void openPatternEditor() {
        if (!patternEditor_) {
            patternEditor_ = new PatternEditorDialog(
                [this](const CubeState &state, bool findGen) {
                    auto *row = addOrdinary(pattern_from_cube(state), true);
                    if (findGen) {
                        searchQueue_.push_back({row, searchOptions(row)});
                        pumpSearches();
                    }
                },
                isoIncludeInverse_, this);
        }
        patternEditor_->setIsoIncludeInverse(isoIncludeInverse_);
        patternEditor_->show();
        patternEditor_->raise();
        patternEditor_->activateWindow();
    }
    void openSymmetryEditor() {
        if (!symmetryEditor_) {
            SymmetryEditorDialog::Host host;
            host.addCube = [this](const CubeState &state, CubePart part, bool findGen) {
                auto *row = addOrdinary(pattern_from_cube(state), true);
                row->setPart(part);
                if (findGen) {
                    searchQueue_.push_back({row, searchOptions(row)});
                    pumpSearches();
                }
            };
            host.hasSelection = [this] {
                return std::any_of(rows_.begin(), rows_.end(), [](auto *r) { return r->selected(); });
            };
            host.applyToSelection = [this](int symmetry) {
                try {
                    for (auto *row : rows_)
                        if (row->selected() && !row->isFormula()) {
                            row->conjugateInput(symmetry);
                            dirty_ = true;
                        }
                } catch (const std::exception &e) {
                    warn(friendlyError(e.what()));
                }
            };
            symmetryEditor_ = new SymmetryEditorDialog(std::move(host), isoIncludeInverse_, this);
        }
        symmetryEditor_->setIsoIncludeInverse(isoIncludeInverse_);
        symmetryEditor_->show();
        symmetryEditor_->raise();
        symmetryEditor_->activateWindow();
    }
    // ---- Web server ------------------------------------------------------
    static QString solverText(const ResultRow &row) {
        const auto data = row.result(true);
        if (!data)
            return {};
        return qstr(format_moves(data->generate ? cube::inverse(data->moves) : data->moves));
    }
    // The maneuver without its length, as the original answers.
    void answerWeb(ResultRow *row) {
        const auto waiting = webReplies_.find(row);
        if (waiting == webReplies_.end())
            return;
        const auto reply = std::move(waiting->second);
        webReplies_.erase(waiting);
        const auto answer = solverText(*row);
        if (!answer.isNull() && preferences_.value("WebServer/WriteToFile", false).toBool()) {
            QDir().mkpath(baseDirectory() + "/data");
            QSaveFile file(baseDirectory() + "/data/webserv_ans.txt");
            if (file.open(QIODevice::WriteOnly) && file.write(answer.toUtf8()) >= 0)
                file.commit();
        }
        reply(answer.isNull() ? "No maneuver found within the search limits." : answer);
    }
    void solveForWeb(const std::string &facelets, WebServer::Reply reply) {
        static const QString invalid = "Cube cannot be solved. Missing or wrong facelet colors!";
        try {
            if (facelets.size() != 54) {
                reply(invalid);
                return;
            }
            // The cube also appears in the sticker editor, where AutoFix rules
            // repair what they can, exactly as for a cube entered by hand.
            auto raw = facelets;
            (void)editor::check_all(raw);
            const auto p = parse_pattern_facelets(raw);
            if (!ordinaryPattern(p)) {
                reply(invalid);
                return;
            }
            stopReplay();
            pushUndoSnapshot();
            raw_ = raw;
            centers_.fill(-1);
            refresh();
            auto *row = addOrdinary(p, false);
            webReplies_[row] = std::move(reply);
            searchQueue_.push_back({row, searchOptions(row)});
            pumpSearches();
        } catch (const std::exception &) {
            reply(invalid);
        }
    }
    bool startWebServer() {
        if (!webServer_) {
            WebServer::Host host;
            host.ready = [this] { return !loading_ && !closing_; };
            host.solve = [this](const std::string &facelets, WebServer::Reply reply) {
                solveForWeb(facelets, std::move(reply));
            };
            host.last = [this] { return rows_.empty() ? QString{} : QString("") + solverText(*rows_.back()); };
            host.clear = [this] {
                // An open menu or dialog may belong to one of the rows.
                if (QApplication::activePopupWidget() || QApplication::activeModalWidget())
                    return false;
                stopReplay();
                autoRun_ = false;
                autorunTimer_.stop();
                removeRows([](auto *) { return true; });
                return true;
            };
            webServer_ = new WebServer(std::move(host), this);
        }
        return webServer_->start(static_cast<quint16>(preferences_.value("WebServer/Port", 8081).toInt()),
                                 preferences_.value("WebServer/Network", false).toBool());
    }
    void webServerDialog() {
        QDialog dialog(this);
        dialog.setObjectName("webServerDialog");
        dialog.setWindowTitle(trUi("Web 服务器", "Web Server Setup"));
        auto *layout = new QVBoxLayout(&dialog);
        auto *enable = new QCheckBox(trUi("启用 Web 服务器", "Enable Web Server"));
        enable->setObjectName("webEnable");
        enable->setChecked(webServer_ && webServer_->running());
        auto *port = new QSpinBox;
        port->setObjectName("webPort");
        port->setRange(100, 64000);
        port->setValue(preferences_.value("WebServer/Port", 8081).toInt());
        auto *network = new QCheckBox(trUi("允许局域网内其他设备访问", "Allow other devices on the network"));
        network->setChecked(preferences_.value("WebServer/Network", false).toBool());
        auto *write = new QCheckBox(trUi("将答案写入 data/webserv_ans.txt", "Write answer to data/webserv_ans.txt"));
        write->setObjectName("webWrite");
        write->setChecked(preferences_.value("WebServer/WriteToFile", false).toBool());
        auto *form = new QFormLayout;
        form->addRow(trUi("端口", "Port"), port);
        auto *help = new QLabel;
        help->setWordWrap(true);
        help->setTextInteractionFlags(Qt::TextSelectableByMouse);
        const auto showHelp = [help, port] {
            help->setText(trUi("启用后，在浏览器地址栏输入以下地址：\n"
                               "http://localhost:%1/?后接 54 个贴纸（URFDLB 顺序）：求解并返回公式\n"
                               "http://localhost:%1/?getLast：最后一条公式\n"
                               "http://localhost:%1/?clear：清空主窗口（不再询问）",
                               "Once enabled, enter one of these in the browser's address bar:\n"
                               "http://localhost:%1/? followed by 54 facelets in URFDLB order: solve the cube\n"
                               "http://localhost:%1/?getLast: the last maneuver\n"
                               "http://localhost:%1/?clear: empty the main window without asking")
                              .arg(port->value()));
        };
        connect(port, &QSpinBox::valueChanged, help, showHelp);
        showHelp();
        layout->addWidget(enable);
        layout->addLayout(form);
        layout->addWidget(network);
        layout->addWidget(write);
        layout->addWidget(help);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        preferences_.setValue("WebServer/Port", port->value());
        preferences_.setValue("WebServer/Network", network->isChecked());
        preferences_.setValue("WebServer/WriteToFile", write->isChecked());
        if (!enable->isChecked()) {
            if (webServer_)
                webServer_->stop();
        } else if (!startWebServer())
            warn(trUi("无法在端口 %1 启动 Web 服务器：%2", "Unable to start the web server on port %1: %2")
                     .arg(port->value())
                     .arg(webServer_->errorString()));
        preferences_.setValue("WebServer/Enabled", webServer_ && webServer_->running());
    }
    void createMenus() {
        auto action = [this](QMenu *menu, const char *zh, const char *en, std::function<void()> fn,
                             const QKeySequence &key = QKeySequence{}) {
            auto *a = menu->addAction(trUi(zh, en));
            if (!key.isEmpty())
                a->setShortcut(key);
            connect(a, &QAction::triggered, this, std::move(fn));
            menuTexts_.push_back({a, zh, en});
            return a;
        };
        fileMenu_ = menuBar()->addMenu(trUi("文件(&F)", "File(&F)"));
        action(fileMenu_, "加载公式", "Load Maneuvers", [this] { loadFile(); });
        auto *saveText = action(fileMenu_, "保存公式文本", "Save Maneuvers", [this] { saveFile(true); });
        auto *saveHtml = action(fileMenu_, "保存为 HTML", "Save as HTML", [this] { exportHtml(); });
        fileMenu_->addSeparator();
        action(fileMenu_, "打印设置", "Printer Setup", [this] {
            QPrintDialog dialog(&printer_, this);
            dialog.setWindowTitle(trUi("打印设置", "Printer Setup"));
            dialog.exec();
        });
        auto *printAll = action(fileMenu_, "打印全部魔方", "Print All Cubes", [this] { printRows(false); });
        auto *printSelected =
            action(fileMenu_, "打印选中魔方", "Print Selected Cubes", [this] { printRows(true); });
        fileMenu_->addSeparator();
        action(fileMenu_, "保存工作区", "Save Workspace", [this] { saveFile(); });
        fileMenu_->addSeparator();
        action(fileMenu_, "退出", "Exit", [this] { close(); }, QKeySequence(Qt::ALT | Qt::Key_X));
        connect(fileMenu_, &QMenu::aboutToShow, this, [this, saveText, saveHtml, printAll, printSelected] {
            for (auto *a : {saveText, saveHtml, printAll})
                a->setEnabled(!rows_.empty());
            printSelected->setEnabled(
                std::any_of(rows_.begin(), rows_.end(), [](auto *r) { return r->selected(); }));
        });
        editMenu_ = menuBar()->addMenu(trUi("编辑(&Y)", "Edit(&Y)"));
        // Shortcut text only: Ctrl+Z / Ctrl+Y are routed by eventFilter so that a
        // focused text box keeps its own undo / redo.
        undoAction_ = action(editMenu_, "撤销贴纸编辑\tCtrl+Z", "Undo Sticker Edit\tCtrl+Z", [this] { undoEditor(); });
        redoAction_ = action(editMenu_, "重做贴纸编辑\tCtrl+Y", "Redo Sticker Edit\tCtrl+Y", [this] { redoEditor(); });
        undoAction_->setObjectName("undoEditorAction");
        redoAction_->setObjectName("redoEditorAction");
        editMenu_->addSeparator();
        auto *deleteSelected = action(editMenu_, "删除选中魔方", "Delete Selected Cubes",
                                      [this] { removeRows([](ResultRow *r) { return r->selected(); }); });
        editMenu_->addSeparator();
        auto *arrangeSelected = action(editMenu_, "整理选中对称魔方", "Arrange Selected Symmetric Cubes",
                                       [this] { arrangeSelectedSymmetric(); });
        auto *symInfoSelected = action(editMenu_, "标注选中魔方对称信息", "Add Symmetry Info for Selected",
                                       [this] { addSymmetryInfoSelected(); });
        editMenu_->addSeparator();
        action(editMenu_, "添加随机魔方", "Add Random Cubes", [this] { addRandom(); });
        auto *addAllInversesAction = action(editMenu_, "添加全部非同构逆魔方", "Add All Nonisomorphic Inverse Cubes",
                                            [this] { addAllNonisomorphicInverses(); });
        addAllInversesAction->setObjectName("addAllInversesAction");
        auto *wca = action(editMenu_, "生成 WCA 打乱（原版）", "Generate WCA Scrambles (Legacy)",
                           [this] { legacyWcaScrambles(); });
        wca->setToolTip(trUi("保留当前配色与二阶段设置，清空列表并生成五个随机魔方的 21 步生成公式。",
                             "Clears list and generates 5 random 21-move generators without changing colors or default Two-Phase limit."));
        editMenu_->addSeparator();
        action(editMenu_, "按图案名称排序", "Sort by Pattern Name", [this] { reorder(0); });
        action(editMenu_, "按公式长度排序", "Sort by Maneuver Length", [this] { reorder(1); });
        action(editMenu_, "按魔方 ID 排序", "Sort by Cube ID", [this] { reorder(2); });
        editMenu_->addSeparator();
        action(editMenu_, "清空主窗口", "Clear Main Window", [this] { clearMainWindow(); });
        auto *expandFirstAction = action(editMenu_, "展开第一个魔方（48 同构）", "Expand First Cube (48 Isomorphs)",
                                         [this] { expandFirstCube(); });
        expandFirstAction->setObjectName("expandFirstAction");
        action(editMenu_, "输入贴纸状态", "Input Facelet String", [this] { importState(); });
        connect(editMenu_, &QMenu::aboutToShow, this,
                [this, deleteSelected, arrangeSelected, symInfoSelected, addAllInversesAction, expandFirstAction] {
                    const bool hasSelected =
                        std::any_of(rows_.begin(), rows_.end(), [](auto *r) { return r->selected(); });
                    deleteSelected->setEnabled(hasSelected);
                    arrangeSelected->setEnabled(hasSelected);
                    symInfoSelected->setEnabled(hasSelected);
                    addAllInversesAction->setEnabled(!rows_.empty());
                    expandFirstAction->setEnabled(!rows_.empty());
                });
        runMenu_ = menuBar()->addMenu(trUi("运行(&Z)", "Run(&Z)"));
        auto *startSelectedAction =
            action(runMenu_, "开始搜索选中魔方", "Start Search for Selected", [this] { startSelected(); });
        auto *stopSelectedAction =
            action(runMenu_, "停止搜索选中魔方", "Stop Search for Selected", [this] { stopSelected(); });
        runMenu_->addSeparator();
        action(runMenu_, "设置自动运行线程数", "Set Autorun Threads", [this] {
            bool ok = false;
            const auto n = QInputDialog::getInt(this, trUi("自动运行线程数", "Autorun Threads"),
                                                trUi("同时运行的搜索数量", "Concurrent searches"),
                                                maxThreads_, 1, 32, 1, &ok);
            if (ok) {
                maxThreads_ = n;
                preferences_.setValue("Performance/ParallelRows", n);
                pumpSearches();
            }
        });
        auto *autoTwo =
            action(runMenu_, "开始二阶段自动运行", "Start Two-Phase Autorun", [this] { autorun(false); });
        auto *autoOptimal =
            action(runMenu_, "开始最优自动运行", "Start Optimal Autorun", [this] { autorun(true); });
        runMenu_->addSeparator();
        auto *xcAction =
            action(runMenu_, "Cross 快速求解", "Cross Quick Solver", [this] { openXCrossDialog(); });
        xcAction->setObjectName("xcrossMenuAction");
        auto *patternAction =
            action(runMenu_, "图案编辑器…", "Pattern Editor…", [this] { openPatternEditor(); });
        patternAction->setObjectName("patternEditorMenuAction");
        action(runMenu_, "对称编辑器…", "Symmetry Editor…", [this] { openSymmetryEditor(); })
            ->setObjectName("symmetryEditorMenuAction");
        connect(runMenu_, &QMenu::aboutToShow, this,
                [this, startSelectedAction, stopSelectedAction, autoTwo, autoOptimal] {
                    const bool selected =
                        std::any_of(rows_.begin(), rows_.end(), [](auto *r) { return r->selected(); });
                    startSelectedAction->setEnabled(selected);
                    stopSelectedAction->setEnabled(selected);
                    autoTwo->setText(autoRun_ && !autoOptimal_
                                         ? trUi("停止二阶段自动运行", "Stop Two-Phase Autorun")
                                         : trUi("开始二阶段自动运行", "Start Two-Phase Autorun"));
                    autoOptimal->setText(autoRun_ && autoOptimal_
                                             ? trUi("停止最优自动运行", "Stop Optimal Autorun")
                                             : trUi("开始最优自动运行", "Start Optimal Autorun"));
                    autoTwo->setEnabled(!autoRun_ || !autoOptimal_);
                    autoOptimal->setEnabled(!autoRun_ || autoOptimal_);
                });
        optionsMenu_ = menuBar()->addMenu(trUi("选项(&O)", "Options(&O)"));
        sliceAction_ = action(optionsMenu_, "允许中层转动（计 1 步）", "Allow Slice Moves", [] {});
        sliceAction_->setObjectName("sliceMovesAction");
        quarterAction_ = action(optionsMenu_, "按 90° 计步（QTM）", "Count Quarter Turns (QTM)", [] {});
        quarterAction_->setObjectName("quarterTurnsAction");
        for (auto *toggle : {sliceAction_, quarterAction_}) {
            toggle->setCheckable(true);
            connect(toggle, &QAction::toggled, this, [this] { toggleMetric(); });
        }
        optionsMenu_->addSeparator();
        action(optionsMenu_, "二阶段算法", "Two-Phase Algorithm", [this] { solverOptions(false); });
        action(optionsMenu_, "最优求解器", "Optimal Solver", [this] { solverOptions(true); });
        action(optionsMenu_, "Web 服务器…", "Web Server…", [this] { webServerDialog(); })
            ->setObjectName("webServerAction");
        perfMenu_ = optionsMenu_->addMenu(trUi("性能模式", "Performance"));
        auto *perfGroup = new QActionGroup(this);
        const std::array<std::pair<const char *, const char *>, 3> perfNames = {
            {{"静音 / 省电（约 50% 核心）", "Quiet (~50% cores)"},
             {"均衡（默认，留核防卡顿）", "Balanced (Default)"},
             {"全速（满核并发）", "Full Speed (All cores)"}}};
        for (int i = 0; i < 3; ++i) {
            perfActions_[i] = action(perfMenu_, perfNames[i].first, perfNames[i].second, [this, i] {
                set_performance_profile(static_cast<PerformanceProfile>(i));
                preferences_.setValue("Performance/Profile", i);
                if (perfActions_[i])
                    perfActions_[i]->setChecked(true);
            });
            perfActions_[i]->setCheckable(true);
            perfGroup->addAction(perfActions_[i]);
        }
        maxThreads_ = std::clamp(preferences_.value("Performance/ParallelRows", 4).toInt(), 1, 32);
        const int savedPerf = std::clamp(preferences_.value("Performance/Profile", 1).toInt(), 0, 2);
        set_performance_profile(static_cast<PerformanceProfile>(savedPerf));
        perfActions_[savedPerf]->setChecked(true);
        optionsMenu_->addSeparator();
        skipIsoOnLoad_ = preferences_.value("Options/SkipIsoOnLoad", false).toBool();
        isoIncludeInverse_ = preferences_.value("Options/IsoIncludeInverse", false).toBool();
        auto *skipIsoAction = action(optionsMenu_, "加载时跳过同构魔方", "Skip Isomorphics on Load", [] {});
        skipIsoAction->setObjectName("skipIsoOnLoadAction");
        skipIsoAction->setCheckable(true);
        skipIsoAction->setChecked(skipIsoOnLoad_);
        connect(skipIsoAction, &QAction::toggled, this, [this](bool checked) {
            skipIsoOnLoad_ = checked;
            preferences_.setValue("Options/SkipIsoOnLoad", checked);
        });
        auto *isoInvAction = action(optionsMenu_, "同构包含逆置换", "Isomorphy Includes Inversion", [] {});
        isoInvAction->setObjectName("isoIncludeInverseAction");
        isoInvAction->setCheckable(true);
        isoInvAction->setChecked(isoIncludeInverse_);
        connect(isoInvAction, &QAction::toggled, this, [this](bool checked) {
            isoIncludeInverse_ = checked;
            preferences_.setValue("Options/IsoIncludeInverse", checked);
            if (patternEditor_)
                patternEditor_->setIsoIncludeInverse(checked);
            if (symmetryEditor_)
                symmetryEditor_->setIsoIncludeInverse(checked);
        });
        optionsMenu_->addSeparator();
        auto *centers = optionsMenu_->addAction(trUi("使用中心方向约束", "Use Center Orientations"));
        menuTexts_.push_back({centers, "使用中心方向约束", "Use Center Orientations"});
        centers->setCheckable(true);
        connect(centers, &QAction::toggled, this, [this](bool yes) {
            stopReplay();
            pushUndoSnapshot();
            if (yes)
                centers_ = rememberedCenters_;
            else {
                rememberedCenters_ = centers_;
                centers_.fill(-1);
            }
            dirty_ = true;
            refresh();
        });
        auto *editCenters =
            action(optionsMenu_, "编辑中心方向", "Edit Center Orientations", [this] { centersDialog(); });
        connect(optionsMenu_, &QMenu::aboutToShow, this, [this, centers, editCenters] {
            const bool enabled = std::any_of(centers_.begin(), centers_.end(), [](int n) { return n >= 0; });
            const QSignalBlocker blocked(centers);
            centers->setChecked(enabled);
            editCenters->setEnabled(enabled);
            updateToggleLeftText();
        });
        optionsMenu_->addSeparator();
        nightAction_ = action(optionsMenu_, "夜晚模式", "Dark Mode", [this] { changeAppearance(!dark_); });
        nightAction_->setCheckable(true);
        viewsMenu_ = optionsMenu_->addMenu(trUi("魔方显示", "Cube View"));
        auto *viewGroup = new QActionGroup(this);
        const std::array<std::pair<const char *, const char *>, 3> viewNames = {
            {{"经典展开", "Classic"}, {"2D 展开", "2D Net"}, {"3D 魔方", "3D Cube"}}};
        for (int i = 0; i < 3; ++i) {
            viewActions_[i] =
                action(viewsMenu_, viewNames[i].first, viewNames[i].second, [this, i] { setView(i); });
            viewActions_[i]->setCheckable(true);
            viewGroup->addAction(viewActions_[i]);
        }
        viewActions_[0]->setChecked(true);
        paletteMenu_ = optionsMenu_->addMenu(trUi("配色方案", "Color Palette"));
        paletteMenu_->setObjectName("paletteMenu");
        auto *paletteGroup = new QActionGroup(this);
        paletteGroup->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
        const std::array<std::pair<const char *, const char *>, 3> paletteNames = {
            {{"默认配色", "Default"}, {"柔和标准", "Soft Standard"}, {"高对比", "High Contrast"}}};
        for (int p = 0; p < 3; ++p) {
            paletteActions_[p] = action(paletteMenu_, paletteNames[p].first, paletteNames[p].second,
                                        [this, p] { applyPalettePreset(p); });
            paletteActions_[p]->setCheckable(true);
            paletteActions_[p]->setObjectName(QString("palettePreset%1").arg(p));
            paletteGroup->addAction(paletteActions_[p]);
        }
        connect(paletteMenu_, &QMenu::aboutToShow, this, [this] { updatePaletteChecks(); });
        stickerLettersAction_ = action(optionsMenu_, "贴纸显示颜色字母", "Show Color Letters on Stickers",
                                       [this] { setStickerLetters(!stickerLetters_); });
        stickerLettersAction_->setCheckable(true);
        stickerLettersAction_->setObjectName("stickerLettersAction");
        action(optionsMenu_, "自定义选中颜色", "Customize Active Color", [this] { customColor(); });
        auto *shortcutsAction =
            action(optionsMenu_, "快捷键设置", "Keyboard Shortcuts", [this] { shortcutsDialog(); });
        shortcutsAction->setObjectName("shortcutsMenuAction");
        toggleLeftAction_ = optionsMenu_->addAction(trUi("展开主窗口", "Expand Main Window"));
        toggleLeftAction_->setObjectName("toggleMainWindowAction");
        connect(toggleLeftAction_, &QAction::triggered, this, [this] {
            if (!left_ || left_->isHidden())
                showLeft();
            else
                hideLeft();
        });
        action(optionsMenu_, "MCP 接口配置", "MCP Configuration", [this] {
            const auto path = baseDirectory() + "/mcp-config.json";
            if (!QFileInfo::exists(path) || !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
                warn(trUi("无法打开 MCP 配置文件：\n", "Unable to open MCP config:\n") + path);
        });
        action(optionsMenu_, "搜索统计", "Statistics", [this] { showStatistics(); });
        helpMenu_ = menuBar()->addMenu(trUi("帮助(&H)", "Help(&H)"));
        action(
            helpMenu_, "使用说明", "Help Contents",
            [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(helpFilePath())); },
            QKeySequence::HelpContents);
        action(helpMenu_, "关于", "About", [this] {
            QMessageBox::about(
                this, "Cube Explorer - Modern version",
                trUi("Cube Explorer - Modern version\n"
                     "基于 Herbert Kociemba 原始 Cube Explorer\n"
                     "C++20 / Qt · GPL-3.0\n"
                     "制作：云起Arrebol",
                     "Cube Explorer - Modern version\n"
                     "Based on Herbert Kociemba's original Cube Explorer\n"
                     "C++20 / Qt · GPL-3.0\n"
                     "Created by: 云起Arrebol"));
        });
        cornerBar_ = new QWidget;
        auto *cornerLayout = new QHBoxLayout(cornerBar_);
        cornerLayout->setContentsMargins(0, 2, 6, 2);
        cornerLayout->setSpacing(4);
        langToggle_ = new QToolButton(cornerBar_);
        langToggle_->setObjectName("langToggle");
        langToggle_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        langToggle_->setAutoRaise(true);
        langToggle_->setCursor(Qt::PointingHandCursor);
        connect(langToggle_, &QToolButton::clicked, this, [this] { setLanguage(!english_); });
        themeToggle_ = new QToolButton(cornerBar_);
        themeToggle_->setObjectName("themeToggle");
        themeToggle_->setAutoRaise(true);
        themeToggle_->setCursor(Qt::PointingHandCursor);
        connect(themeToggle_, &QToolButton::clicked, this, [this] { changeAppearance(!dark_); });
        cornerLayout->addWidget(langToggle_);
        cornerLayout->addWidget(themeToggle_);
        menuBar()->setCornerWidget(cornerBar_, Qt::TopRightCorner);
    }

  protected:
    void resizeEvent(QResizeEvent *event) override {
        QMainWindow::resizeEvent(event);
        if (!scalePending_ && !scaling_) {
            scalePending_ = true;
            QTimer::singleShot(16, this, [this] {
                scalePending_ = false;
                updateScale();
            });
        }
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (loading_) {
            if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape)
                cancelLoad_ = true;
            if (event->isInputEvent() || event->type() == QEvent::Shortcut ||
                event->type() == QEvent::ContextMenu || event->type() == QEvent::Drop)
                return true;
        }
        if ((event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) &&
            QApplication::activeWindow() == this) {
            const int code = static_cast<QKeyEvent *>(event)->key();
            if (code == Qt::Key_Shift || code == Qt::Key_Control)
                QTimer::singleShot(0, this, [this] { updateStatusHint(); });
        }
        if (event->type() == QEvent::KeyPress && QApplication::activeWindow() == this) {
            auto *key = static_cast<QKeyEvent *>(event);
            const bool inText = isTextInputWidget(QApplication::focusWidget());
            if (object == formulaInput_ && key->modifiers() == Qt::NoModifier &&
                (key->key() == Qt::Key_Up || key->key() == Qt::Key_Down)) {
                stepFormulaHistory(key->key() == Qt::Key_Up ? 1 : -1);
                return true;
            }
            // 1-6 pick the brush (URFDLB colors) while no text box has focus.
            if (!inText && (key->modifiers() == Qt::NoModifier || key->modifiers() == Qt::KeypadModifier) &&
                key->key() >= Qt::Key_1 && key->key() <= Qt::Key_6) {
                setBrush(face_names[key->key() - Qt::Key_1]);
                return true;
            }
            if (!inText && key->modifiers() == Qt::ControlModifier && key->key() == Qt::Key_Z) {
                undoEditor();
                return true;
            }
            if (!inText && ((key->modifiers() == Qt::ControlModifier && key->key() == Qt::Key_Y) ||
                            (key->modifiers() == (Qt::ControlModifier | Qt::ShiftModifier) &&
                             key->key() == Qt::Key_Z))) {
                redoEditor();
                return true;
            }
            if ((loading_ && key->key() == Qt::Key_Escape) ||
                (!inText && key->key() == Qt::Key_Delete &&
                 std::any_of(rows_.begin(), rows_.end(), [](auto *r) { return r->selected(); })) ||
                (key->key() == Qt::Key_F && key->modifiers().testFlag(Qt::ControlModifier))) {
                keyPressEvent(key);
                return true;
            }
        }
        if (event->type() == QEvent::MouseButtonPress &&
            (object == ordinaryScroll_->viewport() || object == ordinaryScroll_->widget())) {
            if (static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
                clearSelection();
            } else if (static_cast<QMouseEvent *>(event)->button() == Qt::RightButton) {
                backgroundMenu(static_cast<QMouseEvent *>(event)->globalPosition().toPoint());
                return true;
            }
        }
        return QMainWindow::eventFilter(object, event);
    }
    void keyPressEvent(QKeyEvent *e) override {
        if (loading_ && e->key() == Qt::Key_Escape) {
            cancelLoad_ = true;
            e->accept();
        } else if (e->key() == Qt::Key_Delete &&
                   std::any_of(rows_.begin(), rows_.end(), [](auto *r) { return r->selected(); })) {
            removeRows([](auto *r) { return r->selected(); });
            e->accept();
        } else if (e->key() == Qt::Key_F && e->modifiers().testFlag(Qt::ControlModifier)) {
            saveDefaultSolver();
            e->accept();
        } else
            QMainWindow::keyPressEvent(e);
    }
    void closeEvent(QCloseEvent *e) override {
        if (loading_) {
            cancelLoad_ = true;
            e->ignore();
            return;
        }
        if (!closing_ && dirty_) {
            const auto answer = QMessageBox::question(
                this, trUi("退出 Cube Explorer", "Exit Cube Explorer"),
                trUi("是否保存主窗口内容后退出？", "Save main window contents before exiting?"),
                QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
            if (answer != QMessageBox::No && (answer != QMessageBox::Yes || !saveFile())) {
                e->ignore();
                return;
            }
        }
        closing_ = true;
        autoRun_ = false;
        autorunTimer_.stop();
        stopReplay();
        for (auto *r : rows_)
            r->stop();
        if (formulaPanel_)
            formulaPanel_->stopSearch();
        if (patternEditor_)
            patternEditor_->stopSearch();
        if (symmetryEditor_)
            symmetryEditor_->stopSearch();
        if (webServer_)
            webServer_->stop();
        preferences_.sync();
        QMainWindow::closeEvent(e);
    }

  public:
    [[nodiscard]] QString idleStatusHint(Qt::KeyboardModifiers modifiers) const { return statusHintText(modifiers); }
    explicit MainWindow() : preferences_(settingsFile(), QSettings::IniFormat) {
        if (QApplication::instance()->property("testMode").toBool())
            preferences_.clear();
        centers_.fill(-1);
        const std::array<QColor, 6> oldDefaults = {QColor("#ffff00"), QColor("#008000"), QColor("#ff0000"),
                                                   QColor("#ffffff"), QColor("#0000ff"), QColor("#ff8000")};
        for (int i = 0; i < 6; ++i) {
            const auto key = QString("Colors/%1").arg(face_names[i]);
            const QColor saved(preferences_.value(key).toString());
            if (saved.isValid() && saved != oldDefaults[i])
                colors_[i] = saved;
        }
        dark_ = preferences_.value("Appearance/Dark", false).toBool();
        stickerLetters_ = preferences_.value("Appearance/StickerLetters", false).toBool();
        english_ = preferences_.value("Appearance/English", false).toBool();
        loadSolverOptions();
        setUiEnglish(english_);
        qApp->installEventFilter(this);
        setWindowTitle("untitled - Cube Explorer Modern");
        setMinimumSize(380, 530);
        resize(510, 730);
        createMenus();
        split_ = new QSplitter;
        split_->setChildrenCollapsible(false);
        setCentralWidget(split_);
        ordinaryScroll_ = new QScrollArea;
        ordinaryScroll_->setObjectName("mainResults");
        ordinaryScroll_->setWidgetResizable(true);
        ordinaryScroll_->setMinimumWidth(150);
        auto *ordinaryBody = new QWidget;
        ordinaryBody->setObjectName("mainResultsBody");
        ordinaryRows_ = new QVBoxLayout(ordinaryBody);
        ordinaryRows_->setContentsMargins(0, 0, 0, 0);
        ordinaryRows_->setSpacing(0);
        ordinaryRows_->addStretch();
        ordinaryScroll_->setWidget(ordinaryBody);
        left_ = ordinaryScroll_;
        split_->addWidget(left_);

        right_ = new QWidget;
        right_->setObjectName("stickerEditor");
        right_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        right_->setMaximumWidth(510);
        auto *layout = new QVBoxLayout(right_);
        layout->setSizeConstraint(QLayout::SetNoConstraint);
        layout->setContentsMargins(6, 6, 6, 8);
        layout->setSpacing(6);
        editorView_ = new OriginalEditorView;
        editorView_->setAutoFix(preferences_.value("Editor/AutoFix", true).toBool());
        editorView_->onAutoFix = [this](bool value) { preferences_.setValue("Editor/AutoFix", value); };
        editorView_->onSticker = [this](int index, Qt::MouseButton button, Qt::KeyboardModifiers mods) {
            editSticker(index, button, mods);
        };
        editorView_->onViewChanged = [this](int view) {
            currentView_ = std::clamp(view, 0, 2);
            if (currentView_ >= 0 && currentView_ < static_cast<int>(viewActions_.size()))
                viewActions_[currentView_]->setChecked(true);
            preferences_.setValue("Appearance/View", currentView_);
            const double yaw = editorView_->canvas()->yaw();
            const double pitch = editorView_->canvas()->pitch();
            for (auto *row : rows_) {
                row->setViewMode(currentView_);
                row->setCamera(yaw, pitch, 1.0);
            }
        };
        editorView_->onBrushPicked = [this](char color) { setBrush(color); };
        editorView_->onUndo = [this] { undoEditor(); };
        editorView_->onRedo = [this] { redoEditor(); };
        editorView_->canvas()->onCameraChanged = [this](double yaw, double pitch, double) {
            for (auto *row : rows_)
                row->setCamera(yaw, pitch, 1.0);
        };
        layout->addWidget(editorView_);

        // Compact Agent-style quick speedcubing presets & XC/XXC shortcut strip
        auto *presetRow = new QHBoxLayout;
        presetRow->setContentsMargins(2, 0, 2, 0);
        presetRow->setSpacing(5);
        auto makeChip = [](const char *objectName, bool accent = false) {
            auto *chip = new QToolButton;
            chip->setObjectName(objectName);
            chip->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            chip->setProperty("presetChip", true);
            if (accent)
                chip->setProperty("presetAccent", true);
            chip->setCursor(Qt::PointingHandCursor);
            return chip;
        };
        presetZbls_ = makeChip("presetZbls");
        presetOll_ = makeChip("presetOll");
        presetF2l_ = makeChip("presetF2l");
        presetOllcp_ = makeChip("presetOllcp");
        presetXCross_ = makeChip("presetXCross", true);
        connect(presetZbls_, &QToolButton::clicked, this, [this] { applyZblsPreset(); });
        connect(presetOll_, &QToolButton::clicked, this, [this] { applyOllPreset(); });
        connect(presetF2l_, &QToolButton::clicked, this, [this] { applyF2lPreset(); });
        connect(presetOllcp_, &QToolButton::clicked, this, [this] { applyOllcpPreset(); });
        connect(presetXCross_, &QToolButton::clicked, this, [this] { openXCrossDialog(); });
        presetRow->addWidget(presetZbls_);
        presetRow->addWidget(presetOll_);
        presetRow->addWidget(presetF2l_);
        presetRow->addWidget(presetOllcp_);
        presetRow->addStretch();
        presetRow->addWidget(presetXCross_);
        layout->addLayout(presetRow);

        auto *controls = new QHBoxLayout;
        controls->setSpacing(5);
        // Texts of all controls below come from retranslateUi().
        selectBox_ = new QGroupBox;
        auto *selectLayout = new QVBoxLayout(selectBox_);
        selectLayout->setContentsMargins(6, 15, 6, 6);
        selectLayout->setSpacing(6);
        solve_ = new QPushButton;
        generate_ = new QPushButton;
        solve_->setObjectName("solveCurrent");
        generate_->setObjectName("generateCurrent");
        for (auto *b : {solve_, generate_}) {
            b->setCursor(Qt::PointingHandCursor);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
            selectLayout->addWidget(b);
        }
        connect(solve_, &QPushButton::clicked, this, [this] { chooseMode(false); });
        connect(generate_, &QPushButton::clicked, this, [this] { chooseMode(true); });
        controls->addWidget(selectBox_, 31);
        moveBox_ = new QGroupBox;
        auto *moveLayout = new QGridLayout(moveBox_);
        moveLayout->setContentsMargins(6, 15, 6, 6);
        moveLayout->setSpacing(3);
        constexpr std::string_view moves = "RUFLDBrufldbMESxyz";
        for (int i = 0; i < 18; ++i) {
            auto *button = new MoveButton(moves[i]);
            button->setCursor(Qt::PointingHandCursor);
            button->onMove = [this](Move m) { applyMove(m); };
            moveLayout->addWidget(button, i / 3, i % 3);
        }
        controls->addWidget(moveBox_, 36);
        resetBox_ = new QGroupBox;
        auto *resetLayout = new QGridLayout(resetBox_);
        resetLayout->setContentsMargins(6, 15, 6, 6);
        resetLayout->setSpacing(4);
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col) {
                auto *b = new QPushButton;
                b->setProperty("resetKind", row);
                b->setProperty("resetPieces", col);
                b->setObjectName("resetButton");
                b->setCursor(Qt::PointingHandCursor);
                b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
                b->setMinimumWidth(col ? 25 : 62);
                if (col)
                    b->setMaximumWidth(27);
                b->setStyleSheet("padding:2px 1px;");
                resetButtons_[row * 3 + col] = b;
                resetLayout->addWidget(b, row, col);
                connect(b, &QPushButton::clicked, this, [this, row, col] {
                    resetEditor(static_cast<editor::Reset>(row), static_cast<editor::Pieces>(col));
                });
            }
        resetLayout->setColumnStretch(0, 3);
        controls->addWidget(resetBox_, 33);
        layout->addLayout(controls);
        inputBox_ = new QGroupBox;
        inputBox_->setObjectName("formulaInputGroup");
        auto *inputLayout = new QHBoxLayout(inputBox_);
        inputLayout->setContentsMargins(7, 15, 7, 7);
        inputLayout->setSpacing(5);
        formulaInput_ = new QLineEdit;
        formulaInput_->setObjectName("formulaInput");
        inverseButton_ = new QPushButton;
        inverseButton_->setObjectName("inverseApplyButton");
        inverseButton_->setCursor(Qt::PointingHandCursor);
        applyButton_ = new QPushButton;
        applyButton_->setObjectName("applyFormulaButton");
        applyButton_->setCursor(Qt::PointingHandCursor);
        inputLayout->addWidget(formulaInput_, 1);
        inputLayout->addWidget(inverseButton_);
        inputLayout->addWidget(applyButton_);
        layout->addWidget(inputBox_);
        formulaInput_->setClearButtonEnabled(true);
        formulaHistory_ = preferences_.value("Formula/History").toStringList();
        if (formulaHistory_.size() > kMaxFormulaHistory)
            formulaHistory_ = formulaHistory_.mid(0, kMaxFormulaHistory);
        connect(applyButton_, &QPushButton::clicked, this, [this] { applyFormulaInput(false); });
        connect(inverseButton_, &QPushButton::clicked, this, [this] { applyFormulaInput(true); });
        connect(formulaInput_, &QLineEdit::returnPressed, this, [this] { applyFormulaInput(false); });
        connect(formulaInput_, &QLineEdit::textChanged, this, [this] { updateFormulaInputState(); });
        connect(formulaInput_, &QLineEdit::textEdited, this, [this] { formulaHistoryIndex_ = -1; });
        for (auto *childLayout : right_->findChildren<QLayout *>())
            if (!childLayout->parentWidget() || !editorView_->isAncestorOf(childLayout->parentWidget()))
                scalableLayouts_.push_back({childLayout, childLayout->contentsMargins(), childLayout->spacing()});
        split_->addWidget(right_);
        left_->hide();
        statusBar()->setSizeGripEnabled(false);
        if (!qApp->property("testMode").toBool()) {
            auto *backup = new QTimer(this);
            connect(backup, &QTimer::timeout, this, [this] {
                if (!dirty_ || closing_ || loading_ || replayTimer_.isActive() || QApplication::activeModalWidget()) return;
                try {
                    savePath(QFileInfo(preferences_.fileName()).absolutePath() + "/autosave.cex", false, true);
                    preferences_.sync();
                } catch (const std::exception &e) {
                    qWarning() << friendlyError(e.what());
                }
            });
            backup->start(120000);
        }
        connect(&replayTimer_, &QTimer::timeout, this, [this] { replayStep(); });
        connect(&autorunTimer_, &QTimer::timeout, this, [this] { autorunTick(); });
        setupShortcuts();
        const int savedView = std::clamp(preferences_.value("Appearance/View", 0).toInt(), 0, 2);
        setView(savedView);
        retranslateUi();
        changeAppearance(dark_);
        updateScale(true);
        refresh();
        updateBusy();
        const bool slices = preferences_.value("Options/SliceMoves", false).toBool();
        const bool quarters = preferences_.value("Options/QuarterTurns", false).toBool();
        setMetric(quarters ? (slices ? TurnMetric::QuarterSlice : TurnMetric::Quarter)
                           : (slices ? TurnMetric::FaceSlice : TurnMetric::Face));
        if (preferences_.value("WebServer/Enabled", false).toBool() && !startWebServer())
            statusBar()->showMessage(trUi("Web 服务器未启动：", "Web server not started: ") + webServer_->errorString());
    }
    // For the UI harness and for starting it again with the program.
    bool enableWebServer(int port) {
        preferences_.setValue("WebServer/Port", port);
        return startWebServer();
    }
    void discardRows() {
        removeRows([](auto *) { return true; });
    }
    void disableWebServer() {
        if (webServer_)
            webServer_->stop();
    }
    SymmetryEditorDialog *symmetryEditor() const {
        return symmetryEditor_;
    }
    TurnMetric metric() const {
        return metric_;
    }
    ~MainWindow() override {
        closing_ = true;
        for (auto *row : rows_) {
            row->onBusy = {};
            row->onFinished = {};
            row->stop();
        }
        if (formulaPanel_) {
            formulaPanel_->onBusy = {};
            formulaPanel_->stopSearch();
            delete formulaPanel_;
        }
        if (patternEditor_) {
            patternEditor_->stopSearch();
            delete patternEditor_;
        }
        delete symmetryEditor_;
        webReplies_.clear();
        delete webServer_;
        for (auto *row : rows_)
            delete row;
        rows_.clear();
    }
    PatternState pattern() const {
        auto p = parse_pattern_facelets(raw_);
        p.center_ori = centers_;
        const auto valid = validate_pattern(p);
        if (!valid)
            throw std::invalid_argument(valid.message);
        return p;
    }
    void restore(const PatternState &p, bool recordUndo = false) {
        stopReplay();
        if (recordUndo)
            pushUndoSnapshot();
        raw_ = format_pattern_facelets(p);
        centers_ = p.center_ori;
        for (int i = 0; i < 6; ++i)
            rememberedCenters_[i] = std::max<int>(0, centers_[i]);
        dirty_ = true;
        refresh();
    }
    void editSticker(int index, Qt::MouseButton button, Qt::KeyboardModifiers modifiers) {
        stopReplay();
        if (index < 0 || index >= 54)
            return;
        if (index % 9 == 4) {
            if (button == Qt::LeftButton) {
                const auto picked = static_cast<char>(std::toupper(static_cast<unsigned char>(raw_[index])));
                if (face_names.find(picked) == std::string_view::npos)
                    return;
                brush_ = picked;
                refresh();
            } else if (std::any_of(centers_.begin(), centers_.end(), [](int n) { return n >= 0; }))
                centersDialog();
            return;
        }
        pushUndoSnapshot();
        if (button == Qt::LeftButton) {
            // Ctrl paints an orientation-only marker in the current brush color:
            // only this sticker's color is known, the cubie identity is free.
            raw_[index] = modifiers.testFlag(Qt::ShiftModifier)
                              ? static_cast<char>(std::tolower(static_cast<unsigned char>(brush_)))
                          : modifiers.testFlag(Qt::ControlModifier) ? colorMarker(brush_)
                                                                    : brush_;
            if (editorView_->autoFix()) {
                const auto corrected = editor::check_facelet(raw_, index, false);
                if (!corrected.corrections.empty()) {
                    QStringList messages;
                    for (auto c : corrected.corrections) {
                        if (c == editor::Correction::CornerTwist)
                            messages << trUi("角块总扭转已修正。", "Twist error: the corner twist has been corrected.");
                        if (c == editor::Correction::EdgeFlip)
                            messages << trUi("棱块总翻转已修正。", "Flip error: the edge flip has been corrected.");
                        if (c == editor::Correction::PermutationParity)
                            messages << trUi("角棱置换奇偶不一致，已修正。", "Parity error: two edges have been exchanged.");
                    }
                    refresh();
                    warn(messages.join("\n"));
                }
            }
        } else
            raw_[index] = '?';
        dirty_ = true;
        refresh();
    }
    // Applies the input box formula (or its inverse) and records it in the history.
    void applyFormulaInput(bool inverse) {
        const auto text = formulaInput_->text();
        try {
            if (inverse)
                applyInverseFormula(text);
            else
                applyFormula(text);
        } catch (const std::exception &e) {
            warn(friendlyError(e.what()));
            return;
        }
        rememberFormula(text);
    }
    void rememberFormula(const QString &text) {
        const auto entry = text.simplified();
        formulaHistoryIndex_ = -1;
        if (entry.isEmpty())
            return;
        formulaHistory_.removeAll(entry);
        formulaHistory_.prepend(entry);
        while (formulaHistory_.size() > kMaxFormulaHistory)
            formulaHistory_.removeLast();
        preferences_.setValue("Formula/History", formulaHistory_);
    }
    // Up = older, Down = newer; leaving the newest entry restores the draft.
    void stepFormulaHistory(int direction) {
        if (formulaHistory_.isEmpty())
            return;
        if (formulaHistoryIndex_ < 0) {
            if (direction < 0)
                return;
            formulaHistoryDraft_ = formulaInput_->text();
        }
        const int next = std::clamp(formulaHistoryIndex_ + direction, -1, static_cast<int>(formulaHistory_.size()) - 1);
        formulaHistoryIndex_ = next;
        formulaInput_->setText(next < 0 ? formulaHistoryDraft_ : formulaHistory_[next]);
        formulaInput_->end(false);
    }
    // Live check of the formula box: step count in the group title, red frame
    // and the parser's message for an unreadable formula.
    void updateFormulaInputState() {
        if (!formulaInput_ || !inputBox_)
            return;
        const auto text = formulaInput_->text();
        QString title = trUi("输入公式", "Formula");
        QString tip = formulaInput_->property("defaultToolTip").toString();
        bool invalid = false;
        if (!text.trimmed().isEmpty()) {
            try {
                const auto moves = editor::parse_legacy_moves(text.toStdString());
                const int turns = turn_count(moves), rotations = rotation_count(moves);
                title += rotations ? trUi(" · %1 步 + %2 次转体", " · %1 turns + %2 rotations").arg(turns).arg(rotations)
                                   : trUi(" · %1 步", " · %1 turns").arg(turns);
            } catch (const std::exception &e) {
                invalid = true;
                title += trUi(" · 无法识别", " · not recognized");
                tip = friendlyError(e.what()) + "\n" + tip;
            }
        }
        inputBox_->setTitle(title);
        formulaInput_->setToolTip(tip);
        if (formulaInput_->property("invalid").toBool() != invalid) {
            formulaInput_->setProperty("invalid", invalid);
            formulaInput_->style()->unpolish(formulaInput_);
            formulaInput_->style()->polish(formulaInput_);
        }
    }
    void setBrush(char color) {
        if (face_names.find(color) == std::string_view::npos)
            return;
        brush_ = color;
        refresh();
    }
    void applyMove(Move move) {
        stopReplay();
        pushUndoSnapshot();
        const std::array<Move, 1> moves = {move};
        applyEditorMoves(moves);
        dirty_ = true;
        refresh();
    }
    void applyFormula(const QString &text) {
        stopReplay();
        const auto moves = editor::parse_legacy_moves(text.toStdString());
        pushUndoSnapshot();
        applyEditorMoves(moves);
        dirty_ = true;
        refresh();
    }
    void applyInverseFormula(const QString &text) {
        stopReplay();
        const auto moves = cube::inverse(editor::parse_legacy_moves(text.toStdString()));
        pushUndoSnapshot();
        applyEditorMoves(moves);
        dirty_ = true;
        refresh();
    }
    static char colorMarker(char color) {
        const auto index = face_names.find(color);
        return index == std::string_view::npos ? '@' : static_cast<char>('0' + index);
    }
    // Orientation-only marker in the color of the center currently on top.
    char topColorMarker() const {
        return colorMarker(static_cast<char>(std::toupper(static_cast<unsigned char>(raw_[4]))));
    }
    // Builds a clean solved base preserving the current center-color orientation.
    std::string solvedBaseKeepingFrame() const {
        std::string s(54, '?');
        for (int face = 0; face < 6; ++face) {
            const char center = static_cast<char>(std::toupper(static_cast<unsigned char>(raw_[face * 9 + 4])));
            const char fill = face_names.find(center) == std::string_view::npos ? face_names[face] : center;
            for (int tile = 0; tile < 9; ++tile)
                s[face * 9 + tile] = fill;
        }
        return s;
    }
    void applyZblsPreset() {
        stopReplay();
        pushUndoSnapshot();
        raw_ = solvedBaseKeepingFrame();
        // Mask top-layer corners and edge side stickers to '?', mark 4 U edges with a
        // Ctrl orientation marker in the top center's color (any holding / bottom color).
        const char top = topColorMarker();
        for (int idx : {0, 2, 6, 8, 9, 10, 11, 18, 19, 20, 36, 37, 38, 45, 46, 47})
            raw_[idx] = '?';
        for (int idx : {1, 3, 5, 7})
            raw_[idx] = top;
        dirty_ = true;
        refresh();
    }
    void applyOllPreset() {
        stopReplay();
        pushUndoSnapshot();
        raw_ = solvedBaseKeepingFrame();
        // Mask top-layer sides to '?', mark all 8 U-face non-center stickers with the
        // top center's color as Ctrl orientation markers.
        const char top = topColorMarker();
        for (int idx : {9, 10, 11, 18, 19, 20, 36, 37, 38, 45, 46, 47})
            raw_[idx] = '?';
        for (int idx : {0, 1, 2, 3, 5, 6, 7, 8})
            raw_[idx] = top;
        dirty_ = true;
        refresh();
    }
    void applyF2lPreset() {
        stopReplay();
        pushUndoSnapshot();
        raw_ = solvedBaseKeepingFrame();
        for (int idx : {0, 1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 18, 19, 20, 36, 37, 38, 45, 46, 47})
            raw_[idx] = '?';
        dirty_ = true;
        refresh();
    }
    void applyOllcpPreset() {
        stopReplay();
        pushUndoSnapshot();
        raw_ = solvedBaseKeepingFrame();
        // F2L + all 4 U-layer corners remain full color; 4 U-layer edges keep a
        // top-color orientation marker only.
        const char top = topColorMarker();
        for (int idx : {10, 19, 37, 46})
            raw_[idx] = '?';
        for (int idx : {1, 3, 5, 7})
            raw_[idx] = top;
        dirty_ = true;
        refresh();
    }
    void openXCrossDialog() {
        stopReplay();
        std::optional<CubeState> baseCube;
        try {
            const auto p = pattern();
            if (ordinaryPattern(p))
                baseCube = completeCube(p);
        } catch (const std::exception &) {
            // The dialog then asks for a scramble.
        }
        XCrossDialog dialog(baseCube, colors_, uiScale_, this);
        if (dialog.exec() != QDialog::Accepted || !dialog.built())
            return;
        restore(dialog.built()->pattern, true);
        // The formulas start from the holding with the chosen color at the bottom.
        UiText note;
        if (const auto turned = dialog.built()->rotationText; !turned.isEmpty())
            note = UiText("魔方已先整体转动 %1，使所选底色朝下。请先做这个转动，再执行公式。",
                          "The cube was first turned by %1 to put the chosen color at the bottom. Do this rotation before the formula.")
                       .arg(turned);
        if (!note.isEmpty())
            statusBar()->showMessage(note.text());
        if (dialog.openSolver()) {
            auto *win = openFormula(dialog.built()->pattern, false);
            if (win) {
                win->setModuloU(false);
                win->setPreRotationMode(dialog.preRotationMode());
                win->setKeepBottom(true);
                win->setStartNote(note);
            }
        }
    }
    void resetEditor(editor::Reset reset, editor::Pieces pieces = editor::Pieces::All, bool recordUndo = true) {
        stopReplay();
        if (recordUndo)
            pushUndoSnapshot();
        const auto seed = std::random_device{}();
        auto shadow = raw_;
        editor::reset(shadow, rememberedCenters_, reset, pieces, seed);
        editor::reset(raw_, centers_, reset, pieces, seed);
        dirty_ = true;
        refresh();
    }
    ResultRow *addOrdinary(PatternState input, bool generate) {
        showLeft(0);
        auto *row = new ResultRow(std::move(input), generate);
        attachRow(row);
        return row;
    }
    ResultRow *addFormula(ResultData data) {
        showLeft();
        auto *row = new ResultRow(data.target, data.generate, true);
        attachRow(row);
        row->setFormulaResult(std::move(data));
        return row;
    }
    FormulaWindow *openFormula(PatternState input, bool generate) {
        if (formulaPanel_ && formulaPanel_->busy()) {
            const bool same = formulaPanel_->shows(input, generate);
            if (same || QMessageBox::question(this, trUi("公式窗口", "Formula Window"),
                                              trUi("公式窗口正在为另一个魔方搜索。停止并改为当前魔方吗？已找到但未添加的公式会丢失。",
                                                   "The formula window is still searching another cube. Stop it and use the current cube? Formulas not added yet will be lost.")) !=
                            QMessageBox::Yes) {
                formulaPanel_->show();
                formulaPanel_->raise();
                formulaPanel_->activateWindow();
                return same ? formulaPanel_.data() : nullptr;
            }
        }
        if (formulaPanel_)
            delete formulaPanel_;
        formulaPanel_ = new FormulaWindow(
            std::move(input), generate, [this](ResultData data) { addFormula(std::move(data)); }, this);
        formulaPanel_->onBusy = [this](bool) { updateBusy(); };
        formulaPanel_->setFaceColors(colors_);
        formulaPanel_->show();
        formulaPanel_->raise();
        formulaPanel_->activateWindow();
        return formulaPanel_;
    }
    void stopReplay() {
        replayTimer_.stop();
        replay_.reset();
    }
    void startReplay(ResultData data) {
        auto displayed = data.start;
        if (data.generate && data.formula)
            for (int i = 0; i < 6; ++i)
                if (data.target.center_ori[i] < 0) displayed.center_ori[i] = -1;
        restore(displayed, true);
        replay_ = std::move(data);
        replayPosition_ = 0;
        replayTimer_.start(400);
        replayStep();
    }
    void replayStep() {
        if (!replay_)
            return;
        if (replayPosition_ >= replay_->moves.size()) {
            replayTimer_.stop();
            statusBar()->showMessage(trUi("回放完成：%1 步", "Replay complete: %1 move(s)").arg(replay_->turns));
            return;
        }
        const auto move = replay_->moves[replayPosition_++];
        const std::array<Move, 1> moves = {move};
        applyEditorMoves(moves);
        dirty_ = true;
        refresh();
        statusBar()->showMessage(QString("%1 / %2 · %3")
                                     .arg(replayPosition_)
                                     .arg(replay_->moves.size())
                                     .arg(qstr(format_move(move))));
    }
    void savePath(const QString &path, bool legacy = false, bool recovery = false) {
        QByteArray bytes;
        if (legacy) {
            for (auto *row : rows_) {
                if (row->isFormula())
                    throw std::invalid_argument(trText("公式模式需要保存工作区，以保留部分约束和模 U 方向。", "Formula results need Save Workspace to keep their constraints and modulo-U direction."));
                if (centersOriented(row->input()))
                    throw std::invalid_argument(trText("带中心方向的魔方需要保存工作区，公式文本无法保留中心方向。", "Cubes with center orientations need Save Workspace; maneuver text cannot keep them."));
                if (auto d = row->result(true)) {
                    // Read back from the standard holding: turn to the generator's first.
                    auto generator = frame_rotations(0, (d->generate ? d->start : d->terminal).frame);
                    const auto moves = d->generate ? d->moves : cube::inverse(d->moves);
                    generator.insert(generator.end(), moves.begin(), moves.end());
                    bytes += (qstr(format_moves(generator)) + " " + row->lengthText(*d) + "   //" + row->patternName() +
                              "\r\n")
                                 .toUtf8();
                } else {
                    if (row->input().frame != 0)
                        throw std::invalid_argument(trText("整体转动过且尚未求解的魔方需要保存工作区，贴纸文本不含中心，无法保留握法。", "Unsolved cubes in a turned holding need Save Workspace; facelet text has no centers to keep it."));
                    const auto stickers = format_pattern_facelets(row->input());
                    QString line;
                    for (int i : editor::legacy_facelet_order)
                        line += stickers[i] == '?' ? QChar('N') : QChar(stickers[i]);
                    bytes += (line + "   //" + row->patternName() + "\r\n").toUtf8();
                }
            }
        } else {
            QJsonArray records;
            for (auto *row : rows_) {
                QJsonObject r{{"pattern", patternJson(row->input())},
                              {"name", row->patternName()},
                              {"generate", row->generated()},
                              {"formula_mode", row->isFormula()},
                              {"part", static_cast<int>(row->part())}};
                if (auto d = row->result(true)) {
                    r["moves"] = qstr(format_moves(d->moves));
                    r["turns"] = d->turns;
                    r["rotations"] = d->rotations;
                    r["optimality_proven"] = d->optimalityProven;
                    r["start"] = patternJson(d->start);
                    r["terminal"] = patternJson(d->terminal);
                    if (d->formula) {
                        r["search"] = d->search;
                        r["residual_u"] = d->residualU;
                        r["mcc"] = d->mcc;
                    }
                }
                records.append(r);
            }
            QJsonArray centers, remembered;
            for (auto x : centers_)
                centers.append(static_cast<int>(x));
            for (auto x : rememberedCenters_)
                remembered.append(static_cast<int>(x));
            bytes = QJsonDocument(QJsonObject{{"format", "CubeExplorerModern"},
                                              {"version", 5},
                                              {"metric", qstr(metric_suffix(metric_))},
                                              {"editor", qstr(raw_)},
                                              {"centers", centers},
                                              {"remembered_centers", remembered},
                                              {"records", records}})
                        .toJson();
        }
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            throw std::runtime_error(trText("无法安全保存文件，原文件未被替换", "Cannot save the file safely; the old file was kept"));
        if (legacy) return;
        // Only restore proof flags for unchanged workspaces saved by this installation.
        auto known = preferences_.value("Workspace/VerifiedFiles").toStringList();
        const auto digest = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        known.removeAll(digest);
        known.prepend(digest);
        preferences_.setValue("Workspace/VerifiedFiles", known.mid(0, 128));
        if (!recovery) dirty_ = false;
    }
    // Maneuver files also come from the original program and from Notepad:
    // UTF-8 or UTF-16 with a byte order mark, plain UTF-8, or the system code page.
    static QString decodeText(const QByteArray &bytes) {
        QStringDecoder decoder(QStringConverter::encodingForData(bytes).value_or(QStringConverter::Utf8));
        const QString text = decoder(bytes);
        return decoder.hasError() ? QString::fromLocal8Bit(bytes) : text;
    }
    void loadPath(const QString &path, bool append = false) {
        if (loading_)
            throw std::runtime_error(trText("正在加载文件", "A file is being loaded"));
        const bool resume = replayTimer_.isActive();
        replayTimer_.stop();
        loading_ = true;
        cancelLoad_ = false;
        auto resetLoading = qScopeGuard([this, resume] {
            loading_ = false;
            if (resume && replay_) replayTimer_.start();
            pumpSearches();
            updateStatusHint();
        });
        int checked = 0;
        const auto pollLoad = [this, &checked] {
            if (++checked % 64 == 0)
                QApplication::processEvents();
            if (cancelLoad_)
                throw std::runtime_error(trText("已取消加载；原窗口内容保留。", "Loading cancelled; the main window is unchanged."));
        };
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            throw std::runtime_error(trText("无法打开文件", "Cannot open the file"));
        const auto bytes = file.readAll();
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(bytes, &error);
        if (bytes.trimmed().startsWith('{') && !document.isObject())
            throw std::invalid_argument(trText("工作区 JSON 无效，原内容已保留", "Invalid workspace JSON; nothing was changed"));
        struct Entry {
            PatternState p;
            QString name;
            bool generate = true, formula = false;
            CubePart part = CubePart::All;
            std::optional<ResultData> result;
        };
        std::vector<Entry> pending;
        std::optional<std::string> savedEditor;
        auto fileMetric = metric_;
        auto savedCenters = centers_;
        auto savedRemembered = rememberedCenters_;
        if (error.error == QJsonParseError::NoError && document.isObject()) {
            const auto object = document.object();
            if (object.value("format") != "CubeExplorerModern")
                throw std::invalid_argument(trText("不是 Cube Explorer 工作区", "Not a Cube Explorer workspace"));
            const int version = object.value("version").toInt(-1);
            if (version < 1 || version > 5 || !object["records"].isArray())
                throw std::invalid_argument(trText("工作区版本不受支持或记录格式无效", "Unsupported workspace version or invalid records"));
            const auto metricName = object.value("metric").toString("f");
            bool knownMetric = false;
            for (const auto m : {TurnMetric::Face, TurnMetric::FaceSlice, TurnMetric::Quarter, TurnMetric::QuarterSlice})
                if (metricName == qstr(metric_suffix(m))) {
                    fileMetric = m;
                    knownMetric = true;
                }
            if (!knownMetric)
                throw std::invalid_argument(trText("工作区计步方式无效", "Invalid turn metric in the workspace"));
            const bool trusted = preferences_.value("Workspace/VerifiedFiles").toStringList().contains(
                QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()));
            const auto editor = object.value("editor").toString().toStdString();
            if (editor.size() != 54 || editor.find_first_not_of("URFDLBurfdlb?@.012345") != std::string::npos)
                throw std::invalid_argument(trText("工作区编辑贴纸无效", "Invalid editor facelets in the workspace"));
            savedEditor = editor;
            const auto centers = object.value("centers").toArray();
            if (centers.size() != 6)
                throw std::invalid_argument(trText("工作区中心数组无效", "Invalid center array in the workspace"));
            for (int i = 0; i < 6; ++i) {
                if (!centers[i].isDouble() || centers[i].toDouble() != centers[i].toInt() ||
                    centers[i].toInt() < -1 || centers[i].toInt() > 3)
                    throw std::invalid_argument(trText("工作区中心朝向无效", "Invalid center orientation in the workspace"));
                savedCenters[i] = static_cast<std::int8_t>(centers[i].toInt());
                savedRemembered[i] = static_cast<std::int8_t>(std::max(0, centers[i].toInt()));
            }
            if (object.contains("remembered_centers")) {
                const auto remembered = object.value("remembered_centers").toArray();
                if (remembered.size() != 6)
                    throw std::invalid_argument(trText("工作区保存的中心数组无效", "Invalid remembered center array in the workspace"));
                for (int i = 0; i < 6; ++i) {
                    if (!remembered[i].isDouble() || remembered[i].toDouble() != remembered[i].toInt() ||
                        remembered[i].toInt() < -1 || remembered[i].toInt() > 3)
                        throw std::invalid_argument(trText("工作区保存的中心朝向无效", "Invalid remembered center orientation in the workspace"));
                    savedRemembered[i] = static_cast<std::int8_t>(remembered[i].toInt());
                }
            }
            auto centerCheck = *savedEditor;
            editor::apply_moves_raw(centerCheck, savedCenters, {});
            for (const auto value : object.value("records").toArray()) {
                pollLoad();
                const auto r = value.toObject();
                Entry e;
                e.p = readPattern(r.value("pattern").toObject());
                e.name = r.value("name").toString();
                e.generate = r.value("generate").toBool();
                e.formula = r.value("formula_mode").toBool();
                e.part = static_cast<CubePart>(std::clamp(r.value("part").toInt(0), 0, 2));
                if (!e.formula && !ordinaryPattern(e.p))
                    throw std::invalid_argument(trText("部分图案必须使用公式模式", "Partial patterns must use formula mode"));
                if (r.contains("moves")) {
                    ResultData d;
                    d.target = e.p;
                    if (!r["moves"].isString() || !r["turns"].isDouble() || !r["rotations"].isDouble())
                        throw std::invalid_argument(trText("工作区公式或计步缺失", "Maneuver or length missing in the workspace"));
                    d.moves = parse_moves(r.value("moves").toString().toStdString());
                    d.turns = r.value("turns").toInt(-1);
                    d.rotations = r.value("rotations").toInt(-1);
                    d.formula = e.formula;
                    d.generate = e.generate;
                    d.optimalityProven = trusted && r.value("optimality_proven").toBool(false);
                    d.start = readPattern(r.value("start").toObject());
                    d.terminal = readPattern(r.value("terminal").toObject());
                    if (d.formula) {
                        d.search = r["search"].toObject();
                        d.residualU = r["residual_u"].toInt(-1);
                        d.mcc = r["mcc"].toDouble(-1);
                        validateWorkspaceFormula(d, version < 4);
                    }
                    if ((d.formula ? turn_count(d.moves) : metric_length(d.moves, fileMetric)) != d.turns ||
                        rotation_count(d.moves) != d.rotations ||
                        apply_pattern(d.start, d.moves) != d.terminal)
                        throw std::invalid_argument(trText("文件中的公式、终态或计步不一致", "Maneuver, final state and length in the file disagree"));
                    if (!d.formula) {
                        auto input = completeCube(e.p);
                        auto solveMoves = e.generate ? cube::inverse(d.moves) : d.moves;
                        auto end = cube::apply(input, solveMoves);
                        if (!is_solved(end, centersOriented(e.p)) || !verify_sequence(input, solveMoves, end))
                            throw std::invalid_argument(trText("文件中的普通公式不能精确复原目标", "A maneuver in the file does not solve its cube"));
                    }
                    e.result = d;
                }
                pending.push_back(std::move(e));
            }
        } else {
            for (auto line : decodeText(bytes).split('\n')) {
                pollLoad();
                const auto comment = line.indexOf("//");
                QString name;
                if (comment >= 0) {
                    name = line.mid(comment + 2).trimmed();
                    line = line.left(comment);
                }
                // The solution of a solved cube is only its length, "(0f)".
                static const QRegularExpression lengthTag("\\([0-9]+(?:sq|[fqs])?\\*?\\)");
                const bool maneuver = line.contains(lengthTag);
                line.remove(lengthTag);
                line = line.trimmed();
                if (line.isEmpty() && !maneuver)
                    continue;
                Entry e;
                e.name = name.left(30);
                if (auto raw = editor::parse_legacy_facelets(line.toStdString())) {
                    e.p = parse_pattern_facelets(*raw);
                    e.formula = !ordinaryPattern(e.p);
                    pending.push_back(std::move(e));
                    continue;
                }
                auto moves = editor::parse_legacy_moves(line.toStdString());
                CubeState start;
                const auto target = cube::apply(start, moves);
                e.p = pattern_from_cube(target);
                ResultData d;
                d.target = e.p;
                d.start = pattern_from_cube(start);
                d.terminal = e.p;
                d.moves = moves;
                d.turns = metric_length(moves, metric_);
                d.rotations = rotation_count(moves);
                d.formula = false;
                d.generate = true;
                e.result = d;
                pending.push_back(std::move(e));
            }
        }
        if (!append) {
            stopReplay();
            autoRun_ = false;
            autorunTimer_.stop();
            removeRows([](ResultRow *) { return true; });
        }
        if (rows_.empty())
            setMetric(fileMetric);
        else if (fileMetric != metric_)
            // Appended to cubes counted differently: recount, drop the proofs.
            for (auto &e : pending)
                if (e.result && !e.formula) {
                    e.result->turns = metric_length(e.result->moves, metric_);
                    e.result->optimalityProven = false;
                }
        const auto isoKey = [this](const PatternState &p) {
            return isomorphism_key(completeCube(p), centersOriented(p), isoIncludeInverse_);
        };
        std::set<std::array<std::uint8_t, 46>> seenIso;
        if (skipIsoOnLoad_) {
            for (auto *existing : rows_)
                if (!existing->isFormula() && ordinaryPattern(existing->input()))
                    seenIso.insert(isoKey(existing->input()));
        }
        bool addedAny = false;
        for (auto &e : pending) {
            if (skipIsoOnLoad_ && !e.formula && ordinaryPattern(e.p)) {
                if (!seenIso.insert(isoKey(e.p)).second)
                    continue;
            }
            // Laying out an empty list first is much faster than a full one afterwards.
            if (!addedAny)
                showLeft();
            auto *row = new ResultRow(e.p, e.generate, e.formula);
            attachRow(row);
            row->setPatternName(e.name);
            row->setPart(e.part);
            if (e.result)
                row->restoreResult(*e.result);
            addedAny = true;
        }
        if (savedEditor && !append) {
            undoStack_.clear();
            redoStack_.clear();
            raw_ = *savedEditor;
            centers_ = savedCenters;
            rememberedCenters_ = savedRemembered;
            refresh();
        }
        if (!append) dirty_ = false;
    }
    // The UI harness calls the same handlers and real buttons as interactive use.
    const std::string &rawFacelets() const {
        return raw_;
    }
    const std::array<std::int8_t, 6> &centerOrientations() const {
        return centers_;
    }
    char brush() const {
        return brush_;
    }
    bool leftVisible() const {
        return !left_->isHidden();
    }
    void collapseResults() {
        hideLeft();
    }
    bool dark() const {
        return dark_;
    }
    void setDark(bool value) {
        changeAppearance(value);
    }
    bool english() const {
        return english_;
    }
    void setEnglish(bool value) {
        setLanguage(value);
    }
    void setAutoFix(bool value) {
        editorView_->setAutoFix(value);
    }
    void setView(int index) {
        currentView_ = std::clamp(index, 0, 2);
        editorView_->setView(currentView_);
        viewActions_.at(currentView_)->setChecked(true);
        preferences_.setValue("Appearance/View", currentView_);
        const double yaw = editorView_->canvas()->yaw();
        const double pitch = editorView_->canvas()->pitch();
        for (auto *row : rows_) {
            row->setViewMode(currentView_);
            row->setCamera(yaw, pitch, 1.0);
        }
    }
    int currentView() const {
        return currentView_;
    }
    QString helpFilePath() const {
        const QString rel = english_ ? "/help/index.en.html" : "/help/index.html";
        const QString installed = baseDirectory() + rel;
        if (QFileInfo::exists(installed))
            return installed;
        const QString source = QString::fromUtf8(CUBE_PROJECT_ROOT) + rel;
        if (QFileInfo::exists(source))
            return source;
        const QString fallback = baseDirectory() + "/help/index.html";
        return QFileInfo::exists(fallback) ? fallback : QString::fromUtf8(CUBE_PROJECT_ROOT) + "/help/index.html";
    }
    QKeySequence shortcutFor(const QString &id) const {
        for (const auto &binding : shortcuts_)
            if (binding.id == id)
                return binding.currentKey;
        return {};
    }
    void setShortcutFor(const QString &id, const QKeySequence &seq) {
        for (auto &binding : shortcuts_)
            if (binding.id == id) {
                applyShortcutKey(binding, seq, true);
                retranslateUi();
                return;
            }
    }
    const std::vector<ResultRow *> &rows() const {
        return rows_;
    }
    CubeCanvas *canvas() const {
        return editorView_->canvas();
    }
};
