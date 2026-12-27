#include "original_editor_view.hpp"
#include "ui_i18n.hpp"
#include "ui_icons.hpp"

#include <QHBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <algorithm>
#include <cmath>
#include <stdexcept>

OriginalEditorView::OriginalEditorView(QWidget *parent)
    : QWidget(parent), canvas_(new CubeCanvas(false, this)), autoFix_(new QCheckBox(this)),
      brushCaption_(new QLabel(this)), brushSwatch_(new QLabel(this)), viewBar_(new QFrame(this)),
      undoBtn_(new QToolButton(this)), redoBtn_(new QToolButton(this)), resetCamera_(new QToolButton(this)) {
    setObjectName("originalEditorView");
    auto policy = QSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
    setMinimumWidth(375); // 75% of the 500 logical-pixel reference panel.
    resize(sizeHint());

    canvas_->setObjectName("editorCanvas");
    canvas_->setMinimumSize(0, 0);
    canvas_->onSticker = [this](int index, Qt::MouseButton button, Qt::KeyboardModifiers modifiers) {
        if (onSticker)
            onSticker(index, button, modifiers);
    };

    viewBar_->setObjectName("viewSegment");
    auto *barLayout = new QHBoxLayout(viewBar_);
    barLayout->setContentsMargins(2, 2, 2, 2);
    barLayout->setSpacing(2);
    for (int i = 0; i < 3; ++i) {
        auto *btn = new QToolButton(viewBar_);
        btn->setObjectName(QString("viewPill_%1").arg(i));
        btn->setProperty("viewPill", true);
        btn->setCheckable(true);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        connect(btn, &QToolButton::clicked, this, [this, i] {
            setView(i);
            if (onViewChanged)
                onViewChanged(i);
        });
        viewButtons_[i] = btn;
        barLayout->addWidget(btn);
    }
    viewButtons_[0]->setChecked(true);

    undoBtn_->setObjectName("undoButton");
    undoBtn_->setProperty("subtleIcon", true);
    undoBtn_->setCursor(Qt::PointingHandCursor);
    undoBtn_->setEnabled(false);
    connect(undoBtn_, &QToolButton::clicked, this, [this] {
        if (onUndo)
            onUndo();
    });

    redoBtn_->setObjectName("redoButton");
    redoBtn_->setProperty("subtleIcon", true);
    redoBtn_->setCursor(Qt::PointingHandCursor);
    redoBtn_->setEnabled(false);
    connect(redoBtn_, &QToolButton::clicked, this, [this] {
        if (onRedo)
            onRedo();
    });

    resetCamera_->setObjectName("resetCameraButton");
    resetCamera_->setProperty("subtleIcon", true);
    resetCamera_->setCursor(Qt::PointingHandCursor);
    resetCamera_->hide();
    connect(resetCamera_, &QToolButton::clicked, this, [this] { canvas_->resetCamera(); });

    autoFix_->setObjectName("autoFix");
    autoFix_->setChecked(true);
    connect(autoFix_, &QCheckBox::toggled, this, [this](bool enabled) {
        if (onAutoFix)
            onAutoFix(enabled);
    });

    brushCaption_->setObjectName("brushCaption");
    brushCaption_->setAlignment(Qt::AlignCenter);
    brushCaption_->setAttribute(Qt::WA_TransparentForMouseEvents);

    brushSwatch_->setObjectName("brushSwatch");
    brushSwatch_->setCursor(Qt::PointingHandCursor);
    brushSwatch_->installEventFilter(this);

    retranslateUi();
    updateBrush();
    updateIcons();
    arrangeChildren();
}

QSize OriginalEditorView::sizeHint() const {
    return {500, heightForWidth(500)};
}
QSize OriginalEditorView::minimumSizeHint() const {
    return {375, heightForWidth(375)};
}
int OriginalEditorView::heightForWidth(int width) const {
    return static_cast<int>(std::ceil(std::max(0, width) * 234.0 / 332.0));
}

