#pragma once

#include "app_common.hpp"
#include "cube/symmetry.hpp"
#include "cube/template_search.hpp"

class PatternEditorDialog final : public QDialog {
  public:
    using AddCubeCallback = std::function<void(const CubeState &, bool findGenerator)>;

    explicit PatternEditorDialog(AddCubeCallback onAddCube, bool isoIncludeInverse = false,
                                 QWidget *parent = nullptr);
    ~PatternEditorDialog() override;

    void setIsoIncludeInverse(bool value);
    void retranslateUi();
    void stopSearch();
    [[nodiscard]] bool busy() const noexcept {
        return busy_;
    }

  protected:
    void closeEvent(QCloseEvent *event) override;

  private:
    AddCubeCallback onAddCube_;
    bool isoIncludeInverse_ = false;
    bool busy_ = false;
    bool closePending_ = false;
    std::uint8_t activeType_ = 0;
    std::uint64_t generation_ = 0;
    std::jthread worker_;
    std::stop_source stopSource_;

    std::array<FaceTemplate, 5> templates_{};
    std::array<std::array<bool, 5>, 6> allowed_{};

    std::array<QPushButton *, 6> paletteButtons_{};
    std::array<std::array<QPushButton *, 9>, 5> cellButtons_{};
    std::array<std::array<QCheckBox *, 6>, 5> faceChecks_{};
    std::array<QGroupBox *, 5> templateBoxes_{};
    std::array<QPushButton *, 5> clearTemplateBtns_{};
    std::array<QPushButton *, 5> toggleAllFacesBtns_{};

    QLabel *paletteLabel_ = nullptr;
    QLabel *presetLabel_ = nullptr;
    QComboBox *presetCombo_ = nullptr;
    QPushButton *applyPresetBtn_ = nullptr;
    QCheckBox *continuousCheck_ = nullptr;
    QCheckBox *findGenCheck_ = nullptr;
    QCheckBox *skipIsoCheck_ = nullptr;
    QLabel *maxResLabel_ = nullptr;
    QSpinBox *maxResultsSpin_ = nullptr;
    QPushButton *startBtn_ = nullptr;
    QPushButton *clearAllBtn_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    UiText statusText_;

    void setStatus(UiText status);
    void paintCell(int tpl, int cell, std::uint8_t type);
    void refreshCells();
    void applyPreset(int index);
    void clearAllTemplates();
    void startSearch();
    void setBusy(bool value);
    void updatePaletteStyles();
};
