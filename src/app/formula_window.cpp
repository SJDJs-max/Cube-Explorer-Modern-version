#include "formula_window.hpp"
#include "formula_settings.hpp"
#include "ui_i18n.hpp"
#include "ui_icons.hpp"
#include <QClipboard>
#include <QMenu>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextBlock>
#include <QToolTip>
#include <algorithm>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <numeric>

namespace {
struct FormulaDelivery {
    std::mutex mutex;
    std::condition_variable_any ready;
    bool delivered = false;
    std::exception_ptr error;
};

QString moveTokenLabel(int symbolIndex, int powerIndex) {
    QString text(move_names[symbolIndex]);
    if (powerIndex == 1)
        text += '2';
    else if (powerIndex == 2)
        text += '\'';
    return text;
}
} // namespace

QSpinBox *FormulaWindow::spin(QFormLayout *form, QLabel *&labelOut, const QString &label, int low, int high,
                              int value) {
    auto *box = new QSpinBox;
    box->setRange(low, high);
    box->setValue(value);
    box->setMinimumWidth(75);
    box->setMaximumWidth(130);
    labelOut = new QLabel(label);
    form->addRow(labelOut, box);
    settings_.push_back(box);
    return box;
}

FormulaWindow::FormulaWindow(PatternState input, bool generate, std::function<void(ResultData)> sink,
                             QWidget *parent)
    : QDialog(parent), input_(std::move(input)), generate_(generate), sink_(std::move(sink)) {
    for (auto &row : movePowerEnabled_)
        row.fill(true);
    maxSymbolUses_.fill(-1);

    setObjectName("formulaWindow");
    setAttribute(Qt::WA_DeleteOnClose, false);
    setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                   Qt::WindowMinimizeButtonHint | Qt::WindowMaximizeButtonHint | Qt::WindowCloseButtonHint);
    setWindowModality(Qt::NonModal);
    resize(550, 670);
    setMinimumSize(qRound(610 * .75), qRound(740 * .75));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(10, 10, 10, 10);
    outer->setSpacing(8);

    output_ = new QPlainTextEdit;
    output_->setObjectName("formulaOutput");
    output_->setReadOnly(true);
    output_->setLineWrapMode(QPlainTextEdit::NoWrap);
    output_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(output_, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        std::unique_ptr<QMenu> menu(output_->createStandardContextMenu());
        auto *copyAll = new QAction(trUi("复制全部公式（%1 条）", "Copy All Formulas (%1)").arg(results_.size()), menu.get());
        copyAll->setObjectName("formulaCopyAll");
        copyAll->setEnabled(!results_.empty());
        connect(copyAll, &QAction::triggered, this, [this] { copyAllFormulas(); });
        const auto existing = menu->actions();
        QAction *before = existing.isEmpty() ? nullptr : existing.front();
        // Actions for the single result line under the cursor, if any.
        if (const int index = resultIndexAt(pos); index >= 0) {
            const auto formula = formatDisplayMoves(results_[static_cast<std::size_t>(index)].moves, true);
            auto *copyOne = new QAction(trUi("复制此公式", "Copy This Formula"), menu.get());
            copyOne->setObjectName("formulaCopyOne");
            connect(copyOne, &QAction::triggered, this, [this, formula] {
                if (auto *cb = QGuiApplication::clipboard())
                    cb->setText(formula);
                const auto msg = UiText("✓ 已复制到剪贴板", "✓ Copied to clipboard");
                showCopyToast(msg.text());
                setStatus(formula.isEmpty() ? msg : msg + UiText("：", ": ") + formula);
            });
            auto *addOne = new QAction(trUi("仅添加此条到主窗口", "Add Only This to Main Window"), menu.get());
            addOne->setObjectName("formulaAddOne");
            addOne->setEnabled(static_cast<bool>(sink_));
            connect(addOne, &QAction::triggered, this, [this, index] { addSingleResult(index); });
            menu->insertAction(before, copyOne);
            menu->insertAction(before, addOne);
        }
        menu->insertAction(before, copyAll);
        menu->insertSeparator(before);
        for (auto *act : existing) {
            const QString t = act->text();
            if (t.contains("复制") || t.contains("Copy")) {
                connect(act, &QAction::triggered, this, [this] {
                    const auto msg = UiText("✓ 已复制到剪贴板", "✓ Copied to clipboard");
                    showCopyToast(msg.text());
                    setStatus(msg);
                });
            }
        }
        menu->exec(output_->mapToGlobal(pos));
    });
    output_->viewport()->installEventFilter(this);
    output_->viewport()->setMouseTracking(true);
    QFont font;
    font.setFamilies({"Consolas", "Microsoft YaHei UI", "Microsoft YaHei"});
    font.setPixelSize(15);
    output_->setFont(font);
    outer->addWidget(output_, 1);

    auto *bottom = new QHBoxLayout;
    bottom->setContentsMargins(0, 0, 0, 0);
    bottom->setSpacing(12);
    auto *moveColumn = new QVBoxLayout;
    moveColumn->setSpacing(6);
    moveGroup_ = new QGroupBox;
    auto *grid = new QGridLayout(moveGroup_);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(6);
    for (int i = 0; i < 18; ++i) {
        auto *box = new QCheckBox(QString(move_names[i]));
        box->setObjectName("formulaMove_" + QString(move_names[i]));
        box->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(box, &QWidget::customContextMenuRequested, this, [this, i, box](const QPoint &pos) {
            if (!busy_)
                showMoveContextMenu(i, box->mapToGlobal(pos));
        });
        // Optional groups start with an empty subset. Switching a master does
        // not silently add moves that the user has not selected.
        box->setChecked(i < 6);
        moveBoxes_[i] = box;
        const int row = i < 12 ? i / 6 : i < 15 ? 2 : 3;
        const int column = i < 12 ? i % 6 : i < 15 ? i - 12 : i - 15;
        grid->addWidget(box, row, column);
        settings_.push_back(box);
    }
    moveColumn->addWidget(moveGroup_);
    auto *masters = new QVBoxLayout;
    masters->setSpacing(6);
    for (int i = 0; i < 3; ++i) {
        categoryBoxes_[i] = new QCheckBox;
        categoryBoxes_[i]->setObjectName(QString("formulaCategory_%1").arg(i));
        settings_.push_back(categoryBoxes_[i]);
        masters->addWidget(categoryBoxes_[i]);
        connect(categoryBoxes_[i], &QCheckBox::toggled, this, [this] { refreshControls(); });
    }
    moveColumn->addLayout(masters);
    bottom->addLayout(moveColumn, 1);
    auto *buttons = new QVBoxLayout;
    buttons->setSpacing(10);
    start_ = new QPushButton;
    clear_ = new QPushButton;
    add_ = new QPushButton;
    start_->setObjectName("formulaStart");
    clear_->setObjectName("formulaClear");
    add_->setObjectName("formulaAdd");
    for (auto *button : {start_, clear_, add_}) {
        button->setFixedWidth(240);
        button->setFixedHeight(50);
        button->setAutoDefault(false);
        buttons->addWidget(button, 1);
    }
    bottom->addLayout(buttons);
    outer->addLayout(bottom);

    fold_ = new QToolButton;
    fold_->setObjectName("formulaSettingsToggle");
    fold_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    fold_->setArrowType(Qt::RightArrow);
    fold_->setCheckable(true);

    // Compact display sort selector sits on the foldRow line — zero vertical height taken from output_.
    mccSortLabel_ = new QLabel;
    mccSort_ = new QComboBox;
    mccSort_->setObjectName("formulaMccSort");
    mccSort_->addItems({"", "", ""});
    mccSort_->setCurrentIndex(0);
    mccSort_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    connect(mccSort_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
        if (!results_.empty())
            rebuildOutput();
    });

    auto *foldRow = new QHBoxLayout;
    foldRow->setContentsMargins(0, 0, 0, 0);
    foldRow->setSpacing(6);
    foldRow->addWidget(fold_, 0, Qt::AlignLeft);
    // Always-visible one-line search status (depth, nodes, time, results).
    statusLabel_ = new QLabel;
    statusLabel_->setObjectName("formulaStatus");
    statusLabel_->setMinimumWidth(40);
    statusLabel_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    statusLabel_->setTextInteractionFlags(Qt::NoTextInteraction);
    foldRow->addWidget(statusLabel_, 1);
    foldRow->addWidget(mccSortLabel_);
    foldRow->addWidget(mccSort_);
    outer->addLayout(foldRow);

    auto *advanced = new QWidget;
    advanced->setObjectName("formulaAdvancedSettings");
    auto *advancedLayout = new QVBoxLayout(advanced);
    advancedLayout->setContentsMargins(0, 2, 0, 0);
    advancedLayout->setSpacing(6);
    auto *powers = new QHBoxLayout;
    powersLabel_ = new QLabel;
    powers->addWidget(powersLabel_);
    for (int i = 0; i < 3; ++i) {
        powerBoxes_[i] = new QCheckBox;
        powerBoxes_[i]->setChecked(true);
        powerBoxes_[i]->setObjectName(QString("formulaPower_%1").arg(i + 1));
        powers->addWidget(powerBoxes_[i]);
        settings_.push_back(powerBoxes_[i]);
    }
    powers->addSpacing(10);
    fineMovesBtn_ = new QPushButton;
    fineMovesBtn_->setObjectName("formulaFineMoves");
    fineMovesBtn_->setAutoDefault(false);
    connect(fineMovesBtn_, &QPushButton::clicked, this, &FormulaWindow::showFineMovesDialog);
    powers->addWidget(fineMovesBtn_);
    powers->addStretch();
    settings_.push_back(fineMovesBtn_);
    advancedLayout->addLayout(powers);

    auto *columns = new QHBoxLayout;
    auto *left = new QFormLayout;
    auto *right = new QFormLayout;
    left->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    right->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    minimum_ = spin(left, minLabel_, "", 0, std::numeric_limits<int>::max(), 0);
    maximum_ = spin(left, maxLabel_, "", -1, std::numeric_limits<int>::max(), -1);
    resultLimit_ = spin(left, resLabel_, "", 0, std::numeric_limits<int>::max(), 0);
    maxRotations_ = spin(left, maxRotLabel_, "", -1, 20, -1);
    timeLimit_ = spin(right, timeLabel_, "", 0, std::numeric_limits<int>::max(), 0);
    minimum_->setObjectName("formulaMinimum");
    maximum_->setObjectName("formulaMaximum");
    resultLimit_->setObjectName("formulaResultLimit");
    maxRotations_->setObjectName("formulaMaxRotations");
    timeLimit_->setObjectName("formulaTimeLimit");
    nodes_ = new QDoubleSpinBox;
    nodes_->setDecimals(0);
    nodes_->setRange(0, 1000000000000.0);
    nodes_->setSingleStep(1000000);
    nodes_->setValue(0);
    nodesLabel_ = new QLabel;
    right->addRow(nodesLabel_, nodes_);
    settings_.push_back(nodes_);
    heuristic_ = new QComboBox;
    heuristic_->setObjectName("formulaHeuristic");
    heuristic_->addItems({"", "", ""});
    heuristic_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    heurLabel_ = new QLabel;
    right->addRow(heurLabel_, heuristic_);
    settings_.push_back(heuristic_);
    mccParamsLabel_ = new QLabel;
    mccParamsBtn_ = new QPushButton;
    mccParamsBtn_->setObjectName("formulaMccParams");
    mccParamsBtn_->setAutoDefault(false);
    connect(mccParamsBtn_, &QPushButton::clicked, this, &FormulaWindow::showMccParamsDialog);
    right->addRow(mccParamsLabel_, mccParamsBtn_);
    columns->addLayout(left, 1);
    columns->addSpacing(14);
    columns->addLayout(right, 1);
    advancedLayout->addLayout(columns);

    auto *rules = new QGridLayout;
    modU_ = new QCheckBox;
    symmetry_ = new QCheckBox;
    dedup_ = new QCheckBox;
    triples_ = new QCheckBox;
    memoize_ = new QCheckBox;
    rotationQuotient_ = new QCheckBox;
    const std::array<QCheckBox *, 6> checks = {modU_,    symmetry_, dedup_,
                                               triples_, memoize_,  rotationQuotient_};
    for (int i = 0; i < 6; ++i) {
        checks[i]->setChecked(true);
        rules->addWidget(checks[i], i / 2, i % 2);
        settings_.push_back(checks[i]);
    }
    advancedLayout->addLayout(rules);

    auto *preRotRow = new QHBoxLayout;
    preRotRow->setContentsMargins(0, 2, 0, 0);
    preRotRow->setSpacing(6);
    preRotLabel_ = new QLabel;
    preRotation_ = new QComboBox;
    preRotation_->setObjectName("formulaPreRotation");
    preRotation_->addItems({"", "", ""});
    preRotation_->setCurrentIndex(0);
    preRotation_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    preRotRow->addWidget(preRotLabel_);
    preRotRow->addWidget(preRotation_);
    preRotRow->addStretch();
    settings_.push_back(preRotation_);
    advancedLayout->addLayout(preRotRow);
    advanced->hide();
    outer->addWidget(advanced);
    connect(fold_, &QToolButton::toggled, this, [this, advanced](bool expanded) {
        fold_->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
        advanced->setVisible(expanded);
    });

    connect(start_, &QPushButton::clicked, this, [this] {
        if (busy_)
            stopSearch();
        else
            startSearch();
    });
    connect(clear_, &QPushButton::clicked, this, &FormulaWindow::clearResults);
    connect(add_, &QPushButton::clicked, this, &FormulaWindow::addResults);
    for (auto *layout : findChildren<QLayout *>()) {
        int horizontal = -1, vertical = -1;
        if (auto *g = qobject_cast<QGridLayout *>(layout)) {
            horizontal = g->horizontalSpacing();
            vertical = g->verticalSpacing();
        }
        if (auto *f = qobject_cast<QFormLayout *>(layout)) {
            horizontal = f->horizontalSpacing();
            vertical = f->verticalSpacing();
        }
        layoutMetrics_.push_back(
            {layout, layout->contentsMargins(), layout->spacing(), horizontal, vertical});
    }
    retranslateUi();
    setUiScale(std::clamp(std::min(width() / 610.0, height() / 740.0), .75, 2.0));
    refreshControls();
}

