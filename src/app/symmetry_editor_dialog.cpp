#include "symmetry_editor_dialog.hpp"
#include "ui_i18n.hpp"

namespace {
// Pictures of the 33 types, in the order of symmetry_types().
constexpr std::array<const char *, 33> kTypePictures = {
    "_m_r4_r3_r2", "_r4_r3_r2",   "_me_r3_r2_r2", "_mc_r3_r2e", "_mf_r3_r2_r2", "_me_r3",      "_r3_r2f",
    "_mc_r4_r2",   "_r3_r2e",     "_r4_r2",       "_me_r2f_r2f", "_me_r4",      "_mc_r4",      "_mc_r2e_r2e",
    "_m4_r2e",     "_mc_r3",      "_mf_r2f_r2f",  "_me_r2f",    "_mf_r2e",      "_mc_r2e",     "_r2e_r2e",
    "_s41",        "_r2f_r2f",    "_s41p",        "_mc_r2f",    "_mf_r2f",      "_s31",        "_c21p",
    "_c21",        "_s21",        "_s21p",        "_p",         ""};
QIcon picture(const char *name) {
    return QIcon(QString(":/symmetry/symcube%1.bmp").arg(name));
}
constexpr const char *kEdgeZh = "绕棱旋转 180°", *kEdgeEn = "r2e: 1/2 rotation around an edge";
constexpr const char *kDiagonalZh = "对角平面镜像", *kDiagonalEn = "me: reflection through a diagonal plane";
constexpr const char *kHalfZh = "绕面旋转 180°", *kHalfEn = "r2f: 1/2 rotation around a face";
constexpr const char *kQuarterZh = "绕面旋转 90°", *kQuarterEn = "r4: 1/4 rotation around a face";
constexpr const char *kPlaneZh = "平行于面的平面镜像", *kPlaneEn = "mf: reflection through a face plane";
constexpr const char *kRotoZh = "旋转 90° 加中心反射", *kRotoEn = "m4: 1/4 rotation + reflection through the center";
constexpr const char *kCornerZh = "绕角旋转 120°", *kCornerEn = "r3: 1/3 rotation around a corner";
} // namespace

