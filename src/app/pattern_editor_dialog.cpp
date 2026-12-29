#include "pattern_editor_dialog.hpp"
#include "ui_i18n.hpp"
#include "ui_icons.hpp"

#include <QCloseEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QVBoxLayout>
#include <set>

namespace {
constexpr std::array<const char *, 6> kTypeColors = {
    "#2563eb", // Type 1 (Blue)
    "#16a34a", // Type 2 (Green)
    "#dc2626", // Type 3 (Red)
    "#eab308", // Type 4 (Yellow)
    "#ea580c", // Type 5 (Orange)
    "#808080"  // Type 6 / Unused (Gray = 5)
};

QColor typeColor(std::uint8_t label) {
    return QColor(kTypeColors[std::min<int>(label, 5)]);
}
} // namespace

PatternEditorDialog::PatternEditorDialog(AddCubeCallback onAddCube, bool isoIncludeInverse, QWidget *parent)
    : QDialog(parent), onAddCube_(std::move(onAddCube)), isoIncludeInverse_(isoIncludeInverse) {
    for (auto &tpl : templates_)
        tpl.fill(5);
    for (auto &row : allowed_)
        row.fill(true);

    setObjectName("patternEditorDialog");
    setAttribute(Qt::WA_DeleteOnClose, false);
    setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                   Qt::WindowMinimizeButtonHint | Qt::WindowCloseButtonHint);
    setWindowModality(Qt::NonModal);
    resize(780, 560);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(10);

    // Top bar: Abstract type palette + presets
    auto *topRow = new QHBoxLayout;
    topRow->setSpacing(8);
    paletteLabel_ = new QLabel;
    topRow->addWidget(paletteLabel_);
    for (int t = 0; t < 6; ++t) {
        auto *btn = new QPushButton(t < 5 ? QString::number(t + 1) : QString("-"));
        btn->setFixedSize(28, 28);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setObjectName(QString("patternType_%1").arg(t));
        connect(btn, &QPushButton::clicked, this, [this, t] {
            activeType_ = static_cast<std::uint8_t>(t);
            updatePaletteStyles();
        });
        paletteButtons_[t] = btn;
        topRow->addWidget(btn);
    }
    topRow->addSpacing(12);
    presetLabel_ = new QLabel;
    presetCombo_ = new QComboBox;
    presetCombo_->addItems({"", "", "", "", ""});
    applyPresetBtn_ = new QPushButton;
    applyPresetBtn_->setAutoDefault(false);
    applyPresetBtn_->setCursor(Qt::PointingHandCursor);
    connect(applyPresetBtn_, &QPushButton::clicked, this, [this] {
        applyPreset(presetCombo_->currentIndex());
    });
    topRow->addWidget(presetLabel_);
    topRow->addWidget(presetCombo_);
    topRow->addWidget(applyPresetBtn_);
    topRow->addStretch();
    root->addLayout(topRow);

    // Middle: 5 templates in a 2-row grid (3 on row 0, 2 on row 1)
    auto *templatesGrid = new QGridLayout;
    templatesGrid->setSpacing(10);
    for (int t = 0; t < 5; ++t) {
        auto *box = new QGroupBox;
        templateBoxes_[t] = box;
        auto *boxLayout = new QVBoxLayout(box);
        boxLayout->setContentsMargins(8, 16, 8, 8);
        boxLayout->setSpacing(6);

        auto *gridWrap = new QHBoxLayout;
        gridWrap->addStretch();
        auto *grid = new QGridLayout;
        grid->setSpacing(2);
        for (int cell = 0; cell < 9; ++cell) {
            auto *cb = new QPushButton;
            cb->setFixedSize(30, 30);
            cb->setCursor(Qt::PointingHandCursor);
            cb->setAutoDefault(false);
            cb->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(cb, &QPushButton::clicked, this, [this, t, cell] {
                if (!busy_)
                    paintCell(t, cell, activeType_);
            });
            connect(cb, &QWidget::customContextMenuRequested, this, [this, t, cell] {
                if (!busy_)
                    paintCell(t, cell, 5);
            });
            cellButtons_[t][cell] = cb;
            grid->addWidget(cb, cell / 3, cell % 3);
        }
        gridWrap->addLayout(grid);
        gridWrap->addStretch();
        boxLayout->addLayout(gridWrap);

        auto *facesRow = new QHBoxLayout;
        facesRow->setSpacing(4);
        for (int f = 0; f < 6; ++f) {
            auto *fc = new QCheckBox(QString(face_names[f]));
            fc->setChecked(true);
            connect(fc, &QCheckBox::toggled, this, [this, t, f](bool checked) { allowed_[f][t] = checked; });
            faceChecks_[t][f] = fc;
            facesRow->addWidget(fc);
        }
        boxLayout->addLayout(facesRow);

        auto *tplActions = new QHBoxLayout;
        tplActions->setSpacing(6);
        auto *toggleFaces = new QPushButton;
        toggleFaces->setAutoDefault(false);
        toggleFaces->setCursor(Qt::PointingHandCursor);
        connect(toggleFaces, &QPushButton::clicked, this, [this, t] {
            bool anyUnchecked = false;
            for (int f = 0; f < 6; ++f)
                if (!faceChecks_[t][f]->isChecked())
                    anyUnchecked = true;
            for (int f = 0; f < 6; ++f)
                faceChecks_[t][f]->setChecked(anyUnchecked);
        });
        auto *clearTpl = new QPushButton;
        clearTpl->setAutoDefault(false);
        clearTpl->setCursor(Qt::PointingHandCursor);
        connect(clearTpl, &QPushButton::clicked, this, [this, t] {
            if (busy_)
                return;
            templates_[t].fill(5);
            refreshCells();
        });
        toggleAllFacesBtns_[t] = toggleFaces;
        clearTemplateBtns_[t] = clearTpl;
        tplActions->addWidget(toggleFaces);
        tplActions->addWidget(clearTpl);
        boxLayout->addLayout(tplActions);

        templatesGrid->addWidget(box, t / 3, t % 3);
    }
    root->addLayout(templatesGrid, 1);

    // Bottom options & actions
    auto *optRow = new QHBoxLayout;
    optRow->setSpacing(12);
    continuousCheck_ = new QCheckBox;
    findGenCheck_ = new QCheckBox;
    findGenCheck_->setChecked(true);
    skipIsoCheck_ = new QCheckBox;
    skipIsoCheck_->setChecked(true);
    maxResLabel_ = new QLabel;
    maxResultsSpin_ = new QSpinBox;
    maxResultsSpin_->setRange(0, 10000);
    maxResultsSpin_->setValue(50);
    maxResultsSpin_->setFixedWidth(90);
    optRow->addWidget(continuousCheck_);
    optRow->addWidget(findGenCheck_);
    optRow->addWidget(skipIsoCheck_);
    optRow->addStretch();
    optRow->addWidget(maxResLabel_);
    optRow->addWidget(maxResultsSpin_);
    root->addLayout(optRow);

    auto *actionRow = new QHBoxLayout;
    actionRow->setSpacing(8);
    statusLabel_ = new QLabel;
    statusLabel_->setObjectName("smallMuted");
    startBtn_ = new QPushButton;
    startBtn_->setObjectName("patternStart");
    startBtn_->setAutoDefault(false);
    startBtn_->setCursor(Qt::PointingHandCursor);
    clearAllBtn_ = new QPushButton;
    clearAllBtn_->setObjectName("patternClear");
    clearAllBtn_->setAutoDefault(false);
    clearAllBtn_->setCursor(Qt::PointingHandCursor);
    connect(startBtn_, &QPushButton::clicked, this, [this] {
        if (busy_)
            stopSearch();
        else
            startSearch();
    });
    connect(clearAllBtn_, &QPushButton::clicked, this, [this] { clearAllTemplates(); });
    actionRow->addWidget(statusLabel_, 1);
    actionRow->addWidget(clearAllBtn_);
    actionRow->addWidget(startBtn_);
    root->addLayout(actionRow);

    applyPreset(0);
    retranslateUi();
    updatePaletteStyles();
    refreshCells();
}