FormulaWindow::~FormulaWindow() {
    // Queued callbacks target this QObject and are discarded when it is destroyed.
    ++generation_;
    if (worker_.joinable()) {
        worker_.request_stop();
        worker_.join();
    }
}

QString FormulaWindow::startText() const {
    return start_->text();
}

void FormulaWindow::refreshControls() {
    for (auto *widget : settings_)
        widget->setEnabled(!busy_);
    for (int i = 6; i < 18; ++i) {
        const int category = i < 12 ? 1 : i < 15 ? 0 : 2;
        moveBoxes_[i]->setEnabled(!busy_ && categoryBoxes_[category]->isChecked());
    }
    if (maxRotations_)
        maxRotations_->setEnabled(!busy_ && categoryBoxes_[2]->isChecked());
    clear_->setEnabled(!busy_);
    add_->setEnabled(true); // Original BAdd stays enabled even for an empty memo.
}

void FormulaWindow::updateMoveBoxDecoration(int symbolIndex) {
    if (symbolIndex < 0 || symbolIndex >= 18 || !moveBoxes_[symbolIndex])
        return;
    const auto &powers = movePowerEnabled_[symbolIndex];
    const bool anyDisabled = !powers[0] || !powers[1] || !powers[2];
    const int limit = maxSymbolUses_[symbolIndex];
    QString text(move_names[symbolIndex]);
    if (anyDisabled || limit >= 0)
        text += '*';
    moveBoxes_[symbolIndex]->setText(text);

    QStringList allowedList, bannedList;
    for (int p = 0; p < 3; ++p) {
        const QString tok = moveTokenLabel(symbolIndex, p);
        if (powers[p])
            allowedList << tok;
        else
            bannedList << tok;
    }
    QString tip = trUi("右键可单独禁用 %1 / %2 / %3 或设置次数上限",
                       "Right-click to toggle %1 / %2 / %3 or set max uses")
                      .arg(moveTokenLabel(symbolIndex, 0), moveTokenLabel(symbolIndex, 1),
                           moveTokenLabel(symbolIndex, 2));
    if (anyDisabled) {
        tip += "\n" + trUi("允许：%1 · 已禁：%2", "Allowed: %1 · Disabled: %2")
                          .arg(allowedList.isEmpty() ? trUi("无", "None") : allowedList.join(", "),
                               bannedList.join(", "));
    }
    if (limit >= 0) {
        tip += "\n" + trUi("最多出现次数：%1", "Max uses: %1").arg(limit);
    }
    moveBoxes_[symbolIndex]->setToolTip(tip);
}

