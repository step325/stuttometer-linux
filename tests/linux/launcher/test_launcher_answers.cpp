// What comes back from the program: answers about games, one after the other, and the reports of a capture.
// Nearest existing test: test_json_schema. It checks the reports that the engine writes; this reads them back,
// also broken or half written, and follows a folder.
#include "launcher_fixture.hpp"

#include "linux/launcher/game_checker.hpp"
#include "linux/launcher/report_folder.hpp"

using namespace stuttometer::launcher;
using namespace launcher_test;

class LauncherAnswersTest : public QObject {
    Q_OBJECT

private slots:
    void init() { clear_fake_settings(); }

    void checks_games_one_after_the_other() {
        QTemporaryDir dir;
        const QString banned = add_game(dir.path(), "1", "A", "anti_cheat"), clean = add_game(dir.path(), "2", "B", "none");
        const QString broken = add_game(dir.path(), "3", "C", "garbage");
        GameChecker checker(STT_FAKE_STUTTOMETER);
        QList<GameVerdict> verdicts;
        connect(&checker, &GameChecker::answered, this, [&](const GameVerdict& verdict) { verdicts += verdict; });
        checker.check({banned, 0});
        checker.check({broken, 0});
        checker.check_first({clean, 0});
        checker.check_first({clean, 0});  // asked twice, answered once
        QVERIFY(verdicts.isEmpty());
        QTRY_COMPARE(verdicts.size(), 3);
        QCOMPARE(verdicts[0].target().folder, banned);
        QCOMPARE(int(verdicts[0].state()), int(VerdictState::ANTI_CHEAT));
        QVERIFY(verdicts[0].findings().contains("BattlEye") && !verdicts[0].message().isEmpty());
        QCOMPARE(verdicts[1].target().folder, clean);
        QVERIFY(verdicts[1].allows_probe());
        QCOMPARE(int(verdicts[2].state()), int(VerdictState::UNDETERMINED));

        GameChecker without_program("/nonexistent/stuttometer");
        connect(&without_program, &GameChecker::answered, this, [&](const GameVerdict& verdict) { verdicts += verdict; });
        without_program.check({clean, 0});
        QTRY_COMPARE(verdicts.size(), 4);
        QVERIFY(!verdicts[3].allows_probe());
    }

    void gives_up_a_query_that_hangs() {
        QTemporaryDir dir;
        ProgramQuery query;
        std::optional<int> code;
        connect(&query, &ProgramQuery::finished, this, [&](int exit_code) { code = exit_code; });
        query.start(STT_FAKE_STUTTOMETER, {"--check-game", add_game(dir.path(), "1", "A", "hang")}, 200);
        QTRY_VERIFY(code);
        QCOMPARE(*code, -1);
    }

    // The first program ends well at the moment in which the query gives it up. What it says about its own game must
    // not arrive as the answer about the next one.
    void an_old_answer_never_reaches_the_next_query() {
        QTemporaryDir dir;
        const QString slow = add_game(dir.path(), "1", "Slow", "slow"), banned = add_game(dir.path(), "2", "Banned", "anti_cheat");
        int given_up = 0;
        for (int round = 0; round < 5; ++round) {
            ProgramQuery query;
            QList<std::pair<int, QByteArray>> answers;
            connect(&query, &ProgramQuery::finished, this, [&](int exit_code, const QByteArray& output) {
                answers.append({exit_code, output});
                if (answers.size() == 1) query.start(STT_FAKE_STUTTOMETER, {"--check-game", banned}, 5000);
            });
            query.start(STT_FAKE_STUTTOMETER, {"--check-game", slow}, 50);
            QThread::msleep(300);  // both its end and the time limit wait for the event loop
            QTRY_COMPARE(answers.size(), 2);
            given_up += answers[0].first == -1;
            QVERIFY2(!answers[1].second.contains("none_recognized"), answers[1].second.constData());
            QCOMPARE(answers[1].first, 4);
            QVERIFY(answers[1].second.contains("Banned"));
            QTest::qWait(50);
            QCOMPARE(answers.size(), 2);
        }
        qInfo("given up in %d of 5 rounds", given_up);
    }

    void reads_reports() {
        const auto view = [](const QByteArray& text) { return std::string_view(text.constData(), size_t(text.size())); };
        const auto entry = parse_report(view(report("disk_io_stall", 41.5)));
        QVERIFY(entry);
        QCOMPARE(entry->cause, QStringLiteral("disk_io_stall"));
        QCOMPARE(entry->duration_ms, 41.5);
        QCOMPARE(entry->usual_ms, 6.9);
        QCOMPARE(entry->time, QDateTime(QDate(2026, 12, 24), QTime(20, 15, 30, 120), QTimeZone::UTC));
        for (const QByteArray& bad : {QByteArray(), QByteArray("[]"), QByteArray("{}"), QByteArray("{\"trigger\":3,\"diagnoses\":{}}"),
                                      report("a", 1).chopped(1), QByteArray(500'000, '[')}) {
            QVERIFY(!parse_report(view(bad)));
        }
        const auto odd = parse_report("{\"schema_version\":\"1.6\",\"trigger\":{\"duration_ms\":\"x\"},\"diagnoses\":[7,{\"rank\":\"1\"}]}");
        QVERIFY(odd && odd->cause.isEmpty() && odd->duration_ms == 0 && odd->usual_ms == 0 && !odd->time.isValid());
        QVERIFY(!cause_label("disk_io_stall").isEmpty() && cause_label("disk_io_stall") != cause_label("<b>new</b>"));
    }

    void follows_the_report_folder() {
        QTemporaryDir dir;
        write_file(dir.path() + "/stutto_report_1_1.json", report("old", 1));
        ReportFolder folder;
        QStringList causes;
        connect(&folder, &ReportFolder::report_added, this, [&](const ReportEntry& entry) { causes += entry.cause; });
        folder.start(dir.path());
        write_file(dir.path() + "/stutto_report_1_2.json", report("new", 20));
        write_file(dir.path() + "/stutto_pacing_1_2.csv", "x");
        QTRY_COMPARE(causes, QStringList{"new"});
        const QByteArray whole = report("slow", 30);
        write_file(dir.path() + "/stutto_report_2_3.json", whole.first(40));  // still being written
        QTest::qWait(400);
        QCOMPARE(causes.size(), 1);
        write_file(dir.path() + "/stutto_report_2_3.json", whole);
        QTRY_COMPARE(causes, (QStringList{"new", "slow"}));
        write_file(dir.path() + "/stutto_report_3_4.json", report("last", 30));
        folder.stop();
        QCOMPARE(causes.size(), 3);
    }
};

QTEST_GUILESS_MAIN(LauncherAnswersTest)
#include "test_launcher_answers.moc"
