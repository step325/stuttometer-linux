#pragma once

// Images of a window in the light and in the dark theme of KDE, changed while it is open.

#include <QtTest>

#include <QApplication>
#include <QPalette>
#include <QWidget>

namespace launcher_test {

struct Theme {
    const char* name;
    QColor window, text, base, alternate, button, highlight, highlighted_text;
};

inline const Theme LIGHT{"light", 0xEFF0F1, 0x232629, 0xFFFFFF, 0xF7F7F7, 0xFCFCFC, 0x3DAEE9, 0xFFFFFF};
inline const Theme DARK{"dark", 0x202326, 0xFCFCFC, 0x141618, 0x1D1F22, 0x292C30, 0x3DAEE9, 0xFCFCFC};

inline QPalette palette_of(const Theme& theme) {
    QPalette palette(theme.button, theme.window);
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText}) {
        palette.setColor(role, theme.text);
        QColor faded = theme.text;
        faded.setAlphaF(0.45F);
        palette.setColor(QPalette::Disabled, role, faded);
    }
    palette.setColor(QPalette::Base, theme.base);
    palette.setColor(QPalette::AlternateBase, theme.alternate);
    palette.setColor(QPalette::Highlight, theme.highlight);
    palette.setColor(QPalette::HighlightedText, theme.highlighted_text);
    return palette;
}

// Only with STT_LAUNCHER_SHOTS=DIR.
inline void save_image(QWidget& window, const QString& name) {
    const QString folder = qEnvironmentVariable("STT_LAUNCHER_SHOTS");
    if (folder.isEmpty()) return;
    const QPalette before = QApplication::palette();
    for (const Theme& theme : {LIGHT, DARK}) {
        QApplication::setPalette(palette_of(theme));
        QTest::qWait(60);
        QVERIFY(window.grab().save(folder + "/" + name + "-" + theme.name + ".png"));
    }
    QApplication::setPalette(before);
}

} // namespace launcher_test
