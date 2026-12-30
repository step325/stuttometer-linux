#pragma once

// The window on a temporary home with three games, for the tests that use it like a person.
// With STT_LAUNCHER_SHOTS=DIR the pages are saved there as images, to be looked at.

#include "launcher_fixture.hpp"
#include "theme_shots.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QTableWidget>

#include "linux/launcher/main_window.hpp"
#include "linux/launcher/strings.hpp"

namespace launcher_test {

using namespace stuttometer::launcher;

template <typename Widget>
Widget* find(const QWidget& window, const char* name) {
    auto* widget = window.findChild<Widget*>(QLatin1String(name));
    if (widget == nullptr) qFatal("no widget %s", name);
    return widget;
}

inline QString label(const QWidget& window, const char* name) { return find<QLabel>(window, name)->text(); }
inline void click(const QWidget& window, const char* name) { QTest::mouseClick(find<QPushButton>(window, name), Qt::LeftButton); }

class WindowTest : public QObject {
    Q_OBJECT

protected:
    std::unique_ptr<QTemporaryDir> dir_;
    std::unique_ptr<MainWindow> window_;

    QString program_;  // the capture program of the next window
    bool has_nvidia_driver_{true};

    LauncherSettings settings() const { return {{program_, fake_programs().starter}, dir_->path(), dir_->path() + "/launcher.conf", has_nvidia_driver_}; }

    void open(bool accept) {
        window_ = std::make_unique<MainWindow>(settings());
        window_->show();
        if (!accept) return;
        QTRY_VERIFY(find<QCheckBox>(*window_, "agree")->isVisible());
        find<QCheckBox>(*window_, "agree")->click();
        click(*window_, "accept_disclaimer");
        QTRY_VERIFY(find<QListWidget>(*window_, "games")->isVisible());
    }

    void select(const QString& name) {
        auto* games = find<QListWidget>(*window_, "games");
        const auto items = games->findItems(name, Qt::MatchExactly);
        QCOMPARE(items.size(), 1);
        games->setCurrentItem(items.front());
        QTRY_VERIFY(find<QPushButton>(*window_, "start_capture")->isEnabled());
    }

private slots:
    void init() {
        clear_fake_settings();
        program_ = fake_programs().capture;
        has_nvidia_driver_ = true;
        dir_ = std::make_unique<QTemporaryDir>();
        add_game(dir_->path(), "10", "Alpha Quest", "none");
        add_game(dir_->path(), "20", "Beta Arena", "anti_cheat");
        add_game(dir_->path(), "30", "Gamma Doubt", "undetermined");
        qputenv("FAKE_LOG", (dir_->path() + "/log").toUtf8());
    }
    void cleanup() { window_.reset(); }
};

} // namespace launcher_test
