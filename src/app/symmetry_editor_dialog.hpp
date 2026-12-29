#pragma once

#include "app_common.hpp"
#include "cube/symmetry_search.hpp"

// The original "Symmetry Editor" page: choose symmetries and antisymmetries,
// enumerate every cube that has them, or apply a symmetry to selected cubes.
class SymmetryEditorDialog final : public QDialog {
  public:
    struct Host {
        std::function<void(const CubeState &, CubePart, bool findGenerator)> addCube;
        std::function<bool()> hasSelection;
        std::function<void(int symmetry)> applyToSelection;
    };
    SymmetryEditorDialog(Host host, bool isoIncludeInverse, QWidget *parent = nullptr);
    ~SymmetryEditorDialog() override;

    void setIsoIncludeInverse(bool value) { isoIncludeInverse_ = value; }
    // "Transfer Symmetry to Symmetry Editor".
    void setConstraint(const SymmetryConstraint &constraint);
    [[nodiscard]] const SymmetryConstraint &constraint() const { return constraint_; }
    [[nodiscard]] bool busy() const noexcept { return busy_; }
    void stopSearch();
    void retranslateUi();

  protected:
    void closeEvent(QCloseEvent *event) override;

  private:
    struct SymmetryButton {
        int symmetry;
        const char *picture, *zh, *en;
        QToolButton *widget = nullptr;
    };
    Host host_;
    bool isoIncludeInverse_ = false, busy_ = false, closePending_ = false;
    std::uint64_t generation_ = 0;
    std::atomic<int> undelivered_{0};
    std::jthread worker_;
    SymmetryConstraint constraint_;
    std::vector<SymmetrySubgroup> subgroups_;
    std::vector<SymmetryButton> buttons_;

    QLabel *typeLabel_, *subgroupLabel_, *typeInfo_, *partLabel_, *colorsLabel_, *limitLabel_, *status_;
    QGroupBox *current_, *options_;
    QComboBox *types_, *subgroupBox_, *part_;
    std::array<QCheckBox *, 6> colors_{};
    QCheckBox *selfInverse_, *exactSymmetry_, *exactAntisymmetry_, *noSelfInverse_, *continuous_, *isomorphic_,
        *findGenerators_;
    QSpinBox *limit_;
    QPushButton *clear_, *start_;
    UiText statusText_;

    void setStatus(UiText status);
    void selectType();
    void toggle(const SymmetryButton &button, bool on);
    void editManually(SymmetryConstraint constraint);
    void showConstraint();
    void startSearch();
    void setBusy(bool busy);
};