void FormulaWindow::showMoveContextMenu(int symbolIndex, const QPoint &globalPos) {
    if (symbolIndex < 0 || symbolIndex >= 18)
        return;
    QMenu menu(this);
    for (int p = 0; p < 3; ++p) {
        auto *act = menu.addAction(moveTokenLabel(symbolIndex, p));
        act->setCheckable(true);
        act->setChecked(movePowerEnabled_[symbolIndex][p]);
        connect(act, &QAction::triggered, this, [this, symbolIndex, p](bool checked) {
            setMovePowerEnabled(symbolIndex, p, checked);
        });
    }
    menu.addSeparator();
    auto *allowAll = menu.addAction(trUi("全部允许（90° / 180° / 逆90°）", "Allow All Angles"));
    connect(allowAll, &QAction::triggered, this, [this, symbolIndex] {
        for (int p = 0; p < 3; ++p)
            movePowerEnabled_[symbolIndex][p] = true;
        updateMoveBoxDecoration(symbolIndex);
    });
    auto *noDouble = menu.addAction(trUi("仅禁止 180°（%1）", "Disable 180° Only (%1)")
                                        .arg(moveTokenLabel(symbolIndex, 1)));
    connect(noDouble, &QAction::triggered, this, [this, symbolIndex] {
        movePowerEnabled_[symbolIndex] = {true, false, true};
        updateMoveBoxDecoration(symbolIndex);
    });
    menu.addSeparator();
    const int curLim = maxSymbolUses_[symbolIndex];
    auto *setLim = menu.addAction(
        curLim < 0 ? trUi("设置最大出现次数（当前：不限）…", "Set Max Uses (Unlimited)…")
                   : trUi("设置最大出现次数（当前：≤ %1）…", "Set Max Uses (≤ %1)…").arg(curLim));
    connect(setLim, &QAction::triggered, this, [this, symbolIndex] {
        bool ok = false;
        const int v = QInputDialog::getInt(
            this, trUi("单层次数上限", "Per-Layer Max Uses"),
            trUi("符号 %1 的最大出现次数（-1 表示不限，0 表示禁用）：",
                 "Max occurrences for %1 (-1 = unlimited, 0 = forbid):")
                .arg(QString(move_names[symbolIndex])),
            maxSymbolUses_[symbolIndex], -1, 30, 1, &ok);
        if (ok)
            setMaxSymbolUses(symbolIndex, v);
    });
    menu.exec(globalPos);
}

void FormulaWindow::showFineMovesDialog() {
    if (busy_)
        return;
    QDialog dlg(this);
    dlg.setWindowTitle(trUi("精细限制", "Fine Limits"));
    auto *root = new QVBoxLayout(&dlg);
    auto *hint = new QLabel(trUi("可单独勾选/取消任意具体转动（如禁 F2 / L2），或限制单个符号的最大出现次数（-1 为不限）。",
                                 "Toggle individual move powers (e.g. ban F2 / L2) or set per-symbol max uses (-1 = unlimited)."));
    hint->setWordWrap(true);
    root->addWidget(hint);

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto *content = new QWidget;
    auto *grid = new QGridLayout(content);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(4);
    grid->addWidget(new QLabel(trUi("符号", "Move")), 0, 0);
    grid->addWidget(new QLabel("90°"), 0, 1);
    grid->addWidget(new QLabel("180°"), 0, 2);
    grid->addWidget(new QLabel(trUi("逆90°", "90° CCW")), 0, 3);
    grid->addWidget(new QLabel(trUi("次数上限", "Max Uses")), 0, 4);

    std::array<std::array<QCheckBox *, 3>, 18> checks{};
    std::array<QSpinBox *, 18> limits{};
    const QString unlimited = trUi("不限", "Unlimited");
    for (int s = 0; s < 18; ++s) {
        auto *lbl = new QLabel(QString("<b>%1</b>").arg(QString(move_names[s])));
        grid->addWidget(lbl, s + 1, 0);
        for (int p = 0; p < 3; ++p) {
            checks[s][p] = new QCheckBox(moveTokenLabel(s, p));
            checks[s][p]->setChecked(movePowerEnabled_[s][p]);
            if (!powerBoxes_[p]->isChecked()) {
                checks[s][p]->setEnabled(false);
                checks[s][p]->setToolTip(trUi("全局“转动角度”已关闭此列", "Disabled by global Turn Angles"));
            }
            grid->addWidget(checks[s][p], s + 1, p + 1);
        }
        limits[s] = new QSpinBox;
        limits[s]->setRange(-1, 30);
        limits[s]->setFixedWidth(84);
        limits[s]->setSpecialValueText(unlimited);
        limits[s]->setValue(maxSymbolUses_[s]);
        grid->addWidget(limits[s], s + 1, 4);
    }
    scroll->setWidget(content);
    scroll->setMinimumSize(460, 380);
    root->addWidget(scroll, 1);

    auto *quickRow = new QHBoxLayout;
    auto *banAwkward2 = new QPushButton(trUi("禁 F2 / B2 / L2 / D2", "Ban F2 / B2 / L2 / D2"));
    connect(banAwkward2, &QPushButton::clicked, &dlg, [&] {
        // URFDLB indices: F=2, D=3, L=4, B=5
        for (int s : {2, 3, 4, 5})
            checks[s][1]->setChecked(false);
    });
    auto *resetAll = new QPushButton(trUi("恢复全部默认", "Reset All"));
    connect(resetAll, &QPushButton::clicked, &dlg, [&] {
        for (int s = 0; s < 18; ++s) {
            for (int p = 0; p < 3; ++p)
                checks[s][p]->setChecked(true);
            limits[s]->setValue(-1);
        }
    });
    quickRow->addWidget(banAwkward2);
    quickRow->addWidget(resetAll);
    quickRow->addStretch();
    root->addLayout(quickRow);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    root->addWidget(btns);

    if (dlg.exec() == QDialog::Accepted) {
        for (int s = 0; s < 18; ++s) {
            for (int p = 0; p < 3; ++p)
                movePowerEnabled_[s][p] = checks[s][p]->isChecked();
            maxSymbolUses_[s] = limits[s]->value();
            updateMoveBoxDecoration(s);
        }
    }
}

void FormulaWindow::showMccParamsDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle(trUi("MCC 手感评分参数", "MCC Ergonomics Parameters"));
    dlg.setFixedWidth(345);
    auto *root = new QVBoxLayout(&dlg);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(6);
    struct Field {
        QString label;
        double *target;
    };
    MccParams edit = mccParams_;
    const std::vector<Field> fields = {
        {trUi("p1 手腕转动 (wristMult)", "p1 Wrist turn (wristMult)"), &edit.wrist_mult},
        {trUi("p2 推指系数 (pushMult)", "p2 Push flick (pushMult)"), &edit.push_mult},
        {trUi("p3 无名指系数 (ringMult)", "p3 Ring finger (ringMult)"), &edit.ring_mult},
        {trUi("p4 失稳惩罚 (destabilize)", "p4 Destabilize"), &edit.destabilize},
        {trUi("p5 换手代价 (addRegrip)", "p5 Regrip penalty (addRegrip)"), &edit.add_regrip},
        {trUi("p6 180° 双拨 (double)", "p6 Double flick (double)"), &edit.double_mult},
        {trUi("p7 S/E 中层 (sesliceMult)", "p7 S/E slice (sesliceMult)"), &edit.se_slice_mult},
        {trUi("p8 手指过劳 (overWorkMult)", "p8 Finger overwork"), &edit.overwork_mult},
        {trUi("p9 动作阻挡 (moveblock)", "p9 Move block"), &edit.moveblock},
        {trUi("p10 整体转体 (rotation)", "p10 Rotation"), &edit.rotation},
    };
    std::vector<QDoubleSpinBox *> boxes;
    boxes.reserve(fields.size());
    for (const auto &f : fields) {
        auto *sb = new QDoubleSpinBox;
        sb->setRange(0.0, 20.0);
        sb->setDecimals(2);
        sb->setSingleStep(0.05);
        sb->setFixedWidth(96);
        sb->setValue(*f.target);
        form->addRow(f.label, sb);
        boxes.push_back(sb);
    }
    root->addLayout(form);

    auto *sep = new QFrame;
    sep->setFrameShape(QFrame::HLine);
    sep->setFrameShadow(QFrame::Sunken);
    root->addWidget(sep);

    auto *ignoreAufBox = new QCheckBox(trUi("去起手 U（忽略 pre-AUF）", "Ignore pre-AUF (leading U)"));
    ignoreAufBox->setObjectName("formulaMccIgnoreAuf");
    ignoreAufBox->setChecked(mccIgnoreAuf_);
    root->addWidget(ignoreAufBox);

    auto *aufHint = new QLabel(trUi("仅在计算 MCC 时忽略开头的 U（或 d/D 后的 U），不修改公式本身与步数。",
                                    "Excludes leading U (or U after D/d) from MCC only; moves and turn count stay unchanged."));
    aufHint->setWordWrap(true);
    auto hintPal = aufHint->palette();
    hintPal.setColor(QPalette::WindowText, palette().color(QPalette::PlaceholderText));
    aufHint->setPalette(hintPal);
    aufHint->setStyleSheet("font-size: 12px;");
    root->addWidget(aufHint);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel |
                                      QDialogButtonBox::RestoreDefaults);
    connect(btns->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, &dlg, [&] {
        const MccParams def{};
        const std::array<double, 10> vals = {def.wrist_mult,    def.push_mult,   def.ring_mult,
                                             def.destabilize,   def.add_regrip,  def.double_mult,
                                             def.se_slice_mult, def.overwork_mult, def.moveblock,
                                             def.rotation};
        for (std::size_t i = 0; i < boxes.size(); ++i)
            boxes[i]->setValue(vals[i]);
        ignoreAufBox->setChecked(true);
    });
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    root->addWidget(btns);

    if (dlg.exec() == QDialog::Accepted) {
        for (std::size_t i = 0; i < fields.size(); ++i)
            *fields[i].target = boxes[i]->value();
        const bool nextIgnoreAuf = ignoreAufBox->isChecked();
        if (!(mccParams_ == edit) || mccIgnoreAuf_ != nextIgnoreAuf) {
            mccParams_ = edit;
            mccIgnoreAuf_ = nextIgnoreAuf;
            recomputeAllMcc();
            if (!results_.empty())
                rebuildOutput();
        }
    }
}

