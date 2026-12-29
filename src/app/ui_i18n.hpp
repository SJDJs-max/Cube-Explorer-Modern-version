#pragma once
#include <QApplication>
#include <QString>
#include <atomic>
#include <string>

// Search workers format their status too, so the flag is readable anywhere.
inline std::atomic<bool> &uiEnglishFlag() {
    static std::atomic<bool> english{false};
    return english;
}

inline bool uiEnglish() {
    return uiEnglishFlag().load(std::memory_order_relaxed);
}

inline void setUiEnglish(bool english) {
    uiEnglishFlag().store(english, std::memory_order_relaxed);
}

inline QString trUi(const char *zh, const char *en) {
    return uiEnglish() ? QString::fromUtf8(en) : QString::fromUtf8(zh);
}

// The same for exception messages.
inline std::string trText(const char *zh, const char *en) {
    return uiEnglish() ? en : zh;
}

// A message that stays on screen and follows a later change of language.
struct UiText {
    QString zh, en;
    UiText() = default;
    UiText(const char *chinese, const char *english)
        : zh(QString::fromUtf8(chinese)), en(QString::fromUtf8(english)) {}
    UiText(QString chinese, QString english) : zh(std::move(chinese)), en(std::move(english)) {}
    explicit UiText(const QString &both) : zh(both), en(both) {}
    [[nodiscard]] const QString &text() const { return uiEnglish() ? en : zh; }
    [[nodiscard]] bool isEmpty() const { return text().isEmpty(); }
    void clear() { *this = {}; }
    template <class... Args> [[nodiscard]] UiText arg(const Args &...args) const {
        return {zh.arg(args...), en.arg(args...)};
    }
    UiText &operator+=(const UiText &other) {
        zh += other.zh;
        en += other.en;
        return *this;
    }
    friend UiText operator+(UiText a, const UiText &b) { return a += b; }
    friend UiText operator+(UiText a, const QString &b) { return a += UiText(b); }
};
