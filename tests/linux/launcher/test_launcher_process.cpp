// Start, output, end and stop of a capture.
// Nearest existing test: test_unprivileged_cli. It runs the real program, which without root ends before a
// capture; here a fake program plays the capture, the refusals and a program that does not stop.
#include "launcher_fixture.hpp"

#include <cerrno>

#include "linux/launcher/capture_process.hpp"

using namespace stuttometer::launcher;
using namespace launcher_test;

namespace {

struct Watched {
    explicit Watched(CaptureProcess& process) {
        QObject::connect(&process, &CaptureProcess::output_received, [this](const QString& text) { output += text; });
        QObject::connect(&process, &CaptureProcess::ended, [this](CaptureEnd value) { end = value; });
        QObject::connect(&process, &CaptureProcess::stop_is_slow, [this] { slow = true; });
    }
    QString output;
    std::optional<CaptureEnd> end;
    bool slow{false};
};

} // namespace

class LauncherProcessTest : public QObject {
    Q_OBJECT

private slots:
    void init() { clear_fake_settings(); }

    void passes_arguments_without_a_shell() {
        QTemporaryDir dir;
        qputenv("FAKE_LOG", (dir.path() + "/log").toUtf8());
        qputenv("FAKE_CAPTURE", "exit 0");
        const QStringList arguments{"--target-process=$(touch " + dir.path() + "/hacked); `id` \"' *", "--redact"};
        CaptureProcess process;
        Watched watched(process);
        QVERIFY(process.start(fake_programs(), arguments));
        QTRY_VERIFY(watched.end);
        QCOMPARE(QString::fromUtf8(read_file(dir.path() + "/log")), STT_FAKE_STUTTOMETER "\n" + arguments.join('\n') + "\n");
        QVERIFY(!QFile::exists(dir.path() + "/hacked"));
    }

    void shows_output_at_once_and_stops_cleanly() {
        CaptureProcess process;
        Watched watched(process);
        QVERIFY(process.start(fake_programs(), {}));
        QCOMPARE(int(process.state()), int(CaptureState::STARTING));
        QVERIFY(!process.start(fake_programs(), {}));
        QTRY_VERIFY(watched.output.contains("Active."));  // while it runs: its buffer is not full
        QCOMPARE(int(process.state()), int(CaptureState::RUNNING));
        process.stop();
        QCOMPARE(int(process.state()), int(CaptureState::STOPPING));
        QTRY_VERIFY(watched.end);
        QCOMPARE(int(*watched.end), int(CaptureEnd::NORMAL));
        QVERIFY(watched.output.contains("Done."));
        QVERIFY(!process.is_active() && !watched.slow);
        QVERIFY(process.start(fake_programs(), {}));  // a second capture with the same object
        QTRY_COMPARE(int(process.state()), int(CaptureState::RUNNING));
    }

    void explains_every_end_data() {
        QTest::addColumn<QByteArray>("capture");
        QTest::addColumn<QByteArray>("starter");
        QTest::addColumn<int>("end");
        const CaptureEnd ends[] = {CaptureEnd::NORMAL,         CaptureEnd::FAILED,     CaptureEnd::BAD_OPTIONS,
                                   CaptureEnd::SYSTEM_PROBLEM, CaptureEnd::ANTI_CHEAT, CaptureEnd::UNDETERMINED};
        for (int code = 0; code <= 5; ++code) {
            QTest::newRow(qPrintable(QString::number(code))) << "exit " + QByteArray::number(code) << QByteArray() << int(ends[code]);
        }
        QTest::newRow("unknown") << QByteArray("exit 9") << QByteArray() << int(CaptureEnd::FAILED);
        QTest::newRow("question closed") << QByteArray() << QByteArray("dismiss") << int(CaptureEnd::DISMISSED);
        QTest::newRow("not authorized") << QByteArray() << QByteArray("deny") << int(CaptureEnd::NOT_AUTHORIZED);
    }
    void explains_every_end() {
        QFETCH(QByteArray, capture);
        QFETCH(QByteArray, starter);
        QFETCH(int, end);
        qputenv("FAKE_CAPTURE", capture);
        qputenv("FAKE_STARTER", starter);
        CaptureProcess process;
        Watched watched(process);
        QVERIFY(process.start(fake_programs(), {}));
        QTRY_VERIFY(watched.end);
        QCOMPARE(int(*watched.end), end);
        QVERIFY(watched.output.contains(starter.isEmpty() ? "Active." : "Error executing"));
    }

    void says_when_the_starter_is_missing() {
        Programs programs = fake_programs();
        programs.starter.program = "/nonexistent/pkexec";
        CaptureProcess process;
        Watched watched(process);
        QVERIFY(process.start(programs, {}));
        QTRY_VERIFY(watched.end);
        QCOMPARE(int(*watched.end), int(CaptureEnd::STARTER_MISSING));
    }

    void can_be_cancelled_during_the_question() {
        qputenv("FAKE_STARTER", "wait");
        CaptureProcess process;
        Watched watched(process);
        QVERIFY(process.start(fake_programs(), {}));
        process.stop();
        QTRY_VERIFY(watched.end);
        QCOMPARE(int(*watched.end), int(CaptureEnd::INTERRUPTED));
    }

    // While the program is still root the signal is refused: it must be sent again.
    void repeats_a_refused_signal() {
        int calls = 0;
        CaptureProcess process(nullptr, [&calls](pid_t pid, int number) {
            if (++calls > 3) return ::kill(pid, number);
            errno = EPERM;
            return -1;
        });
        Watched watched(process);
        QVERIFY(process.start(fake_programs(), {}));
        QTRY_COMPARE(int(process.state()), int(CaptureState::RUNNING));
        process.stop();
        QTRY_VERIFY(watched.end);
        QCOMPARE(calls, 4);
        QCOMPARE(int(*watched.end), int(CaptureEnd::NORMAL));
    }

    void offers_force_only_when_it_does_not_stop() {
        qputenv("FAKE_CAPTURE", "deaf");
        CaptureProcess process;
        Watched watched(process);
        QVERIFY(process.start(fake_programs(), {}));
        QTRY_COMPARE(int(process.state()), int(CaptureState::RUNNING));
        process.stop();
        QTRY_VERIFY_WITH_TIMEOUT(watched.slow, 15'000);
        QVERIFY(process.is_active());
        process.force_stop();
        QTRY_VERIFY(watched.end);
        QCOMPARE(int(*watched.end), int(CaptureEnd::INTERRUPTED));
    }
};

QTEST_GUILESS_MAIN(LauncherProcessTest)
#include "test_launcher_process.moc"