void OriginalEditorView::setFacelets(std::string raw, const std::array<std::int8_t, 6> &centers) {
    canvas_->setFacelets(std::move(raw), centers);
}
void OriginalEditorView::setColors(const std::array<QColor, 7> &colors) {
    canvas_->setColors(colors);
    updateBrush();
}
void OriginalEditorView::setColors(const std::array<QColor, 6> &colors) {
    canvas_->setColors(colors);
    updateBrush();
}
void OriginalEditorView::setDarkMode(bool dark) {
    dark_ = dark;
    canvas_->setDarkMode(dark);
    updateBrush();
    updateIcons();
}
void OriginalEditorView::setView(int view) {
    if (view < 0 || view > 2)
        throw std::invalid_argument("Unknown cube editor view.");
    view_ = view;
    canvas_->setView(view == 0 ? CubeCanvas::View::Classic
                               : view == 1 ? CubeCanvas::View::Net2D : CubeCanvas::View::Cube3D);
    for (int i = 0; i < 3; ++i) {
        const QSignalBlocker blocker(viewButtons_[i]);
        viewButtons_[i]->setChecked(i == view_);
    }
    resetCamera_->setVisible(view_ == 2);
    arrangeChildren();
}
void OriginalEditorView::setBrush(char brush) {
    brush_ = brush;
    updateBrush();
}
void OriginalEditorView::setAutoFix(bool enabled) {
    const QSignalBlocker blocker(autoFix_);
    autoFix_->setChecked(enabled);
}
bool OriginalEditorView::autoFix() const {
    return autoFix_->isChecked();
}
void OriginalEditorView::setUndoRedoEnabled(bool canUndo, bool canRedo) {
    undoBtn_->setEnabled(canUndo);
    redoBtn_->setEnabled(canRedo);
}

void OriginalEditorView::retranslateUi() {
    autoFix_->setText(trUi("自动修正", "Auto-Fix"));
    autoFix_->setToolTip(trUi("按原版规则在左键染色后自动修正魔方颜色。",
                              "Automatically fix sticker conflicts after left-click painting."));
    brushSwatch_->setAccessibleName(trUi("当前画笔颜色", "Current brush color"));
    viewButtons_[0]->setText(trUi("经典", "Classic"));
    viewButtons_[1]->setText("2D");
    viewButtons_[2]->setText("3D");
    undoBtn_->setToolTip(trUi("撤销 (Ctrl+Z)", "Undo (Ctrl+Z)"));
    redoBtn_->setToolTip(trUi("重做 (Ctrl+Y)", "Redo (Ctrl+Y)"));
    resetCamera_->setToolTip(trUi("重置 3D 观察视角", "Reset 3D camera angle"));
    updateBrush();
}

void OriginalEditorView::updateIcons() {
    const double uiScale = std::max(0.75, width() / 500.0);
    const QColor ink = dark_ ? QColor("#9cb0c6") : QColor("#52667a");
    const int px = qRound(14 * uiScale);
    undoBtn_->setIcon(uiIcon(UiIcon::Undo, ink, px));
    undoBtn_->setIconSize(QSize(px, px));
    redoBtn_->setIcon(uiIcon(UiIcon::Redo, ink, px));
    redoBtn_->setIconSize(QSize(px, px));
    resetCamera_->setIcon(uiIcon(UiIcon::ResetCamera, ink, px));
    resetCamera_->setIconSize(QSize(px, px));
}

void OriginalEditorView::updateBrush() {
    const auto index = cube::face_names.find(brush_);
    const auto &color = canvas_->colors()[index == std::string_view::npos ? 6 : index];
    // The caption names the number key that selects this brush.
    brushCaption_->setText(index == std::string_view::npos
                               ? trUi("画笔", "Brush")
                               : trUi("画笔 · %1", "Brush · %1").arg(static_cast<int>(index) + 1));
    const double uiScale = std::max(0.75, width() / 500.0);
    const int radius = std::max(4, qRound(6 * uiScale));
    brushSwatch_->setStyleSheet(QString("QLabel#brushSwatch{background:%1;border:2px solid %2;border-radius:%3px;}"
                                        "QLabel#brushSwatch:hover{border-color:%4;}")
                                    .arg(color.name(), dark_ ? "#7a90a8" : "#64788c")
                                    .arg(radius)
                                    .arg(dark_ ? "#6bb0f2" : "#2568b0"));
    brushSwatch_->setToolTip(
        trUi("当前画笔：%1 面颜色（%2）。点击此处、中心色块或按 1–6 切换画笔；Ctrl＋左键以此颜色仅标朝向。",
             "Active brush: %1 face (%2). Click here, a center sticker or press 1-6 to switch; "
             "Ctrl+Left marks orientation only in this color.")
            .arg(QChar::fromLatin1(brush_), color.name()));
}