void FormulaWindow::score(ResultData &r) {
    r.mcc = compute_mcc(r.moves, mccParams_, mccIgnoreAuf_);
    if (r.mcc >= 0) bestMcc_ = std::min(bestMcc_, r.mcc);
}

void FormulaWindow::recomputeAllMcc() {
    bestMcc_ = std::numeric_limits<double>::infinity();
    for (auto &r : results_) score(r);
    updateStatusLine();
}

std::vector<std::size_t> FormulaWindow::displayOrder() const {
    std::vector<std::size_t> order(results_.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    const int mode = mccSort_ ? mccSort_->currentIndex() : 0;
    if (mode == 1) {
        // Moves ascending -> MCC ascending -> original arrival index
        std::stable_sort(order.begin(), order.end(), [this](std::size_t a, std::size_t b) {
            if (results_[a].turns != results_[b].turns)
                return results_[a].turns < results_[b].turns;
            const double ma = results_[a].mcc >= 0.0 ? results_[a].mcc : 1e9;
            const double mb = results_[b].mcc >= 0.0 ? results_[b].mcc : 1e9;
            if (ma != mb)
                return ma < mb;
            return a < b;
        });
    } else if (mode == 2) {
        // MCC ascending -> Moves ascending -> original arrival index
        std::stable_sort(order.begin(), order.end(), [this](std::size_t a, std::size_t b) {
            const double ma = results_[a].mcc >= 0.0 ? results_[a].mcc : 1e9;
            const double mb = results_[b].mcc >= 0.0 ? results_[b].mcc : 1e9;
            if (ma != mb)
                return ma < mb;
            if (results_[a].turns != results_[b].turns)
                return results_[a].turns < results_[b].turns;
            return a < b;
        });
    }
    return order;
}

QString FormulaWindow::formatResultLine(const ResultData &data) const {
    const auto moves = formatDisplayMoves(data.moves, true);
    QString line = QString("%1%2(%3f%4)")
                       .arg(moves)
                       .arg(moves.isEmpty() ? "" : " ")
                       .arg(data.turns)
                       .arg(data.optimalityProven ? "*" : "");
    if (data.mcc >= 0.0)
        line += QString("  [MCC %1]").arg(data.mcc, 0, 'f', 1);
    return line;
}

void FormulaWindow::rebuildOutput() {
    auto *vbar = output_->verticalScrollBar();
    auto *hbar = output_->horizontalScrollBar();
    const int prevV = vbar ? vbar->value() : 0;
    const int prevH = hbar ? hbar->value() : 0;
    const bool wasAtBottom = vbar && vbar->maximum() > 0 && prevV >= vbar->maximum() - 4;

    QStringList lines;
    if (!preambleText_.isEmpty())
        lines << preambleText_.text() << "";
    const auto order = displayOrder();
    const int mode = mccSort_ ? mccSort_->currentIndex() : 0;
    const bool capDuringSearch = busy_ && mode != 0 && order.size() > 1000;
    const std::size_t limit = capDuringSearch ? 1000 : order.size();
    int lastDepth = -1;
    for (std::size_t k = 0; k < limit; ++k) {
        const auto &r = results_[order[k]];
        if (mode == 1 && r.turns != lastDepth) {
            if (lastDepth >= 0)
                lines << "";
            lines << trUi("—— 深度 %1（按 MCC 排序）——", "—— Depth %1 (by MCC) ——").arg(r.turns);
            lastDepth = r.turns;
        }
        lines << formatResultLine(r);
    }
    if (capDuringSearch) {
        lines << ""
              << trUi("… 实时显示排序前 1000 条（共 %1 条），停止或完成后显示全部 …",
                      "… Showing top 1000 of %1 sorted results while searching …")
                     .arg(order.size());
    }
    if (!epilogueText_.isEmpty())
        lines << "" << epilogueText_.text();
    hoveredBlock_ = -1;
    output_->setExtraSelections({});
    output_->setPlainText(lines.join('\n'));
    std::size_t k = 0;
    for (auto block = output_->document()->begin(); block.isValid() && k < limit; block = block.next())
        if (isResultLine(block.text())) block.setUserState(int(order[k++]));
    if (vbar)
        vbar->setValue((mode == 0 && wasAtBottom) ? vbar->maximum() : std::min(prevV, vbar->maximum()));
    if (hbar)
        hbar->setValue(std::min(prevH, hbar->maximum()));
}

void FormulaWindow::showCopyToast(const QString &text) {
    if (!output_)
        return;
    if (!copyToast_) {
        copyToast_ = new QLabel(output_);
        copyToast_->setObjectName("formulaCopyToast");
        copyToast_->setAlignment(Qt::AlignCenter);
        copyToast_->setAttribute(Qt::WA_TransparentForMouseEvents);
        copyToast_->hide();
    }
    if (!copyToastTimer_) {
        copyToastTimer_ = new QTimer(this);
        copyToastTimer_->setSingleShot(true);
        connect(copyToastTimer_, &QTimer::timeout, this, [this] {
            if (copyToast_)
                copyToast_->hide();
        });
    }
    const auto px = [this](int value) { return qRound(value * uiScale_); };
    const bool dark = qApp && qApp->property("cubeDarkMode").toBool();
    copyToast_->setStyleSheet(
        QString("QLabel#formulaCopyToast { background: %1; color: %2; border: 1px solid %3; "
                "border-radius: %4px; padding: %5px %6px; font-size: %7px; font-weight: 500; }")
            .arg(dark ? "rgba(24, 36, 51, 242)" : "rgba(27, 40, 56, 238)")
            .arg("#f8fafc")
            .arg(dark ? "#47607a" : "#3a5068")
            .arg(px(7))
            .arg(px(7))
            .arg(px(16))
            .arg(px(13)));
    copyToast_->setText(text);
    copyToast_->adjustSize();
    const int x = std::max(px(8), (output_->width() - copyToast_->width()) / 2);
    const int y = std::max(px(8), (output_->height() - copyToast_->height()) / 2);
    copyToast_->move(x, y);
    copyToast_->raise();
    copyToast_->show();
    copyToastTimer_->start(1250);
}

void FormulaWindow::updateButtonIcons() {
    const int iconPx = qRound(16 * uiScale_);
    const QColor ink = palette().color(QPalette::ButtonText);
    const QColor startInk = busy_ ? QColor("#ffffff") : palette().color(QPalette::Link);
    start_->setIcon(uiIcon(busy_ ? UiIcon::Stop : UiIcon::Play, startInk, iconPx));
    clear_->setIcon(uiIcon(UiIcon::Clear, ink, iconPx));
    add_->setIcon(uiIcon(UiIcon::AddToMain, ink, iconPx));
    for (auto *button : {start_, clear_, add_})
        button->setIconSize(QSize(iconPx, iconPx));
}

void FormulaWindow::refreshAppearance() {
    updateButtonIcons();
}

void FormulaWindow::setModuloU(bool enabled) {
    if (modU_)
        modU_->setChecked(enabled);
}

void FormulaWindow::setPreRotationMode(PatternPreRotation mode) {
    if (!preRotation_)
        return;
    const int idx = mode == PatternPreRotation::YOnly   ? 1
                    : mode == PatternPreRotation::All24 ? 2
                                                        : 0;
    preRotation_->setCurrentIndex(idx);
}

void FormulaWindow::setStartNote(UiText note) {
    startNote_ = std::move(note);
    retranslateUi();
}

void FormulaWindow::setPreRotateY(bool enabled) {
    setPreRotationMode(enabled ? PatternPreRotation::YOnly : PatternPreRotation::None);
}

void FormulaWindow::setMovePowerEnabled(int symbolIndex, int powerIndex, bool enabled) {
    if (symbolIndex < 0 || symbolIndex >= 18 || powerIndex < 0 || powerIndex >= 3)
        return;
    movePowerEnabled_[symbolIndex][powerIndex] = enabled;
    updateMoveBoxDecoration(symbolIndex);
}

void FormulaWindow::setMaxSymbolUses(int symbolIndex, int limit) {
    if (symbolIndex < 0 || symbolIndex >= 18)
        return;
    maxSymbolUses_[symbolIndex] = std::max(-1, limit);
    updateMoveBoxDecoration(symbolIndex);
}

void FormulaWindow::setMaxRotations(int limit) {
    if (maxRotations_)
        maxRotations_->setValue(std::clamp(limit, -1, 20));
}

void FormulaWindow::setMccSortMode(int mode) {
    if (mccSort_)
        mccSort_->setCurrentIndex(std::clamp(mode, 0, 2));
}

void FormulaWindow::retranslateUi() {
    setWindowTitle(generate_ ? trUi("公式窗口 · 生成当前情况", "Formula Window · Generate")
                             : trUi("公式窗口 · 求解当前情况", "Formula Window · Solve"));
    output_->setPlaceholderText(
        trUi("尚未开始搜索。选择允许使用的转动，然后点击“开始搜索”（双击结果行可快速复制公式）。",
             "Ready to search. Select allowed moves and click \"Start Search\" (double-click a result line to copy).") +
        (startNote_.isEmpty() ? QString{} : "\n\n" + startNote_.text()));
    moveGroup_->setTitle(trUi("允许使用的转动", "Allowed Moves"));
    moveGroup_->setToolTip(trUi("右键单个转动可禁用单角度（如禁 F2）或设置出现次数上限",
                                "Right-click any move to disable specific angles (e.g. F2) or set max uses"));
    for (int i = 0; i < 18; ++i)
        updateMoveBoxDecoration(i);
    categoryBoxes_[0]->setText(trUi("允许中层转动", "Allow Slice Moves"));
    categoryBoxes_[1]->setText(trUi("允许双层转动", "Allow Wide Moves"));
    categoryBoxes_[2]->setText(trUi("允许整体旋转", "Allow Rotations"));
    start_->setText(stopping_ ? trUi("停止中…", "Stopping…")
                    : busy_   ? trUi("停止搜索", "Stop Search")
                              : trUi("开始搜索", "Start Search"));
    clear_->setText(trUi("清空窗口", "Clear Window"));
    add_->setText(trUi("将解添加到主窗口", "Add to Main Window"));
    add_->setToolTip({});
    fold_->setText(trUi("高级设置", "Advanced Settings"));
    if (mccSortLabel_)
        mccSortLabel_->setText(trUi("显示顺序", "Sort Order"));
    mccSort_->setItemText(0, trUi("默认", "Default"));
    mccSort_->setItemText(1, "HTM");
    mccSort_->setItemText(2, "MCC");
    mccSort_->setToolTip(trUi("不改变搜索算法，按选定口径对当前结果实时无损重排（默认 / HTM 步数优先 / MCC 手感优先）。",
                              "Losslessly re-sorts current results (Default / HTM move count / MCC ergonomics)."));
    if (mccParamsLabel_)
        mccParamsLabel_->setText(trUi("MCC 设置", "MCC Setup"));
    mccParamsBtn_->setText(trUi("参数设置", "Configure"));
    mccParamsBtn_->setToolTip(trUi("调整 MCC 手感参数与“去起手 U”开关",
                                   "Configure MCC ergonomics parameters and pre-AUF option"));
    powersLabel_->setText(trUi("转动角度", "Turn Angles"));
    powerBoxes_[0]->setText("90°");
    powerBoxes_[1]->setText("180°");
    powerBoxes_[2]->setText(trUi("逆向 90°", "90° CCW"));
    fineMovesBtn_->setText(trUi("精细限制", "Fine Limits"));
    fineMovesBtn_->setToolTip(trUi("自由禁用任意单个动作（如 F2、L2）或限制某层最多出现次数",
                                   "Individually ban specific moves (e.g. F2, L2) or set per-layer max uses"));
    minLabel_->setText(trUi("最少步数", "Min Moves"));
    maxLabel_->setText(trUi("最多步数", "Max Moves"));
    resLabel_->setText(trUi("结果上限", "Max Results"));
    maxRotLabel_->setText(trUi("最大转体", "Max Rotations"));
    timeLabel_->setText(trUi("时间 / 秒", "Time (s)"));
    nodesLabel_->setText(trUi("节点上限", "Node Limit"));
    heurLabel_->setText(trUi("剪枝", "Pruning"));
    const QString unlimited = trUi("不限", "Unlimited");
    maximum_->setSpecialValueText(unlimited);
    maximum_->setToolTip(trUi("-1 表示持续逐层搜索，直到停止；0 仅搜索零步。",
                              "-1 searches depth by depth until stopped; 0 checks 0-move only."));
    resultLimit_->setSpecialValueText(unlimited);
    maxRotations_->setSpecialValueText(unlimited);
    maxRotations_->setToolTip(trUi("仅在勾选“允许整体旋转”时生效；-1 表示不限，1 表示最多转体 1 次。",
                                   "Active only when Rotations are enabled; -1 = unlimited."));
    timeLimit_->setSpecialValueText(unlimited);
    nodes_->setSpecialValueText(unlimited);
    heuristic_->setItemText(0, trUi("标准剪枝", "Standard Pruning"));
    heuristic_->setItemText(1, trUi("强化底层剪枝", "Strong Bottom Pruning"));
    heuristic_->setItemText(2, trUi("无剪枝（研究对照）", "No Pruning (Reference)"));
    modU_->setText(trUi("模 U：仅差 U / U' / U2 即完成", "Mod-U: Allow final U / U' / U2"));
    updateModuloFaceHint();
    symmetry_->setText(trUi("U 对称时省去冗余首步", "Prune U-symmetric first moves"));
    dedup_->setText(trUi("合并可交换动作的重复公式", "Deduplicate commuting moves"));
    triples_->setText(trUi("禁止 R r R 类交替三连", "Reject R r R alternating triples"));
    memoize_->setText(trUi("缓存已证明无解的搜索分支", "Memoize dead-end branches"));
    rotationQuotient_->setText(trUi("合并免费旋转的等价状态", "Quotient free rotation states"));
    memoize_->setToolTip(trUi("只缓存完整搜索且没有合格结果的分支，不删不同的成功公式。",
                              "Caches only proven dead-end branches without dropping valid formulas."));
    rotationQuotient_->setToolTip(
        trUi("仅在核心证明动作集合适用时启用；需同时启用无解分支缓存。",
             "Enabled when move set permits; requires dead-end branch memoization."));
    if (preRotation_) {
        preRotLabel_->setText(trUi("起手预旋转", "Pre-Rotation"));
        preRotation_->setItemText(0, trUi("无预旋转（固定当前握法）", "None (Fixed initial grip)"));
        preRotation_->setItemText(
            1, trUi("水平预旋转 y/y2/y'（4 种朝向，底色在 D 面完成）",
                    "Horizontal y/y2/y' (4 orientations, finishes on D)"));
        preRotation_->setItemText(
            2, trUi("全空间预旋转 x/y/z（24 种朝向，完成后底色在 D 面）",
                    "Full 24-orientation x/y/z (24 orientations, finishes on D)"));
        const QString tip = trUi(
            "专为 Cross/XCross 求解设计：仅在起手前预转体，后续不转体，且严格保证完成后底色位于 D 底面：\n"
            "• 水平预旋转 y/y2/y'（4 种）：起手仅水平转体，适合纯外层或双层转动；\n"
            "• 全空间预旋转 x/y/z（24 种）：起手可 x/y/z 任意朝向，配合双层/中层转动（如 x' r U' r'）在完成时将底色中心刚好带回 D 底面！",
            "Designed for Cross/XCross solving: pre-rotates before the first turn only, with no mid-solve rotations, while guaranteeing the bottom center finishes on physical D:\n"
            "• Horizontal y/y2/y' (4): horizontal pre-rotation only;\n"
            "• Full x/y/z (24): any spatial pre-rotation, allowing wide/slice moves (e.g. x' r U' r') to bring the bottom center onto D upon completion.");
        preRotation_->setToolTip(tip);
        preRotLabel_->setToolTip(tip);
    }
    translateOutput();
    updateStatusLine();
    updateButtonIcons();
}

void FormulaWindow::configureState(bool busy) {
    busy_ = busy;
    refreshControls();
    start_->setText(busy ? trUi("停止搜索", "Stop Search") : trUi("开始搜索", "Start Search"));
    start_->setEnabled(true);
    start_->setProperty("running", busy);
    start_->style()->unpolish(start_);
    start_->style()->polish(start_);
    if (!busy)
        stopping_ = false;
    updateButtonIcons();
    if (onBusy)
        onBusy(busy);
}

void FormulaWindow::appendResults(std::vector<ResultData> batch) {
    const int first = resultCount();
    const bool sorted = mccSort_ && mccSort_->currentIndex() != 0;
    QStringList lines;
    for (auto &data : batch) {
        score(data);
        if (!sorted) lines << formatResultLine(data);
        results_.push_back(std::move(data));
    }
    if (!sorted) {
        output_->appendPlainText(lines.join('\n'));
        auto block = output_->document()->lastBlock();
        for (int i = resultCount() - 1; i >= first; --i, block = block.previous())
            block.setUserState(i);
    } else {
        const auto now = std::chrono::steady_clock::now();
        const auto interval = results_.size() <= 1000   ? std::chrono::milliseconds(400)
                            : results_.size() <= 5000 ? std::chrono::milliseconds(800)
                                                      : std::chrono::milliseconds(1500);
        if (first == 0 || now - lastLiveSort_ >= interval) {
            lastLiveSort_ = now;
            rebuildOutput();
        }
    }
    updateStatusLine();
    add_->setEnabled(true);
}

void FormulaWindow::clearResults() {
    if (busy_)
        return;
    results_.clear();
    log_.clear();
    bestMcc_ = std::numeric_limits<double>::infinity();
    hoveredBlock_ = -1;
    output_->setExtraSelections({});
    output_->clear();
    statusText_.clear();
    statisticsText_.clear();
    progressDepth_ = -1;
    progressSeconds_ = 0.0;
    preambleText_.clear();
    epilogueText_.clear();
    lastReport_.reset();
    output_->setToolTip({});
    updateStatusLine();
    add_->setEnabled(true);
}

void FormulaWindow::addResults() {
    if (!sink_)
        return;
    // BAddClick never clears ManInfo and copies every line on every click,
    // respecting the currently selected MCC sort order.
    for (std::size_t idx : displayOrder())
        sink_(results_[idx]);
}

void FormulaWindow::addSingleResult(int index) {
    if (!sink_ || index < 0 || index >= static_cast<int>(results_.size()))
        return;
    sink_(results_[static_cast<std::size_t>(index)]);
    showCopyToast(trUi("✓ 已添加到主窗口", "✓ Added to main window"));
}

void FormulaWindow::smokeConfigure(PatternState input, int maximum) {
    if (busy_)
        return;
    input_ = std::move(input);
    updateModuloFaceHint();
    maximum_->setValue(maximum);
    minimum_->setValue(0);
    heuristic_->setCurrentIndex(0);
}

void FormulaWindow::stopSearch() {
    if (!busy_ || stopping_.exchange(true))
        return;
    worker_.request_stop();
    start_->setText(trUi("停止中…", "Stopping…"));
    start_->setEnabled(false);
    setStatus({"正在停止搜索，等待当前任务退出…", "Stopping search, waiting for worker…"});
}

void FormulaWindow::setStatus(UiText message) {
    statusText_ = std::move(message);
    updateStatusLine();
}

namespace {
QString trimmedStatus(QString text, bool firstLineOnly) {
    if (firstLineOnly)
        text = text.section('\n', 0, 0);
    text.replace('\n', ' ');
    text = text.trimmed();
    while (text.endsWith(QChar(0x3002)) || text.endsWith('.') || text.endsWith(' '))
        text.chop(1);
    return text;
}
} // namespace

QString FormulaWindow::statusLineText() const {
    // Compact: state · N results · depth · elapsed · best MCC.
    QStringList parts;
    if (const auto state = trimmedStatus(statusText_.text(), true); !state.isEmpty())
        parts << state;
    parts << trUi("%1 条", "%1 found").arg(results_.size());
    if (progressDepth_ >= 0) {
        parts << trUi("深度 %1", "depth %1").arg(progressDepth_);
        parts << trUi("%1 秒", "%1 s").arg(progressSeconds_, 0, 'f', 1);
    }
    if (std::isfinite(bestMcc_))
        parts << trUi("最佳 MCC %1", "best MCC %1").arg(bestMcc_, 0, 'f', 1);
    return parts.join(" · ");
}

QString FormulaWindow::statusLineFullText() const {
    QString header = trimmedStatus(statusText_.text(), false);
    if (!statisticsText_.isEmpty())
        header += (header.isEmpty() ? "" : " · ") + statisticsText_.text();
    header += (header.isEmpty() ? "" : " · ") + trUi("已验证 %1 条", "%1 verified").arg(results_.size());
    if (std::isfinite(bestMcc_))
        header += trUi(" · 最佳 MCC %1", " · best MCC %1").arg(bestMcc_, 0, 'f', 1);
    return header;
}

void FormulaWindow::updateStatusLine() {
    const auto full = statusLineFullText();
    output_->setToolTip(full);
    if (statusLabel_) {
        const bool idle = statusText_.isEmpty() && statisticsText_.isEmpty() && results_.empty();
        const auto shown = idle ? QString{} : statusLineText();
        statusLabel_->setToolTip(idle ? QString{} : full);
        statusLabel_->setText(statusLabel_->fontMetrics().elidedText(shown, Qt::ElideRight,
                                                                    std::max(0, statusLabel_->width() - 4)));
    }
}

void FormulaWindow::copyAllFormulas() {
    QStringList lines;
    for (std::size_t idx : displayOrder())
        lines << qstr(format_moves(results_[idx].moves));
    if (auto *cb = QGuiApplication::clipboard())
        cb->setText(lines.join('\n'));
    const auto msg = UiText("✓ 已复制 %1 条公式", "✓ Copied %1 formula(s)").arg(lines.size());
    showCopyToast(msg.text());
    setStatus(msg);
}

void FormulaWindow::setFaceColors(const std::array<QColor, 7> &colors) {
    faceColors_ = colors;
    hasFaceColors_ = true;
    updateModuloFaceHint();
}

// Mod-U turns the face physically on top in the input holding (opposite the
// bottom color); show that center's color next to the option.
void FormulaWindow::updateModuloFaceHint() {
    if (!modU_)
        return;
    PatternRequest probe;
    probe.pattern = input_;
    const int face = static_cast<int>(modulo_face(probe));
    const QString letter(QChar::fromLatin1(face_names[face]));
    modU_->setToolTip(
        trUi("结束时允许再差一次顶层转动（U / U' / U2）。顶层指输入握法下位于顶面的中心（%1 色中心，即底色的对面），"
             "与该中心的颜色无关；换底色或转体后会自动跟随。",
             "Accept results that need one final turn of the top layer (U / U' / U2): the center on top in the "
             "input holding (the %1 color, opposite the bottom color), whatever its color is.")
            .arg(letter));
    if (!hasFaceColors_) {
        modU_->setIcon({});
        return;
    }
    const int px = qRound(13 * uiScale_);
    QPixmap swatch(px * 2, px * 2);
    swatch.setDevicePixelRatio(2);
    swatch.fill(Qt::transparent);
    {
        QPainter painter(&swatch);
        painter.setRenderHint(QPainter::Antialiasing);
        const QColor color = faceColors_[face];
        painter.setPen(QPen(color.darker(140), 1.0));
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(1, 1, px - 2, px - 2), 2.5, 2.5);
    }
    modU_->setIcon(QIcon(swatch));
    modU_->setIconSize(QSize(px, px));
}