SymmetryEditorDialog::SymmetryEditorDialog(Host host, bool isoIncludeInverse, QWidget *parent)
    : QDialog(parent), host_(std::move(host)), isoIncludeInverse_(isoIncludeInverse) {
    // Symmetry numbers and pictures are the button tags and glyphs of RubikMain.dfm.
    buttons_ = {{14, "_c21", kEdgeZh, kEdgeEn},      {10, "_c22", kEdgeZh, kEdgeEn},      {18, "_c23", kEdgeZh, kEdgeEn},
                {42, "_c24", kEdgeZh, kEdgeEn},      {26, "_c25", kEdgeZh, kEdgeEn},      {38, "_c26", kEdgeZh, kEdgeEn},
                {7, "_c21p", kDiagonalZh, kDiagonalEn},  {3, "_c22p", kDiagonalZh, kDiagonalEn},
                {27, "_c23p", kDiagonalZh, kDiagonalEn}, {35, "_c24p", kDiagonalZh, kDiagonalEn},
                {19, "_c25p", kDiagonalZh, kDiagonalEn}, {47, "_c26p", kDiagonalZh, kDiagonalEn},
                {4, "_s21", kHalfZh, kHalfEn},       {12, "_s22", kHalfZh, kHalfEn},      {8, "_s23", kHalfZh, kHalfEn},
                {2, "_s41", kQuarterZh, kQuarterEn}, {22, "_s42", kQuarterZh, kQuarterEn}, {34, "_s43", kQuarterZh, kQuarterEn},
                {9, "_s21p", kPlaneZh, kPlaneEn},    {1, "_s22p", kPlaneZh, kPlaneEn},    {5, "_s23p", kPlaneZh, kPlaneEn},
                {11, "_s41p", kRotoZh, kRotoEn},     {23, "_s42p", kRotoZh, kRotoEn},     {39, "_s43p", kRotoZh, kRotoEn},
                {16, "_s31", kCornerZh, kCornerEn},  {20, "_s32", kCornerZh, kCornerEn},  {24, "_s33", kCornerZh, kCornerEn},
                {28, "_s34", kCornerZh, kCornerEn},  {13, "_p", "中心反射", "mc: reflection through the center"}};

    setObjectName("symmetryEditorDialog");
    setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::WindowMinimizeButtonHint |
                   Qt::WindowCloseButtonHint);
    auto *root = new QVBoxLayout(this);

    auto *choice = new QGridLayout;
    typeLabel_ = new QLabel;
    types_ = new QComboBox;
    types_->setObjectName("symmetryType");
    types_->setIconSize(QSize(37, 37));
    for (std::size_t i = 0; i < symmetry_types().size(); ++i)
        types_->addItem(picture(kTypePictures[i]), qstr(symmetry_types()[i].name));
    types_->setCurrentIndex(-1);
    subgroupLabel_ = new QLabel;
    subgroupBox_ = new QComboBox;
    subgroupBox_->setObjectName("antisymmetrySubgroup");
    typeInfo_ = new QLabel;
    typeInfo_->setObjectName("smallMuted");
    choice->addWidget(typeLabel_, 0, 0);
    choice->addWidget(types_, 0, 1);
    choice->addWidget(typeInfo_, 0, 2);
    choice->addWidget(subgroupLabel_, 1, 0);
    choice->addWidget(subgroupBox_, 1, 1, 1, 2);
    choice->setColumnStretch(2, 1);
    root->addLayout(choice);

    current_ = new QGroupBox;
    auto *grid = new QGridLayout(current_);
    grid->setSpacing(3);
    for (std::size_t i = 0; i < buttons_.size(); ++i) {
        auto &entry = buttons_[i];
        auto *button = new QToolButton;
        button->setObjectName(QString("symmetry%1").arg(entry.symmetry));
        button->setCheckable(true);
        button->setIcon(picture(entry.picture));
        button->setIconSize(QSize(37, 37));
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        entry.widget = button;
        // Four rows of six as in the original; corner rotations and the
        // reflection through the center stand to the right.
        if (i < 24) grid->addWidget(button, int(i) / 6, int(i) % 6);
        else if (i < 28) grid->addWidget(button, int(i - 24) / 2, 7 + int(i - 24) % 2);
        else grid->addWidget(button, 2, 7);
        connect(button, &QToolButton::clicked, this, [this, i](bool on) { toggle(buttons_[i], on); });
        connect(button, &QWidget::customContextMenuRequested, this, [this, i](QPoint at) {
            const auto &entry = buttons_[i];
            QMenu menu(this);
            auto *apply = menu.addAction(trUi("将此对称应用到选中魔方", "Apply Symmetry to Selected Cubes"));
            apply->setEnabled(host_.hasSelection && host_.hasSelection());
            menu.addSeparator();
            auto *anti = menu.addAction(trUi("用作反对称", "Use as AntiSymmetry"));
            anti->setEnabled(!busy_);
            const auto *chosen = menu.exec(entry.widget->mapToGlobal(at));
            if (chosen == apply)
                host_.applyToSelection(entry.symmetry);
            else if (chosen == anti) {
                auto next = constraint_;
                next.antisymmetries |= std::uint64_t{1} << entry.symmetry;
                editManually(next);
            }
        });
    }
    grid->setColumnMinimumWidth(6, 12);
    grid->setColumnStretch(9, 1);
    selfInverse_ = new QCheckBox;
    selfInverse_->setObjectName("symmetrySelfInverse");
    connect(selfInverse_, &QCheckBox::clicked, this, [this](bool on) {
        // Being its own inverse is the antisymmetry of the identity. It turns
        // every symmetry into an antisymmetry, so dropping it drops those too.
        auto next = constraint_;
        next.antisymmetries = on ? next.antisymmetries | 1 : 0;
        editManually(next);
    });
    grid->addWidget(selfInverse_, 3, 7, 1, 3);
    root->addWidget(current_);

    options_ = new QGroupBox;
    auto *form = new QGridLayout(options_);
    exactSymmetry_ = new QCheckBox;
    exactAntisymmetry_ = new QCheckBox;
    noSelfInverse_ = new QCheckBox;
    continuous_ = new QCheckBox;
    isomorphic_ = new QCheckBox;
    findGenerators_ = new QCheckBox;
    exactSymmetry_->setObjectName("exactSymmetry");
    exactAntisymmetry_->setObjectName("exactAntisymmetry");
    int cell = 0;
    for (auto *box : {exactSymmetry_, exactAntisymmetry_, noSelfInverse_, continuous_, isomorphic_, findGenerators_}) {
        form->addWidget(box, cell / 2, cell % 2);
        ++cell;
    }
    colorsLabel_ = new QLabel;
    auto *colorRow = new QHBoxLayout;
    colorRow->addWidget(colorsLabel_);
    for (int n = 0; n < 6; ++n) {
        colors_[n] = new QCheckBox(QString::number(n + 1));
        colors_[n]->setObjectName(QString("symmetryColors%1").arg(n + 1));
        colors_[n]->setChecked(n < 2);
        colorRow->addWidget(colors_[n]);
    }
    colorRow->addStretch();
    form->addLayout(colorRow, 3, 0, 1, 2);
    partLabel_ = new QLabel;
    part_ = new QComboBox;
    part_->setObjectName("symmetryPart");
    part_->addItems({"", "", "", "", ""});
    connect(part_, &QComboBox::currentIndexChanged, this,
            [this](int index) { continuous_->setEnabled(!busy_ && index == 0); });
    limitLabel_ = new QLabel;
    limit_ = new QSpinBox;
    limit_->setObjectName("symmetryLimit");
    limit_->setRange(0, 1000000);
    limit_->setValue(200);
    auto *partRow = new QHBoxLayout;
    partRow->addWidget(partLabel_);
    partRow->addWidget(part_);
    partRow->addStretch();
    partRow->addWidget(limitLabel_);
    partRow->addWidget(limit_);
    form->addLayout(partRow, 4, 0, 1, 2);
    root->addWidget(options_);

    auto *actions = new QHBoxLayout;
    status_ = new QLabel;
    status_->setObjectName("smallMuted");
    status_->setWordWrap(true);
    clear_ = new QPushButton;
    clear_->setObjectName("symmetryClear");
    clear_->setAutoDefault(false);
    start_ = new QPushButton;
    start_->setObjectName("symmetryStart");
    start_->setAutoDefault(false);
    actions->addWidget(status_, 1);
    actions->addWidget(clear_);
    actions->addWidget(start_);
    root->addLayout(actions);

    connect(types_, &QComboBox::activated, this, [this] {
        subgroups_ = index_two_subgroups(types_->currentIndex());
        const QSignalBlocker blocked(subgroupBox_);
        while (subgroupBox_->count() > 1)
            subgroupBox_->removeItem(1);
        for (const auto &group : subgroups_)
            subgroupBox_->addItem(qstr(group.name));
        subgroupBox_->setCurrentIndex(0);
        selectType();
    });
    subgroupBox_->addItem(QString{});
    connect(subgroupBox_, &QComboBox::activated, this, [this] { selectType(); });
    connect(clear_, &QPushButton::clicked, this, [this] { editManually({}); });
    connect(start_, &QPushButton::clicked, this, [this] {
        if (busy_)
            stopSearch();
        else
            startSearch();
    });
    retranslateUi();
    showConstraint();
}