void OriginalEditorView::showBrushMenu() {
    QMenu menu(this);
    menu.setObjectName("brushMenu");
    const int px = std::max(12, qRound(16 * std::max(0.75, width() / 500.0)));
    for (int i = 0; i < 6; ++i) {
        const char letter = cube::face_names[i];
        const QColor color = canvas_->colors()[i];
        QPixmap swatch(px * 2, px * 2);
        swatch.setDevicePixelRatio(2);
        swatch.fill(Qt::transparent);
        {
            QPainter painter(&swatch);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(color.darker(135), 1.0));
            painter.setBrush(color);
            painter.drawRoundedRect(QRectF(1, 1, px - 2, px - 2), 3, 3);
        }
        auto *action = menu.addAction(QIcon(swatch), trUi("%1 面颜色", "Face %1 color").arg(QChar::fromLatin1(letter)) +
                                                     QString("\t%1").arg(i + 1));
        action->setCheckable(true);
        action->setChecked(letter == brush_);
        connect(action, &QAction::triggered, this, [this, letter] {
            if (onBrushPicked)
                onBrushPicked(letter);
        });
    }
    menu.exec(brushSwatch_->mapToGlobal(QPoint(0, brushSwatch_->height() + 2)));
}

bool OriginalEditorView::eventFilter(QObject *watched, QEvent *event) {
    if (watched == brushSwatch_ && event->type() == QEvent::MouseButtonRelease &&
        static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        showBrushMenu();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void OriginalEditorView::arrangeChildren() {
    const double scale = width() / 332.0;
    const double uiScale = width() / 500.0;
    const auto px = [uiScale](double value) { return qRound(value * uiScale); };

    autoFix_->setStyleSheet(QString("QCheckBox { font-size:%1px; spacing:%2px; } "
                                    "QCheckBox::indicator { width:%3px; height:%3px; }")
                                .arg(px(14))
                                .arg(px(5))
                                .arg(px(13)));
    brushCaption_->setStyleSheet(
        QString("QLabel { font-size:%1px; color:%2; background:transparent; }")
            .arg(px(11))
            .arg(dark_ ? "#8da1b5" : "#64748b"));
    const auto pillStyle = QString("QToolButton { font-size:%1px; padding:0 %2px; min-height:0; }")
                               .arg(px(12))
                               .arg(px(5));
    for (auto *btn : viewButtons_)
        btn->setStyleSheet(pillStyle);

    const auto area = [scale](int x, int y, int w, int h) {
        return QRect(qRound(x * scale), qRound(y * scale), qRound(w * scale), qRound(h * scale));
    };

    // Top row: inline view switcher + Undo/Redo on top-left, optional 3D camera reset on top-right.
    viewBar_->setGeometry(area(4, 2, 118, 19));
    undoBtn_->setGeometry(area(126, 2, 22, 19));
    redoBtn_->setGeometry(area(150, 2, 22, 19));
    resetCamera_->setGeometry(area(306, 2, 22, 19));
    // Bottom-left: Auto-Fix; Bottom-right: compact brush indicator.
    autoFix_->setGeometry(area(4, 212, 92, 19));
    brushCaption_->setGeometry(area(267, 174, 60, 14));
    brushSwatch_->setGeometry(area(283, 190, 28, 28));

    switch (view_) {
    case 0:
        // Generous breathing room around Classic unfolded cube.
        canvas_->setDrawingMargin(px(8));
        canvas_->setGeometry(area(0, 22, 332, 210));
        break;
    case 1:
        canvas_->setDrawingMargin(px(8));
        canvas_->setGeometry(area(0, 22, 332, 206));
        break;
    case 2:
        // Centered 3D cube with clear margin away from top pill and compact brush.
        canvas_->setDrawingMargin(px(6));
        canvas_->setGeometry(area(26, 20, 280, 210));
        break;
    }
    updateBrush();
    updateIcons();
    viewBar_->raise();
    undoBtn_->raise();
    redoBtn_->raise();
    resetCamera_->raise();
    autoFix_->raise();
    brushCaption_->raise();
    brushSwatch_->raise();
}

void OriginalEditorView::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    const int expectedHeight = heightForWidth(width());
    if (minimumHeight() != expectedHeight || maximumHeight() != expectedHeight)
        setFixedHeight(expectedHeight);
    arrangeChildren();
}