// Rewrites the messages in the output after a change of language. Result
// lines carry their index; every other line comes from a logged message.
void FormulaWindow::translateOutput() {
    if (mccSort_ && mccSort_->currentIndex() != 0 && !results_.empty()) {
        rebuildOutput();
        return;
    }
    QHash<QString, QString> lines;
    for (const auto &message : log_) {
        const auto zh = message.zh.split('\n'), en = message.en.split('\n');
        for (qsizetype i = 0; i < std::min(zh.size(), en.size()); ++i)
            uiEnglish() ? lines.insert(zh[i], en[i]) : lines.insert(en[i], zh[i]);
    }
    for (auto block = output_->document()->begin(); block.isValid(); block = block.next()) {
        const auto found = lines.constFind(block.text());
        if (block.userState() >= 0 || found == lines.constEnd() || block.text().isEmpty())
            continue;
        QTextCursor cursor(block);
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        cursor.insertText(*found);
    }
}

void FormulaWindow::appendMessage(const UiText &message) {
    log_.push_back(message);
    if (!output_->document()->isEmpty() && !output_->document()->lastBlock().text().isEmpty())
        output_->appendPlainText({});
    output_->appendPlainText(message.text());
    output_->appendPlainText({});
}

bool FormulaWindow::postAndWait(std::uint64_t generation, std::stop_token stop,
                                std::function<void()> action) {
    // Cancellation may release the producer, but already accepted formulas
    // stay queued ahead of finish() on this same QObject.
    auto delivery = std::make_shared<FormulaDelivery>();
    QMetaObject::invokeMethod(
        this,
        [this, generation, delivery, action = std::move(action)] {
            try {
                if (generation == generation_)
                    action();
            } catch (...) {
                delivery->error = std::current_exception();
            }
            {
                const std::lock_guard lock(delivery->mutex);
                delivery->delivered = true;
            }
            delivery->ready.notify_all();
        },
        Qt::QueuedConnection);
    std::unique_lock lock(delivery->mutex);
    const bool delivered = delivery->ready.wait(lock, stop, [&] { return delivery->delivered; });
    if (delivered && delivery->error)
        std::rethrow_exception(delivery->error);
    return delivered;
}