PatternEditorDialog::~PatternEditorDialog() {
    ++generation_;
    stopSource_.request_stop();
    if (worker_.joinable())
        worker_.join();
}

void PatternEditorDialog::setIsoIncludeInverse(bool value) {
    isoIncludeInverse_ = value;
}

void PatternEditorDialog::retranslateUi() {
    setWindowTitle(trUi("图案编辑器（花样魔方枚举）", "Pattern Editor (Pretty Patterns)"));
    paletteLabel_->setText(trUi("抽象颜色类型：", "Abstract Type:"));
    presetLabel_->setText(trUi("预设模板：", "Preset:"));
    const QStringList presets = {
        trUi("中心点（纯色面 + 中心异色）", "Dot (Solid + Center-diff)"),
        trUi("棋盘格（十字 + 四角同色）", "Checkerboard (Cross + Corners)"),
        trUi("六面十字（棱中心同色）", "Cross"),
        trUi("回字框（外圈 + 中心）", "Cube in a Cube Frame"),
        trUi("对角斜条", "Diagonal Stripes"),
    };
    for (int i = 0; i < presets.size(); ++i)
        presetCombo_->setItemText(i, presets[i]);
    applyPresetBtn_->setText(trUi("载入预设", "Load Preset"));
    for (int t = 0; t < 5; ++t) {
        templateBoxes_[t]->setTitle(trUi("模板 %1", "Template %1").arg(t + 1));
        toggleAllFacesBtns_[t]->setText(trUi("全选/反选面", "All Faces"));
        clearTemplateBtns_[t]->setText(trUi("清空", "Clear"));
    }
    continuousCheck_->setText(trUi("跨棱连续", "Continuous"));
    continuousCheck_->setToolTip(trUi("要求相邻两面沿公共棱的同色/异色关系一致",
                                      "Require adjacent faces to match color-equality across shared edges"));
    findGenCheck_->setText(trUi("自动求生成公式", "Find Generators"));
    skipIsoCheck_->setText(trUi("跳过同构魔方", "Skip Isomorphics"));
    maxResLabel_->setText(trUi("结果上限：", "Max Results:"));
    maxResultsSpin_->setSpecialValueText(trUi("不限", "Unlimited"));
    clearAllBtn_->setText(trUi("全部清空", "Clear All"));
    startBtn_->setText(busy_ ? trUi("停止搜索", "Stop Search") : trUi("开始搜索", "Start Search"));
    if (!busy_ && statusText_.isEmpty())
        statusText_ = UiText("左键绘制抽象类型，右键设为灰（类型 6）。全灰模板表示未启用。",
                                   "Left-click to paint type, right-click for gray. All-gray templates are unused.");
    statusLabel_->setText(statusText_.text());
}

