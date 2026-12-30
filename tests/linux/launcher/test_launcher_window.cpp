// The window: nothing starts before the disclaimer, and no probe on a game that does not allow it.
// Nearest existing test: test_gui_helpers. It tests the Win32 interface and is built only on Windows.
#include "window_fixture.hpp"

#include "linux/launcher/process_dialog.hpp"

using namespace launcher_test;

class LauncherWindowTest : public WindowTest {
    Q_OBJECT

private slots:
    void nothing_starts_before_the_disclaimer() {
        qputenv("FAKE_DISCLAIMER", "DISCLAIMER: Stuttometer is provided as is, without warranty of any kind. You are responsible for how you\n"
                "use it, with your own games and accounts. The authors are not liable for bans, suspended accounts, lost\ndata or any other damage.");
        open(false);
        QTRY_VERIFY(label(*window_, "disclaimer_text").contains("without warranty"));
        for (const char* risk : {"risk_probe", "risk_check", "risk_mangohud"}) {
            QVERIFY(label(*window_, risk).contains("anti-cheat") && find<QLabel>(*window_, risk)->isVisible());
        }
        QVERIFY(label(*window_, "disclaimer_title").contains("banned"));
        QVERIFY(!find<QPushButton>(*window_, "accept_disclaimer")->isEnabled());
        QVERIFY(!find<QListWidget>(*window_, "games")->isVisible());
        save_image(*window_, "1-disclaimer");
        CaptureRequest request;
        request.process_name = "x";
        request.report_folder = dir_->path() + "/reports";
        window_->start_capture(request, "x");
        QTest::qWait(100);
        QVERIFY(!QFile::exists(dir_->path() + "/log") && !QFile::exists(request.report_folder));
    }

    void the_disclaimer_is_remembered_until_it_changes() {
        open(true);
        click(*window_, "show_disclaimer");
        QVERIFY(find<QLabel>(*window_, "disclaimer_text")->isVisible() && !find<QCheckBox>(*window_, "agree")->isVisible());
        click(*window_, "close_disclaimer");
        QVERIFY(find<QListWidget>(*window_, "games")->isVisible());
        save_image(*window_, "nothing-chosen");
        open(false);
        QTRY_VERIFY(find<QListWidget>(*window_, "games")->isVisible());
        qputenv("FAKE_DISCLAIMER", "DISCLAIMER: another text.");
        open(false);
        QTRY_VERIFY(find<QCheckBox>(*window_, "agree")->isVisible());
        QVERIFY(!find<QListWidget>(*window_, "games")->isVisible());
    }

    void nothing_can_be_accepted_without_the_text() {
        qputenv("FAKE_DISCLAIMER", "none");
        open(false);
        QTRY_COMPARE(label(*window_, "disclaimer_detail"), say(text::DISCLAIMER_MISSING));
        QVERIFY(!find<QCheckBox>(*window_, "agree")->isVisible() && !find<QPushButton>(*window_, "accept_disclaimer")->isVisible());
    }

    // Not that of the theme, which may be missing: the late frame in the middle has its colour at every size.
    void has_an_icon_of_its_own() {
        open(false);
        for (const int size : {16, 32, 64, 128}) {
            const QImage image = window_->windowIcon().pixmap(size, size).toImage();
            QCOMPARE(image.size(), QSize(size, size));
            const QColor late = image.pixelColor(size / 2, size / 2), corner = image.pixelColor(0, 0);
            QVERIFY2(late.red() > 200 && late.green() > 120 && late.blue() < 120, qPrintable(late.name()));
            QCOMPARE(corner.alpha(), 0);
        }
    }

