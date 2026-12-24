#pragma once

// The window of the launcher in the home of the test, used like a person does.

#include "e2e_fixture.hpp"

#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QTableWidget>

#include "linux/launcher/main_window.hpp"
#include "linux/launcher/strings.hpp"
#include "linux/launcher/verdict_texts.hpp"

namespace e2e {

using namespace stuttometer::launcher;

class WindowEndToEnd : public QObject {
    Q_OBJECT

protected:
    std::unique_ptr<MainWindow> window_;
    const QString home_ = QDir::homePath(), games_ = home_ + "/.local/share/Steam/steamapps/common";
    const QString out_ = qEnvironmentVariable("VM_OUT") + "/launcher";

    template <typename Widget>
    Widget* find(const char* name) const {
        auto* widget = window_->findChild<Widget*>(QLatin1String(name));
        if (widget == nullptr) qFatal("no widget %s", name);
        return widget;
    }
    QString label(const char* name) const { return find<QLabel>(name)->text(); }
    void click(const char* name) const { QTest::mouseClick(find<QPushButton>(name), Qt::LeftButton); }
    bool says(const char* words) const { return find<QPlainTextEdit>("output")->toPlainText().contains(QLatin1String(words)); }
    int stutters() const { return find<QTableWidget>("reports")->rowCount(); }
    QStringList reports() const { return QDir(home_ + "/stuttometer-reports").entryList({"stutto_report_*.json"}, QDir::Files); }
    void save_image(const char* name) const { window_->grab().save(out_ + "/" + name + ".png"); }

    void choose(const QString& name, Sign sign) {
        auto* games = find<QListWidget>("games");
        const auto items = games->findItems(name, Qt::MatchExactly);
        QCOMPARE(items.size(), 1);
        games->setCurrentItem(items.front());
        QTRY_VERIFY_WITH_TIMEOUT(find<QPushButton>("start_capture")->isEnabled(), 20'000);
        QCOMPARE(int(find<SignBand>("verdict_band")->sign()), int(sign));
        QCOMPARE(find<QComboBox>("process_name")->currentText(), QStringLiteral("fake_game"));
    }

    // The same bytes in every process. Read before the capture starts, which is quick to find a new game.
    QByteArray clean_code(const QString& name) const {
        const Game game(games_ + "/" + name, {"--duration-s", "1"}, out_ + "/unused.json");
        const bool is_ready = QTest::qWaitFor([&] { return game.is_paused(); });
        const QByteArray code = is_ready ? game.graphics_code() : QByteArray();
        if (code.size() < 4096) qFatal("the graphics code of the game cannot be read");
        return code;
    }

    void start() {
        click("start_capture");
        QTRY_COMPARE_WITH_TIMEOUT(label("capture_title"), say(text::STATE_RUNNING), 30'000);
        QTRY_COMPARE_WITH_TIMEOUT(processes("stuttometer").size(), 1, 5'000);
        // Root is given back: from here on the user may send it a signal.
        const qint64 capture = processes("stuttometer").front();
        const QByteArray user = QByteArray::number(::getuid());
        QTRY_COMPARE(status_of(capture, "Uid"), QByteArray(user + " " + user + " " + user + " " + user));
        QCOMPARE(status_of(capture, "CapEff"), QByteArray("0000000000000000"));
    }

    void stop() {
        QElapsedTimer clock;
        clock.start();
        click("stop_capture");
        QTRY_COMPARE_WITH_TIMEOUT(label("capture_title"), say(text::END_NORMAL), 8'000);
        qInfo("stopped after %lld ms", static_cast<long long>(clock.elapsed()));
        QVERIFY(is_capture_gone());
        QVERIFY(says("Done."));
    }

private slots:
    void initTestCase() {
        QVERIFY(::getuid() != 0);
        QVERIFY(QDir().mkpath(out_));
    }

    // Nothing is replaced: the programs are those that the launcher itself would find.
    void init() {
        const LauncherSettings settings = LauncherSettings::for_this_user("/proc/self/exe");
        QCOMPARE(settings.programs.capture, QStringLiteral("/payload/bin/stuttometer"));
        QCOMPARE(settings.programs.starter.program, QStringLiteral("/usr/bin/pkexec"));
        QDir(home_ + "/stuttometer-reports").removeRecursively();
        QFile::remove(settings.settings_file);
        window_ = std::make_unique<MainWindow>(settings);
        window_->show();
        QTRY_VERIFY_WITH_TIMEOUT(find<QCheckBox>("agree")->isVisible(), 20'000);
        QVERIFY(label("disclaimer_text").contains("without warranty"));
        find<QCheckBox>("agree")->click();
        click("accept_disclaimer");
        QTRY_VERIFY(find<QListWidget>("games")->isVisible());
    }

    void cleanup() {
        QFile log(out_ + "/" + QTest::currentTestFunction() + ".log");
        if (window_ && log.open(QIODevice::WriteOnly)) log.write(find<QPlainTextEdit>("output")->toPlainText().toUtf8());
        window_.reset();
        QTRY_VERIFY(is_capture_gone());
    }
};

} // namespace e2e