void FormulaWindow::finish(std::uint64_t generation, UiText message, std::optional<PatternReport> report) {
    post(generation, [this, message = std::move(message), report = std::move(report)] {
        if (worker_.joinable())
            worker_.join();
        configureState(false);
        lastReport_ = report;
        epilogueText_ = message;
        if (mccSort_ && mccSort_->currentIndex() != 0 && !results_.empty())
            rebuildOutput();
        else
            appendMessage(message);
        setStatus(message);
        const auto finished = onFinished;
        QPointer<FormulaWindow> guard(this);
        if (finished)
            finished();
        if (guard && closePending_)
            close();
    });
}

void FormulaWindow::closeEvent(QCloseEvent *event) {
    if (busy_) {
        closePending_ = true;
        stopSearch();
        event->ignore();
        return;
    }
    closePending_ = false;
    clearResults();
    event->accept();
}

void FormulaWindow::reject() {
    close();
}

PatternRequest FormulaWindow::request() const {
    PatternRequest request;
    request.pattern = input_;
    request.direction = generate_ ? PatternDirection::Generate : PatternDirection::Solve;
    request.allowed_moves.clear();
    for (int m = 0; m < 18; ++m) {
        const bool categoryAllowed = m < 6 || categoryBoxes_[m < 12 ? 1 : m < 15 ? 0 : 2]->isChecked();
        if (categoryAllowed && moveBoxes_[m]->isChecked())
            for (int p = 0; p < 3; ++p)
                if (powerBoxes_[p]->isChecked() && movePowerEnabled_[m][p])
                    request.allowed_moves.push_back({move_names[m], static_cast<std::uint8_t>(p + 1)});
    }
    request.min_turns = minimum_->value();
    request.max_turns = maximum_->value();
    request.max_results = static_cast<std::size_t>(resultLimit_->value());
    request.max_rotations = (categoryBoxes_[2]->isChecked() && maxRotations_) ? maxRotations_->value() : -1;
    request.max_symbol_uses = maxSymbolUses_;
    request.time_limit = std::chrono::seconds(timeLimit_->value());
    request.max_nodes = static_cast<std::uint64_t>(nodes_->value());
    request.collect_solutions = false;
    request.modulo_u = modU_->isChecked();
    request.remove_u_symmetric_prefix = symmetry_->isChecked();
    request.deduplicate_commuting = dedup_->isChecked();
    request.reject_alternating_triples = triples_->isChecked();
    request.memoize_dead_ends = memoize_->isChecked();
    request.quotient_free_rotations = rotationQuotient_->isChecked();
    const int preIdx = preRotation_ ? preRotation_->currentIndex() : 0;
    request.pre_rotation = preIdx == 1   ? PatternPreRotation::YOnly
                           : preIdx == 2 ? PatternPreRotation::All24
                                         : PatternPreRotation::None;
    request.pre_rotate_y = (request.pre_rotation == PatternPreRotation::YOnly);
    request.require_d_on_d = keepBottom_ || request.pre_rotation != PatternPreRotation::None;
    request.heuristic = heuristic_->currentIndex() == 0   ? PatternHeuristic::Standard
                        : heuristic_->currentIndex() == 1 ? PatternHeuristic::Strong
                                                          : PatternHeuristic::None;
    return request;
}