SymmetryEditorDialog::~SymmetryEditorDialog() {
    ++generation_;
    worker_.request_stop();
    if (worker_.joinable())
        worker_.join();
}

void SymmetryEditorDialog::retranslateUi() {
    setWindowTitle(trUi("对称编辑器", "Symmetry Editor"));
    typeLabel_->setText(trUi("33 种对称类型：", "Symmetry type (33):"));
    subgroupLabel_->setText(trUi("反对称（指数 2 子群）：", "Antisymmetry (subgroup of index 2):"));
    subgroupBox_->setItemText(0, trUi("不使用，全部作为对称", "None, all are symmetries"));
    current_->setTitle(trUi("当前对称选择（右键：反对称 / 应用到选中魔方）",
                            "Current Symmetry Selection (right-click: antisymmetry / apply)"));
    for (const auto &entry : buttons_)
        entry.widget->setToolTip(trUi(entry.zh, entry.en));
    selfInverse_->setText(trUi("自逆", "Selfinverse"));
    options_->setTitle(trUi("搜索条件", "Search Options"));
    exactSymmetry_->setText(trUi("恰好此对称", "Exactly this symmetry"));
    exactAntisymmetry_->setText(trUi("恰好此反对称", "Exactly this antisymmetry"));
    noSelfInverse_->setText(trUi("排除自逆魔方", "No Selfinverse"));
    continuous_->setText(trUi("跨棱连续", "Continuous"));
    isomorphic_->setText(trUi("允许同构魔方", "Allow Isomorphics"));
    findGenerators_->setText(trUi("自动求生成公式", "Find Generators"));
    colorsLabel_->setText(trUi("每面颜色数：", "Number of Colors:"));
    partLabel_->setText(trUi("排列范围：", "Permutation:"));
    const QStringList parts = {trUi("整个魔方", "Full Cube"), trUi("仅棱块，偶排列", "Edges Even"),
                               trUi("仅角块，偶排列", "Corners Even"), trUi("仅棱块，奇排列", "Edges Odd"),
                               trUi("仅角块，奇排列", "Corners Odd")};
    for (int i = 0; i < parts.size(); ++i)
        part_->setItemText(i, parts[i]);
    limitLabel_->setText(trUi("结果上限：", "Max Results:"));
    limit_->setSpecialValueText(trUi("不限", "Unlimited"));
    clear_->setText(trUi("清除对称", "Clear"));
    start_->setText(busy_ ? trUi("停止搜索", "Stop Search") : trUi("开始搜索", "Start Search"));
    status_->setText(statusText_.text());
    showConstraint();
}

