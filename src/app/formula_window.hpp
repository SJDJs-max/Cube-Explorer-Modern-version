#pragma once

#include "app_common.hpp"

// Original Maneuver Window workflow: collect locally, explicitly add to main.
class FormulaWindow final : public QDialog {
    PatternState input_;
    bool generate_ = false, keepBottom_ = false;
    UiText startNote_; // shown above every search, e.g. how the cube was turned beforehand
    std::function<void(ResultData)> sink_;
    std::jthread worker_;
    std::atomic<bool> stopping_{false};
    bool busy_ = false, closePending_ = false;
    std::uint64_t generation_ = 0;
    std::vector<ResultData> results_;
    std::vector<QWidget *> settings_;
    std::array<QCheckBox *, 18> moveBoxes_{};
    std::array<std::array<bool, 3>, 18> movePowerEnabled_{};
    std::array<int, 18> maxSymbolUses_{};
    std::array<QCheckBox *, 3> powerBoxes_{}, categoryBoxes_{};
    QSpinBox *minimum_ = nullptr, *maximum_ = nullptr, *resultLimit_ = nullptr, *timeLimit_ = nullptr,
             *maxRotations_ = nullptr;
    QDoubleSpinBox *nodes_ = nullptr;
    QCheckBox *modU_ = nullptr, *symmetry_ = nullptr, *dedup_ = nullptr, *triples_ = nullptr,
              *memoize_ = nullptr, *rotationQuotient_ = nullptr;
    QComboBox *heuristic_ = nullptr, *preRotation_ = nullptr;
    QLabel *preRotLabel_ = nullptr;
    QPushButton *fineMovesBtn_ = nullptr;
    QLabel *mccSortLabel_ = nullptr, *mccParamsLabel_ = nullptr;
    QComboBox *mccSort_ = nullptr;
    QPushButton *mccParamsBtn_ = nullptr;
    bool mccIgnoreAuf_ = true;
    MccParams mccParams_{};
    std::chrono::steady_clock::time_point lastLiveSort_{};
    QPlainTextEdit *output_ = nullptr;
    QPushButton *start_ = nullptr, *clear_ = nullptr, *add_ = nullptr;
    QGroupBox *moveGroup_ = nullptr;
    QToolButton *fold_ = nullptr;
    QLabel *powersLabel_ = nullptr;
    QLabel *minLabel_ = nullptr, *maxLabel_ = nullptr, *resLabel_ = nullptr, *timeLabel_ = nullptr,
           *nodesLabel_ = nullptr, *heurLabel_ = nullptr, *maxRotLabel_ = nullptr;
    UiText statusText_, statisticsText_;
    // Latest search progress, for the compact status line (full text in its tooltip).
    int progressDepth_ = -1;
    double progressSeconds_ = 0.0;
    UiText preambleText_, epilogueText_;
    std::vector<UiText> log_; // messages between the results, for a change of language
    QLabel *copyToast_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    std::array<QColor, 7> faceColors_{};
    bool hasFaceColors_ = false;
    QTimer *copyToastTimer_ = nullptr;
    std::optional<PatternReport> lastReport_;
    double uiScale_ = 1.0;
    bool scaling_ = false;
    struct LayoutMetrics { QLayout* layout; QMargins margins; int spacing; int horizontal; int vertical; };
    std::vector<LayoutMetrics> layoutMetrics_;

    QSpinBox *spin(QFormLayout *, QLabel *&, const QString &, int, int, int);
    void refreshControls();
    void updateMoveBoxDecoration(int symbolIndex);
    void showMoveContextMenu(int symbolIndex, const QPoint &globalPos);
    void showFineMovesDialog();
    void showMccParamsDialog();
    void recomputeAllMcc();
    std::vector<std::size_t> displayOrder() const;
    QString formatResultLine(const ResultData &data) const;
    void rebuildOutput();
    void updateButtonIcons();
    void showCopyToast(const QString &text);
    void configureState(bool);
    void setStatus(UiText);
    void translateOutput();
    void updateStatusLine();
    void updateModuloFaceHint();
    void copyAllFormulas();
    static bool isResultLine(const QString &line);
    void updateHoverLine(const QPoint &viewportPos);
    int hoveredBlock_ = -1;
    double bestMcc_ = std::numeric_limits<double>::infinity();
    void score(ResultData &);
    void appendResults(std::vector<ResultData>);
    void appendMessage(const UiText&);
    void finish(std::uint64_t, UiText, std::optional<PatternReport> = std::nullopt);
    bool postAndWait(std::uint64_t, std::stop_token, std::function<void()>);
    template <class Action> void post(std::uint64_t generation, Action action) {
        QMetaObject::invokeMethod(
            this,
            [this, generation, action = std::move(action)]() mutable {
                if (generation == generation_)
                    action();
            },
            Qt::QueuedConnection);
    }

  protected:
    void closeEvent(QCloseEvent *) override;
    void reject() override;
    void resizeEvent(QResizeEvent*) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

  public:
    std::function<void(bool)> onBusy;
    std::function<void()> onFinished;
    FormulaWindow(PatternState, bool generate, std::function<void(ResultData)> sink,
                  QWidget *parent = nullptr);
    ~FormulaWindow() override;
    [[nodiscard]] bool busy() const {
        return busy_;
    }
    [[nodiscard]] QString startText() const;
    [[nodiscard]] int resultCount() const {
        return static_cast<int>(results_.size());
    }
    [[nodiscard]] bool shows(const PatternState &input, bool generate) const {
        return input_ == input && generate_ == generate;
    }
    void startSearch();
    void stopSearch();
    void setUiScale(double);
    [[nodiscard]] double uiScale() const { return uiScale_; }
    [[nodiscard]] PatternRequest request() const;
    [[nodiscard]] const std::optional<PatternReport>& lastReport() const { return lastReport_; }
    void smokeConfigure(PatternState, int maximum);
    void setModuloU(bool enabled);
    void setPreRotationMode(PatternPreRotation mode);
    void setPreRotateY(bool enabled);
    // For Cross: the bottom color ends on D whatever pre-rotation is chosen.
    void setKeepBottom(bool keep) { keepBottom_ = keep; }
    void setStartNote(UiText note);
    void setMovePowerEnabled(int symbolIndex, int powerIndex, bool enabled);
    void setMaxSymbolUses(int symbolIndex, int limit);
    void setMaxRotations(int limit);
    void setMccSortMode(int mode);
    // Sticker palette (URFDLB + gray) used to show the free modulo-U face.
    void setFaceColors(const std::array<QColor, 7> &colors);
    [[nodiscard]] QString statusLineText() const;
    // Result line under an output-viewport position: its index, or -1.
    [[nodiscard]] int resultIndexAt(const QPoint &viewportPos) const;
    // Sends one result to the main window (context menu "add only this").
    void addSingleResult(int index);
    QString statusLineFullText() const;
    void retranslateUi();
    void refreshAppearance();
    void clearResults();
    // Deliberately copies all buffered results on every click, like BAddClick.
    void addResults();
};