void FormulaWindow::startSearch() {
    if (busy_)
        return;
    if (maximum_->value() >= 0 && minimum_->value() > maximum_->value()) {
        QMessageBox::warning(this, trUi("搜索设置", "Search Settings"),
                             trUi("最少步数不能大于最多步数。", "The minimum length exceeds the maximum length."));
        return;
    }
    auto request = this->request();
    if (worker_.joinable())
        worker_.join();
    closePending_ = false;
    configureState(true);
    lastReport_.reset();
    statisticsText_.clear();
    progressDepth_ = -1;
    progressSeconds_ = 0.0;
    epilogueText_.clear();
    // Match the original accelerator/start preamble without naming a PDB that
    // this implementation does not use. A zero-turn request skips all tables.
    const auto accelerator =
        request.heuristic == PatternHeuristic::None || request.max_turns == 0
            ? UiText("不使用加速表。", "No accelerator tables used.")
        : request.heuristic == PatternHeuristic::Strong
            ? UiText("使用加速表（强化底层）。", "Accelerator tables used (stronger lower layers).")
            : UiText("使用加速表。", "Accelerator tables used.");
    preambleText_ = accelerator + UiText("\n计算开始…", "\nComputation started…");
    if (!startNote_.isEmpty())
        preambleText_ = startNote_ + UiText("\n", "\n") + preambleText_;
    appendMessage(preambleText_);
    setStatus(generate_ ? UiText("生成方向：正在准备搜索…", "Generate: preparing search…")
                        : UiText("求解方向：正在准备搜索…", "Solve: preparing search…"));
    const auto generation = ++generation_;
    const auto noResults = request.min_turns > 0 || request.max_turns >= 0
        ? UiText("在指定步数范围内未找到符合条件的公式。", "No matching formula within the specified turn range.")
        : generate_ ? UiText("当前限制下无法生成该图案。", "Cannot generate this pattern under the current restrictions.")
                    : UiText("当前限制下无法求解，请检查允许的转动或预旋转设置。",
                           "No solution under the current restrictions. Check allowed moves or pre-rotation settings.");
    worker_ = std::jthread([this, request, generation, noResults](std::stop_token stop) mutable {
        std::vector<ResultData> pending;
        auto lastFlush = std::chrono::steady_clock::now();
        auto flush = [&] {
            if (pending.empty()) return;
            postAndWait(generation, stop, [this, batch = std::move(pending)]() mutable {
                appendResults(std::move(batch));
            });
            pending.clear();
            lastFlush = std::chrono::steady_clock::now();
        };
        try {
            const auto start = pattern_start(request);
            const auto current = formulaSettings(request);
            request.cancelled = [stop] { return stop.stop_requested(); };
            const auto report = enumerate_pattern(
                request,
                [&](const PatternSolution &solution) {
                    ResultData data;
                    data.target = request.pattern;
                    data.start = start;
                    data.search = current;
                    data.residualU = solution.residual_u;
                    data.terminal = solution.terminal;
                    data.moves = solution.moves;
                    data.turns = solution.turn_cost;
                    data.rotations = solution.rotations;
                    data.generate = request.direction == PatternDirection::Generate;
                    data.optimalityProven = solution.optimality_proven;
                    pending.push_back(std::move(data));
                    if (pending.size() >= 128 || std::chrono::steady_clock::now() - lastFlush >= std::chrono::milliseconds(40))
                        flush();
                },
                [&](const PatternProgress &progress) {
                    flush();
                    postAndWait(generation, stop, [this, progress] {
                        if (progress.depth_started) {
                            if (mccSort_ && mccSort_->currentIndex() != 0 && !results_.empty())
                                rebuildOutput();
                            appendMessage(UiText("正在搜索深度 %1", "Searching depth %1").arg(progress.depth));
                        }
                        progressDepth_ = progress.depth;
                        progressSeconds_ = progress.elapsed.count() / 1000.0;
                        statisticsText_ = UiText("%1 步 · %2 个节点 · %3 秒", "%1 moves · %2 nodes · %3 s")
                                              .arg(progress.depth)
                                              .arg(progress.nodes)
                                              .arg(progress.elapsed.count() / 1000.0, 0, 'f', 1);
                        if (!stopping_)
                            setStatus(progress.preparing ? UiText("正在准备搜索…", "Preparing search…")
                                                         : UiText("正在枚举公式…", "Enumerating formulas…"));
                        else
                            updateStatusLine();
                    });
                });
            flush();
            auto summary = report.stop == PatternStop::Cancelled ? UiText("计算停止。", "Computation stopped.")
                           : !report.exhausted()                 ? stopText(report.stop)
                           : report.results == 0                 ? noResults
                                                 : UiText("计算完成。", "Computation finished.");
            if (!report.message.empty())
                summary += UiText("\n", "\n") + errorText(report.message);
            finish(generation, summary, report);
        } catch (const std::exception &error) {
            flush();
            finish(generation, stop.stop_requested()
                                   ? UiText("计算停止。", "Computation stopped.")
                                   : UiText("搜索失败：", "Search failed: ") + errorText(error.what()));
        }
    });
}