void PatternEditorDialog::setStatus(UiText status) {
    statusText_ = std::move(status);
    statusLabel_->setText(statusText_.text());
}

void PatternEditorDialog::updatePaletteStyles() {
    for (int t = 0; t < 6; ++t) {
        const QColor c = typeColor(static_cast<std::uint8_t>(t));
        const bool active = (activeType_ == t);
        const bool bright = c.redF() * 0.2126 + c.greenF() * 0.7152 + c.blueF() * 0.0722 > 0.55;
        paletteButtons_[t]->setStyleSheet(
            QString("QPushButton { background:%1; color:%2; border:%3px solid %4; "
                    "border-radius:5px; font-weight:700; min-height:0; padding:0; }")
                .arg(c.name())
                .arg(bright ? "#142031" : "#f8fafc")
                .arg(active ? 3 : 1)
                .arg(active ? "#182130" : "#708299"));
    }
}

void PatternEditorDialog::paintCell(int tpl, int cell, std::uint8_t type) {
    if (tpl < 0 || tpl >= 5 || cell < 0 || cell >= 9)
        return;
    templates_[tpl][cell] = std::min<std::uint8_t>(type, 5);
    refreshCells();
}

void PatternEditorDialog::refreshCells() {
    for (int t = 0; t < 5; ++t) {
        for (int c = 0; c < 9; ++c) {
            const auto label = templates_[t][c];
            const QColor col = typeColor(label);
            cellButtons_[t][c]->setStyleSheet(
                QString("QPushButton { background:%1; border:1px solid #3c4a5e; border-radius:4px; "
                        "min-height:0; padding:0; }")
                    .arg(col.name()));
        }
    }
}

void PatternEditorDialog::clearAllTemplates() {
    if (busy_)
        return;
    for (auto &tpl : templates_)
        tpl.fill(5);
    for (int t = 0; t < 5; ++t)
        for (int f = 0; f < 6; ++f)
            faceChecks_[t][f]->setChecked(true);
    refreshCells();
}

void PatternEditorDialog::applyPreset(int index) {
    if (busy_)
        return;
    for (auto &tpl : templates_)
        tpl.fill(5);
    for (int t = 0; t < 5; ++t)
        for (int f = 0; f < 6; ++f)
            faceChecks_[t][f]->setChecked(true);

    switch (index) {
    case 0: // Dot: outer 8 = 0, center = 1
        templates_[0] = {0, 0, 0, 0, 1, 0, 0, 0, 0};
        break;
    case 1: // Checkerboard: corners+center = 0, edges = 1
        templates_[0] = {0, 1, 0, 1, 0, 1, 0, 1, 0};
        break;
    case 2: // Cross: edges+center = 0, corners = 1
        templates_[0] = {1, 0, 1, 0, 0, 0, 1, 0, 1};
        break;
    case 3: // Cube in a cube frame: solid on template 1, 2x2 corner+center on template 2
        templates_[0] = {0, 0, 0, 0, 0, 0, 0, 0, 0};
        templates_[1] = {0, 0, 0, 0, 1, 1, 0, 1, 1};
        break;
    case 4: // Diagonal stripes
        templates_[0] = {0, 1, 2, 1, 2, 0, 2, 0, 1};
        break;
    default:
        break;
    }
    refreshCells();
}