void SymmetryEditorDialog::setStatus(UiText status) {
    statusText_ = std::move(status);
    status_->setText(statusText_.text());
}

void SymmetryEditorDialog::selectType() {
    const int type = types_->currentIndex();
    if (type < 0)
        return;
    const auto group = symmetry_types()[std::size_t(type)].mask;
    const int subgroup = subgroupBox_->currentIndex() - 1;
    constraint_ = subgroup < 0 ? SymmetryConstraint{group, 0}
                               : SymmetryConstraint{subgroups_[std::size_t(subgroup)].mask,
                                                    group & ~subgroups_[std::size_t(subgroup)].mask};
    showConstraint();
}

void SymmetryEditorDialog::editManually(SymmetryConstraint constraint) {
    types_->setCurrentIndex(-1);
    subgroups_.clear();
    while (subgroupBox_->count() > 1)
        subgroupBox_->removeItem(1);
    constraint_ = closed(constraint);
    showConstraint();
}

void SymmetryEditorDialog::setConstraint(const SymmetryConstraint &constraint) {
    if (!busy_)
        editManually(constraint);
}

void SymmetryEditorDialog::toggle(const SymmetryButton &button, bool on) {
    const auto bit = std::uint64_t{1} << button.symmetry;
    if (on) {
        auto next = constraint_;
        next.symmetries |= bit;
        editManually(next);
        return;
    }
    // Rebuild from what is left; if the others imply this symmetry again, the
    // original clears everything.
    SymmetryConstraint rest{constraint_.symmetries & ~bit, constraint_.antisymmetries};
    if (closed(rest).symmetries & bit)
        rest = {};
    editManually(rest);
}

void SymmetryEditorDialog::showConstraint() {
    for (const auto &entry : buttons_) {
        const bool symmetric = constraint_.symmetries >> entry.symmetry & 1;
        const bool anti = constraint_.antisymmetries >> entry.symmetry & 1;
        entry.widget->setChecked(symmetric);
        entry.widget->setStyleSheet(QString("QToolButton { padding:2px; border:2px solid %1; border-radius:4px; "
                                            "background:%2; }")
                                        .arg(anti ? "#d9534f" : symmetric ? "#2f7de1" : "transparent",
                                             symmetric ? "rgba(47,125,225,70)" : "transparent"));
    }
    selfInverse_->setChecked(constraint_.antisymmetries & 1);
    const int type = types_->currentIndex();
    typeInfo_->setText(type < 0 ? QString{}
                                : trUi("对称数 %1 · 魔方数 %2", "Symmetries: %1 · Cubes: %2")
                                      .arg(std::popcount(symmetry_types()[std::size_t(type)].mask))
                                      .arg(qstr(symmetry_types()[std::size_t(type)].cube_count)));
}

void SymmetryEditorDialog::setBusy(bool busy) {
    busy_ = busy;
    for (auto *widget : std::initializer_list<QWidget *>{types_, subgroupBox_, selfInverse_, exactSymmetry_,
                                                         exactAntisymmetry_, noSelfInverse_, isomorphic_, findGenerators_,
                                                         part_, limit_, clear_})
        widget->setEnabled(!busy);
    continuous_->setEnabled(!busy && part_->currentIndex() == 0);
    for (auto *box : colors_)
        box->setEnabled(!busy);
    for (const auto &entry : buttons_)
        entry.widget->setEnabled(!busy);
    start_->setText(busy ? trUi("停止搜索", "Stop Search") : trUi("开始搜索", "Start Search"));
}