void FormulaWindow::resizeEvent(QResizeEvent *event) {
    QDialog::resizeEvent(event);
    if (statusLabel_)
        QTimer::singleShot(0, this, [this] { updateStatusLine(); });
    if (!scaling_ && start_)
        setUiScale(std::clamp(std::min(width() / 610.0, height() / 740.0), .75, 2.0));
}

bool FormulaWindow::isResultLine(const QString &line) {
    static const QRegularExpression re(R"(^(.*?)\s*\(\d+f\*?\)(?:\s*\[MCC\s+[0-9.]+\])?$)");
    return re.match(line.trimmed()).hasMatch();
}

namespace {
// Cursor of the text row actually under the pointer (not the nearest row
// when pointing at the empty area below the last line).
bool rowUnderPointer(const QPlainTextEdit *output, const QPoint &viewportPos, QTextCursor &cursor) {
    if (viewportPos.x() < 0 || viewportPos.y() < 0)
        return false;
    cursor = output->cursorForPosition(viewportPos);
    const auto rect = output->cursorRect(cursor);
    return viewportPos.y() >= rect.top() - 2 && viewportPos.y() <= rect.bottom() + 2;
}
} // namespace

int FormulaWindow::resultIndexAt(const QPoint &viewportPos) const {
    QTextCursor cursor;
    if (!output_ || !rowUnderPointer(output_, viewportPos, cursor))
        return -1;
    const auto line = cursor.block().text().trimmed();
    if (!isResultLine(line))
        return -1;
    const auto i = cursor.block().userState();
    return i >= 0 && i < resultCount() ? i : -1;
}

void FormulaWindow::updateHoverLine(const QPoint &viewportPos) {
    int block = -1;
    QTextCursor cursor;
    if (rowUnderPointer(output_, viewportPos, cursor) && isResultLine(cursor.block().text()))
        block = cursor.blockNumber();
    if (block == hoveredBlock_)
        return;
    hoveredBlock_ = block;
    QList<QTextEdit::ExtraSelection> selections;
    if (block >= 0) {
        QTextEdit::ExtraSelection hover;
        QColor tint = palette().color(QPalette::Highlight);
        tint.setAlpha(40);
        hover.format.setBackground(tint);
        hover.format.setProperty(QTextFormat::FullWidthSelection, true);
        hover.cursor = cursor;
        hover.cursor.clearSelection();
        selections << hover;
    }
    output_->setExtraSelections(selections);
}

bool FormulaWindow::eventFilter(QObject *watched, QEvent *event) {
    if (output_ && watched == output_->viewport()) {
        if (event->type() == QEvent::MouseMove)
            updateHoverLine(static_cast<QMouseEvent *>(event)->position().toPoint());
        else if (event->type() == QEvent::Leave)
            updateHoverLine(QPoint(-1, -1));
    }
    if (output_ && watched == output_->viewport() && event->type() == QEvent::MouseButtonDblClick) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton) {
            const auto cursor = output_->cursorForPosition(me->pos());
            const QString line = cursor.block().text().trimmed();
            static const QRegularExpression re(R"(^(.*?)\s*\(\d+f\*?\)(?:\s*\[MCC\s+[0-9.]+\])?$)");
            const auto m = re.match(line);
            if (m.hasMatch()) {
                QString formula = m.captured(1).trimmed();
                if (auto *cb = QGuiApplication::clipboard())
                    cb->setText(formula);
                QTextCursor selCursor(cursor.block());
                selCursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
                output_->setTextCursor(selCursor);
                const auto msg =
                    formula.isEmpty() ? UiText("✓ 已复制到剪贴板（0 步空公式）", "✓ Copied to clipboard (0-move)")
                                      : UiText("✓ 已复制到剪贴板", "✓ Copied to clipboard");
                showCopyToast(msg.text());
                setStatus(formula.isEmpty() ? msg : msg + UiText("：", ": ") + formula);
                return true;
            }
        }
    }
    return QDialog::eventFilter(watched, event);
}

void FormulaWindow::setUiScale(double scale) {
    if (scaling_)
        return;
    scaling_ = true;
    uiScale_ = std::clamp(scale, .75, 2.0);
    const auto px = [this](int value) { return qRound(value * uiScale_); };
    setStyleSheet(QString("QDialog#formulaWindow, QDialog#formulaWindow QWidget { "
                          "font-family:'Segoe UI','Microsoft YaHei UI','Microsoft YaHei'; font-size:%1px; } "
                          "QDialog#formulaWindow QGroupBox { margin-top:%2px; padding:%2px %3px %3px; } "
                          "QDialog#formulaWindow QPushButton, QDialog#formulaWindow QToolButton { "
                          "padding:%4px %5px; min-height:%6px; } "
                          "QDialog#formulaWindow QPlainTextEdit { padding:%4px %5px; min-height:0; "
                          "font-family:'Consolas','Microsoft YaHei UI','Microsoft YaHei'; font-size:%8px; } "
                          "QDialog#formulaWindow QCheckBox { spacing:%3px; } "
                          "QDialog#formulaWindow QCheckBox::indicator { width:%7px; height:%7px; }")
                      .arg(px(14))
                      .arg(px(9))
                      .arg(px(6))
                      .arg(px(4))
                      .arg(px(8))
                      .arg(px(20))
                      .arg(px(13))
                      .arg(px(15)));
    for (auto *button : {start_, clear_, add_})
        button->setFixedSize(px(240), px(50));
    if (fold_)
        fold_->setIconSize(QSize(px(16), px(16)));
    updateButtonIcons();
    updateModuloFaceHint();
    for (auto *box : {minimum_, maximum_, resultLimit_, maxRotations_}) {
        box->setFixedWidth(px(92));
        box->setMinimumHeight(px(27));
    }
    timeLimit_->setFixedWidth(px(108));
    timeLimit_->setMinimumHeight(px(27));
    nodes_->setFixedWidth(px(108));
    nodes_->setMinimumHeight(px(27));
    heuristic_->setMinimumHeight(px(27));
    if (mccParamsBtn_) {
        mccParamsBtn_->setFixedWidth(px(108));
        mccParamsBtn_->setMinimumHeight(px(27));
    }
    if (preRotation_)
        preRotation_->setMinimumHeight(px(27));
    if (mccSort_)
        mccSort_->setMinimumHeight(px(24));
    for (const auto &metric : layoutMetrics_) {
        metric.layout->setContentsMargins(px(metric.margins.left()), px(metric.margins.top()),
                                          px(metric.margins.right()), px(metric.margins.bottom()));
        metric.layout->setSpacing(px(std::max(0, metric.spacing)));
        if (auto *grid = qobject_cast<QGridLayout *>(metric.layout)) {
            grid->setHorizontalSpacing(px(std::max(0, metric.horizontal)));
            grid->setVerticalSpacing(px(std::max(0, metric.vertical)));
        }
        if (auto *form = qobject_cast<QFormLayout *>(metric.layout)) {
            form->setHorizontalSpacing(px(std::max(0, metric.horizontal)));
            form->setVerticalSpacing(px(std::max(0, metric.vertical)));
        }
    }
    QFont font;
    font.setFamilies({"Consolas", "Microsoft YaHei UI", "Microsoft YaHei"});
    font.setPixelSize(px(15));
    output_->setFont(font);
    scaling_ = false;
}