    void the_probe_is_offered_only_when_allowed() {
        open(true);
        select("Alpha Quest");
        auto* probe = find<QRadioButton>(*window_, "mode_probe");
        QVERIFY(probe->isEnabled() && probe->isChecked());
        QVERIFY(label(*window_, "verdict_detail").contains("does not mean"));

        select("Beta Arena");
        QVERIFY(!probe->isEnabled());
        QTest::mouseClick(probe, Qt::LeftButton);
        QVERIFY(!probe->isChecked() && find<QRadioButton>(*window_, "mode_mangohud")->isChecked());
        QVERIFY(label(*window_, "verdict_title").contains("BattlEye"));
        QVERIFY(label(*window_, "verdict_message").contains("Anti-cheat found: BattlEye"));
        QVERIFY(find<QWidget>(*window_, "mangohud_steps")->isVisible());
        QTRY_COMPARE(find<QListWidget>(*window_, "games")->item(2)->data(Qt::UserRole).toString(), say(text::SHORT_UNDETERMINED));
        save_image(*window_, "3-blocked-game");

        select("Gamma Doubt");
        QVERIFY(!probe->isEnabled() && !probe->isChecked());
        QCOMPARE(label(*window_, "verdict_title"), QStringLiteral("Gamma Doubt could not be checked"));
        QVERIFY(label(*window_, "verdict_message").contains("cannot be read"));
        save_image(*window_, "4-unchecked-game");
        select("Alpha Quest");
        QVERIFY(probe->isEnabled() && probe->isChecked());
        save_image(*window_, "2-allowed-game");
    }

    // Even when somebody turns the disabled button on, the second barrier holds.
    void a_forced_choice_is_refused() {
        open(true);
        select("Beta Arena");
        auto* probe = find<QRadioButton>(*window_, "mode_probe");
        probe->setEnabled(true);
        probe->setChecked(true);
        click(*window_, "start_capture");
        QCOMPARE(label(*window_, "problem"), say(text::REFUSED_PROBE));
        QVERIFY(!QFile::exists(dir_->path() + "/log"));
    }

    void nothing_starts_while_the_check_runs() {
        add_game(dir_->path(), "05", "Aaa Slow", "hang");
        open(true);
        find<QListWidget>(*window_, "games")->setCurrentRow(0);
        QCOMPARE(label(*window_, "verdict_title"), QStringLiteral("Checking Aaa Slow for an anti-cheat"));
        QVERIFY(!find<QPushButton>(*window_, "start_capture")->isEnabled() && !find<QRadioButton>(*window_, "mode_probe")->isEnabled());
    }

    void shows_what_to_do_without_games() {
        QVERIFY(QDir(dir_->path() + "/.local").removeRecursively());
        open(false);
        QTRY_VERIFY(find<QCheckBox>(*window_, "agree")->isVisible());
        find<QCheckBox>(*window_, "agree")->click();
        click(*window_, "accept_disclaimer");
        QCOMPARE(label(*window_, "verdict_title"), say(text::GAMES_EMPTY));
        QVERIFY(find<QPushButton>(*window_, "first_folder")->isVisible() && find<QPushButton>(*window_, "first_process")->isVisible());
        QVERIFY(!find<QListWidget>(*window_, "games")->isVisible() && !find<QPushButton>(*window_, "start_capture")->isVisible());
        save_image(*window_, "9-no-games");
        window_->setup_page().add_folder(add_game(dir_->path(), "40", "Found Later", "none"));
        QTRY_VERIFY(find<QPushButton>(*window_, "start_capture")->isEnabled());
        QVERIFY(find<QListWidget>(*window_, "games")->isVisible() && !find<QPushButton>(*window_, "first_folder")->isVisible());
    }

    void lists_own_programs() {
        const auto programs = list_own_programs();
        QVERIFY(std::none_of(programs.begin(), programs.end(), [](const auto& item) { return item.pid == ::getpid() || item.name.isEmpty(); }));
        ProcessDialog dialog({{1, "Game.exe"}, {2, "other"}});
        QVERIFY(!dialog.chosen());
        find<QListWidget>(dialog, "processes")->setCurrentRow(1);
        QCOMPARE(dialog.chosen()->pid, 2);
        dialog.show();
        save_image(dialog, "process-dialog");
        find<QLineEdit>(dialog, "process_filter")->setText("game");
        QVERIFY(!dialog.chosen() && !find<QLabel>(dialog, "no_match")->isVisible());  // what is hidden is not chosen
        find<QLineEdit>(dialog, "process_filter")->setText("nothing");
        QVERIFY(find<QLabel>(dialog, "no_match")->isVisible());
    }

    void names_are_never_markup() {
        open(true);
        for (const QLabel* item : window_->findChildren<QLabel*>()) QCOMPARE(item->textFormat(), Qt::PlainText);
    }
};

QTEST_MAIN(LauncherWindowTest)
#include "test_launcher_window.moc"