void PatternEditorDialog::setBusy(bool value) {
    busy_ = value;
    clearAllBtn_->setEnabled(!value);
    presetCombo_->setEnabled(!value);
    applyPresetBtn_->setEnabled(!value);
    continuousCheck_->setEnabled(!value);
    findGenCheck_->setEnabled(!value);
    skipIsoCheck_->setEnabled(!value);
    maxResultsSpin_->setEnabled(!value);
    for (int t = 0; t < 5; ++t) {
        clearTemplateBtns_[t]->setEnabled(!value);
        toggleAllFacesBtns_[t]->setEnabled(!value);
        for (int f = 0; f < 6; ++f)
            faceChecks_[t][f]->setEnabled(!value);
    }
    startBtn_->setText(value ? trUi("停止搜索", "Stop Search") : trUi("开始搜索", "Start Search"));
}

void PatternEditorDialog::stopSearch() {
    if (!busy_)
        return;
    stopSource_.request_stop();
    setStatus(UiText("正在停止搜索…", "Stopping search…"));
}

void PatternEditorDialog::startSearch() {
    if (busy_)
        return;
    if (worker_.joinable())
        worker_.join();

    TemplateSearchRequest req;
    req.templates = templates_;
    req.allowed_templates = allowed_;
    req.continuous = continuousCheck_->isChecked();
    const std::uint64_t userCap = static_cast<std::uint64_t>(maxResultsSpin_->value());
    const bool skipIso = skipIsoCheck_->isChecked();
    const bool findGen = findGenCheck_->isChecked();
    const bool includeInv = isoIncludeInverse_;
    // When deduplicating isomorphisms in the worker, stop via stop_token once unique count hits userCap.
    req.max_results = skipIso ? 0 : userCap;

    stopSource_ = std::stop_source{};
    const auto token = stopSource_.get_token();
    const auto gen = ++generation_;
    setBusy(true);
    setStatus(UiText("正在枚举图案…", "Searching patterns…"));

    worker_ = std::jthread([this, req, userCap, skipIso, findGen, includeInv, token, gen]() {
        std::set<std::array<std::uint8_t, 40>> seenKeys;
        std::uint64_t emitted = 0;
        const auto report = enumerate_templates(
            req,
            [&](const CubeState &state) {
                if (token.stop_requested())
                    return;
                if (skipIso) {
                    const auto key = canonical_isomorphism_key(state.cubies, includeInv);
                    if (!seenKeys.insert(key).second)
                        return;
                }
                ++emitted;
                QMetaObject::invokeMethod(
                    this,
                    [this, gen, state, findGen] {
                        if (gen == generation_ && onAddCube_)
                            onAddCube_(state, findGen);
                    },
                    Qt::QueuedConnection);
                if (userCap > 0 && emitted >= userCap)
                    stopSource_.request_stop();
            },
            [&](const TemplateSearchProgress &p) {
                QMetaObject::invokeMethod(
                    this,
                    [this, gen, p, emitted] {
                        if (gen == generation_)
                            setStatus(
                                UiText("已枚举 %1 个状态（访问 %2 节点 · %3 秒）",
                                     "Found %1 state(s) (%2 nodes · %3 s)")
                                    .arg(emitted)
                                    .arg(p.nodes)
                                    .arg(p.elapsed.count() / 1000.0, 0, 'f', 1));
                    },
                    Qt::QueuedConnection);
            },
            token);

        QMetaObject::invokeMethod(
            this,
            [this, gen, report, emitted, userCap] {
                if (gen != generation_)
                    return;
                if (worker_.joinable())
                    worker_.join();
                setBusy(false);
                UiText summary;
                if (userCap > 0 && emitted >= userCap)
                    summary = UiText("已达到结果上限（%1 个状态）。", "Reached max results (%1 states).").arg(emitted);
                else if (report.stop == TemplateSearchStop::Exhausted)
                    summary = UiText("枚举完成：共 %1 个状态。", "Completed: %1 state(s).").arg(emitted);
                else if (report.stop == TemplateSearchStop::Cancelled)
                    summary = UiText("已停止：共添加 %1 个状态。", "Stopped: %1 state(s) added.").arg(emitted);
                else if (!report.message.empty())
                    summary = errorText(report.message);
                else
                    summary = UiText("搜索结束：共 %1 个状态。", "Finished: %1 state(s).").arg(emitted);
                setStatus(summary);
                if (closePending_) {
                    closePending_ = false;
                    close();
                }
            },
            Qt::QueuedConnection);
    });
}

void PatternEditorDialog::closeEvent(QCloseEvent *event) {
    if (busy_) {
        closePending_ = true;
        stopSearch();
        event->ignore();
        return;
    }
    closePending_ = false;
    event->accept();
}
