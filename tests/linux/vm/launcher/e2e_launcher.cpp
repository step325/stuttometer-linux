// End to end, in the test VM and as a normal user: the real window starts the real stuttometer on a fake game, through
// a stand-in for pkexec. HOME holds a Steam library with three games; guest_launcher.sh makes it.
// Nearest existing test: test_launcher_flow. It has the same window with a fake stuttometer, so it cannot tell whether
// the signal to stop arrives after the change of user, nor whether a probe is really absent.
#include "e2e_window.hpp"

using namespace e2e;

class LauncherEndToEnd : public WindowEndToEnd {
    Q_OBJECT

private slots:
    void captures_with_the_probe() {
        choose("Open Game", Sign::OPEN);
        QVERIFY(find<QRadioButton>("mode_probe")->isChecked());
        const QByteArray clean = clean_code("Open Game");
        start();
        Game game(games_ + "/Open Game", {"--duration-s", "14", "--stall", "stall-sleep@2000:100", "--stall", "stall-sleep@4000:150",
                                          "--stall", "stall-sleep@6000:120"}, out_ + "/probe_truth.json");
        QTRY_VERIFY(game.is_paused());
        QTRY_VERIFY_WITH_TIMEOUT(says("Watching the frames"), 20'000);
        QTRY_VERIFY(probes_between(clean, game.graphics_code()) >= 1);
        game.play();
        QTRY_VERIFY_WITH_TIMEOUT(stutters() >= 3, 12'000);
        const auto* table = find<QTableWidget>("reports");
        int long_ones = 0;
        for (int row = 0; row < stutters(); ++row) long_ones += QLocale::c().toDouble(table->item(row, 2)->text().chopped(3)) >= 95;
        QVERIFY2(long_ones >= 3, qPrintable(QString::number(long_ones)));
        QVERIFY(label("report_summary").endsWith(QString("of %1 stutters").arg(stutters())));
        QVERIFY(!find<QWidget>("trace")->accessibleDescription().isEmpty());
        save_image("probe-running");
        QVERIFY(game.is_running());
        stop();
        QCOMPARE(reports().size(), stutters());
        QCOMPARE(game.graphics_code(), clean);
        QVERIFY(game.ended_well());
    }

    void an_anticheat_blocks_the_probe_and_mangohud_works() {
        choose("Guarded Game", Sign::STOP);
        QVERIFY(label("verdict_title").contains("BattlEye"));
        auto* probe = find<QRadioButton>("mode_probe");
        QVERIFY(!probe->isEnabled() && !probe->isChecked());
        probe->setEnabled(true);  // as if the window had been tampered with
        probe->setChecked(true);
        click("start_capture");
        QCOMPARE(label("problem"), say(text::REFUSED_PROBE));
        QVERIFY(is_capture_gone() && reports().isEmpty());

        find<QRadioButton>("mode_mangohud")->setChecked(true);
        const QByteArray clean = clean_code("Guarded Game");
        start();
        QVERIFY(QDir(home_ + "/stuttometer-logs").exists());
        Game game(games_ + "/Guarded Game", {"--duration-s", "12", "--mangohud-log", home_ + "/stuttometer-logs", "--stall", "stall-sleep@4500:120",
                                             "--stall", "stall-sleep@6500:150"}, out_ + "/mangohud_truth.json");
        QTRY_VERIFY(game.is_paused());
        QTest::qWait(1500);  // time for the capture to find the paused game
        game.play();
        while (stutters() < 2 && game.is_running()) {
            QCOMPARE(game.graphics_code(), clean);
            QTest::qWait(100);
        }
        QVERIFY2(stutters() >= 2, qPrintable(QString::number(stutters())));
        QVERIFY(says("MangoHud log, no probe"));
        save_image("mangohud-running");
        QCOMPARE(game.graphics_code(), clean);
        stop();
        QCOMPARE(game.graphics_code(), clean);
        QVERIFY(game.ended_well());
    }

    void an_anticheat_that_comes_later_stops_the_capture() {
        choose("Late Game", Sign::OPEN);
        const QByteArray clean = clean_code("Late Game");
        start();
        Game game(games_ + "/Late Game", {"--duration-s", "8", "--load-late", "/payload/runtime/v2/easyanticheat_x64.so@2000"},
                  out_ + "/late_truth.json");
        QTRY_VERIFY(game.is_paused());
        QTRY_VERIFY_WITH_TIMEOUT(says("Watching the frames"), 20'000);
        QTRY_VERIFY(probes_between(clean, game.graphics_code()) >= 1);
        game.play();
        QTRY_COMPARE_WITH_TIMEOUT(label("capture_title"), say(text::END_ANTI_CHEAT), 10'000);
        QCOMPARE(int(find<SignBand>("capture_band")->sign()), int(Sign::STOP));
        QVERIFY(says("Easy Anti-Cheat") && find<QPlainTextEdit>("output")->isVisible());
        QVERIFY(is_capture_gone());
        QCOMPARE(game.graphics_code(), clean);
        save_image("late-anti-cheat");

        click("new_capture");
        for (int i = 0; i < 2; ++i) {
            QCOMPARE(int(find<SignBand>("verdict_band")->sign()), int(Sign::STOP));
            QVERIFY(!find<QRadioButton>("mode_probe")->isEnabled() && !find<QRadioButton>("mode_probe")->isChecked());
            choose("Open Game", Sign::OPEN);  // only that game is blocked, and it stays so
            choose("Late Game", Sign::STOP);
        }
        QVERIFY(game.ended_well());
    }

    void a_closed_password_window_starts_nothing() {
        qputenv("E2E_PKEXEC", "dismiss");
        choose("Open Game", Sign::OPEN);
        click("start_capture");
        QTRY_COMPARE_WITH_TIMEOUT(label("capture_title"), say(text::END_DISMISSED), 10'000);
        qunsetenv("E2E_PKEXEC");
        const QString line = find<QLineEdit>("terminal_line")->text();
        QVERIFY(find<QLineEdit>("terminal_line")->isVisible());
        QVERIFY(line.contains("'/payload/bin/stuttometer'") && line.contains("'--target-process=fake_game'"));
        click("copy_command");
        QCOMPARE(QGuiApplication::clipboard()->text(), line);
        QVERIFY(is_capture_gone() && reports().isEmpty());
        save_image("dismissed");
        click("new_capture");  // and the second attempt works
        start();
        stop();
    }

    void closing_the_window_stops_the_capture() {
        choose("Open Game", Sign::OPEN);
        const QByteArray clean = clean_code("Open Game");
        start();
        Game game(games_ + "/Open Game", {"--duration-s", "8"}, out_ + "/closing_truth.json");
        QTRY_VERIFY(game.is_paused());
        QTRY_VERIFY_WITH_TIMEOUT(says("Watching the frames"), 20'000);
        game.play();
        QTest::qWait(1000);
        QVERIFY(probes_between(clean, game.graphics_code()) >= 1);
        window_->close();
        QTRY_VERIFY_WITH_TIMEOUT(!window_->isVisible(), 8'000);
        QVERIFY(is_capture_gone());
        QCOMPARE(game.graphics_code(), clean);
        QVERIFY(game.ended_well());
    }
};

QTEST_MAIN(LauncherEndToEnd)
#include "e2e_launcher.moc"