void SymmetryEditorDialog::stopSearch() {
    if (!busy_)
        return;
    worker_.request_stop();
    setStatus(UiText("正在停止搜索…", "Stopping search…"));
}

void SymmetryEditorDialog::startSearch() {
    if (busy_)
        return;
    if (constraint_ == SymmetryConstraint{}) {
        setStatus(UiText("请先选择至少一种对称或反对称。", "Select at least one symmetry or antisymmetry first."));
        return;
    }
    if (std::none_of(colors_.begin(), colors_.end(), [](auto *box) { return box->isChecked(); }))
        colors_[0]->setChecked(true);
    SymmetrySearchRequest request;
    request.constraint = constraint_;
    request.exact_symmetries = exactSymmetry_->isChecked();
    request.exact_antisymmetries = exactAntisymmetry_->isChecked();
    request.exclude_self_inverse = noSelfInverse_->isChecked();
    request.allow_isomorphic = isomorphic_->isChecked();
    request.isomorphic_includes_inverse = isoIncludeInverse_;
    const int part = part_->currentIndex();
    request.part = part == 0 ? CubePart::All : part % 2 ? CubePart::Edges : CubePart::Corners;
    request.odd = part > 2;
    request.continuous = part == 0 && continuous_->isChecked();
    for (int n = 0; n < 6; ++n)
        request.color_counts[n] = colors_[n]->isChecked();
    request.max_results = std::uint64_t(limit_->value());
    const bool generators = findGenerators_->isChecked();
    // A partial pattern shows only its own pieces.
    const auto shown = request.part;
    const auto generation = ++generation_;
    if (worker_.joinable())
        worker_.join();
    setBusy(true);
    setStatus(UiText("正在搜索…", "Searching…"));
    worker_ = std::jthread([this, request, generators, shown, generation](std::stop_token stop) {
        const auto post = [this, generation](std::function<void()> fn) {
            QMetaObject::invokeMethod(
                this, [this, generation, fn = std::move(fn)] { if (generation == generation_) fn(); }, Qt::QueuedConnection);
        };
        QString error;
        SymmetrySearchReport report;
        try {
            report = search_symmetric_cubes(
                request,
                [&](const CubeState &cube) {
                    // The window adds rows slower than the search finds cubes.
                    while (undelivered_.load() > 100 && !stop.stop_requested())
                        std::this_thread::sleep_for(std::chrono::milliseconds(2));
                    ++undelivered_;
                    QMetaObject::invokeMethod(
                        this,
                        [this, generation, cube, shown, generators] {
                            --undelivered_;
                            if (generation == generation_)
                                host_.addCube(cube, shown, generators);
                        },
                        Qt::QueuedConnection);
                },
                [&](const SymmetrySearchReport &p) {
                    post([this, p] {
                        setStatus(UiText("已找到 %1 个魔方 · %2 秒", "Found %1 cube(s) · %2 s")
                                             .arg(p.results)
                                             .arg(p.elapsed.count() / 1000.0, 0, 'f', 1));
                    });
                },
                stop);
        } catch (const std::exception &e) {
            error = QString::fromUtf8(e.what());
        }
        post([this, report, error] {
            if (worker_.joinable())
                worker_.join();
            setBusy(false);
            const auto text = !error.isEmpty() ? UiText(error)
                              : report.stop == SymmetrySearchStop::Cancelled
                                  ? UiText("已停止：共 %1 个魔方。", "Stopped: %1 cube(s).").arg(report.results)
                              : report.stop == SymmetrySearchStop::ResultLimit
                                  ? UiText("已达到结果上限：%1 个魔方。", "Reached max results: %1 cube(s).").arg(report.results)
                                  : UiText("搜索完成：共 %1 个魔方。", "Completed: %1 cube(s).").arg(report.results);
            setStatus(text);
            if (closePending_)
                close();
        });
    });
}

void SymmetryEditorDialog::closeEvent(QCloseEvent *event) {
    if (busy_) {
        closePending_ = true;
        stopSearch();
        event->ignore();
        return;
    }
    closePending_ = false;
    event->accept();
}
