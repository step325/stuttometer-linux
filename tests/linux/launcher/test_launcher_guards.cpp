// Who may run what: not as root, only the program beside the launcher, only after an accepted text. And the texts.
// Nearest existing test: test_privileges_unit. It decides which user the capture continues as; this decides
// whether the launcher runs and which file it hands to root.
#include <QtTest>

#include "linux/launcher/disclaimer_record.hpp"
#include "linux/launcher/programs.hpp"
#include "linux/launcher/strings.hpp"

#include <sys/stat.h>

using namespace stuttometer::launcher;

class LauncherGuardsTest : public QObject {
    Q_OBJECT

private slots:
    void refuses_root() {
        QVERIFY(!may_run_as(0));
        QVERIFY(may_run_as(1000));
    }

    void takes_only_the_program_beside_the_launcher() {
        QTemporaryDir dir;
        const auto make = [&](const QString& path) {
            QVERIFY(QDir().mkpath(QFileInfo(path).path()));
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        };
        make(dir.path() + "/elsewhere/stuttometer");
        make(dir.path() + "/app/launcher");
        qputenv("PATH", (dir.path() + "/elsewhere:" + qEnvironmentVariable("PATH")).toUtf8());
        QCOMPARE(find_capture_program(dir.path() + "/app/launcher"), QString());  // the one in PATH does not count

        make(dir.path() + "/app/stuttometer");
        const QString expected = QFileInfo(dir.path()).canonicalFilePath() + "/app/stuttometer";
        QCOMPARE(find_capture_program(dir.path() + "/app/launcher"), expected);
        QVERIFY(QFile::link(dir.path() + "/app/launcher", dir.path() + "/elsewhere/link"));
        QCOMPARE(find_capture_program(dir.path() + "/elsewhere/link"), expected);

        const QString folder = QFileInfo(expected).path();
        const QFile::Permissions safe = QFile::permissions(expected), safe_folder = QFile::permissions(folder);
        for (const QFile::Permission writer : {QFile::WriteOther, QFile::WriteGroup}) {
            QVERIFY(QFile::setPermissions(expected, safe | writer));
            QCOMPARE(find_capture_program(dir.path() + "/app/launcher"), QString());
            QVERIFY(QFile::setPermissions(expected, safe) && QFile::setPermissions(folder, safe_folder | writer));
            QCOMPARE(find_capture_program(dir.path() + "/app/launcher"), QString());
            QVERIFY(QFile::setPermissions(folder, safe_folder));
        }
        QCOMPARE(find_capture_program(dir.path() + "/app/launcher"), expected);
        QVERIFY(QFile::setPermissions(expected, QFile::ReadOwner));  // not a program
        QCOMPARE(find_capture_program(dir.path() + "/app/launcher"), QString());
        QVERIFY(QFile::remove(expected) && QDir().mkpath(expected));  // a folder with that name
        QCOMPARE(find_capture_program(dir.path() + "/app/launcher"), QString());
    }

    // Whoever can write to a folder above can put another one in the place of the program's.
    void every_folder_above_the_program_counts() {
        QTemporaryDir dir;  // in /tmp, which all can write to: its sticky bit protects this folder
        const QString top = QFileInfo(dir.path()).canonicalFilePath(), middle = top + "/opt/tools", launcher = middle + "/app/launcher";
        QVERIFY(QDir().mkpath(middle + "/app"));
        for (const QString& name : {launcher, middle + "/app/stuttometer"}) {
            QFile file(name);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        }
        const QString program = middle + "/app/stuttometer";
        QCOMPARE(find_capture_program(launcher), program);
        for (const QString& folder : {top, top + "/opt", middle}) {
            for (const mode_t mode : {0777, 0775}) {
                QCOMPARE(::chmod(folder.toUtf8().constData(), mode), 0);
                QVERIFY2(find_capture_program(launcher).isEmpty() && !is_safe_for_root(program), qPrintable(folder));
            }
            QCOMPARE(::chmod(folder.toUtf8().constData(), 01777), 0);  // the child is the user's: nobody else can move it
            QCOMPARE(find_capture_program(launcher), program);
            QCOMPARE(::chmod(folder.toUtf8().constData(), 0755), 0);
        }
        // Directly beside the program not even then: another user could add the helper that it starts.
        QCOMPARE(::chmod((middle + "/app").toUtf8().constData(), 01777), 0);
        QVERIFY(find_capture_program(launcher).isEmpty());
        QVERIFY(!is_safe_for_root("stuttometer") && !is_safe_for_root(QString()) && !is_safe_for_root(middle + "/none"));
    }

    void trusts_only_files_of_root_and_of_the_user() {
        const uid_t me = 1000, other = 1001;
        QVERIFY(is_trusted_owner(0, me) && is_trusted_owner(me, me) && !is_trusted_owner(other, me));
    }

    void the_starter_is_an_absolute_program() { QCOMPARE(PrivilegedStarter().program, QStringLiteral("/usr/bin/pkexec")); }

    void asks_again_when_the_text_changes() {
        QTemporaryDir dir;
        const DisclaimerRecord record(dir.path() + "/new/launcher.conf");
        QVERIFY(!record.is_accepted("one"));
        QVERIFY(record.accept("one"));
        QVERIFY(DisclaimerRecord(dir.path() + "/new/launcher.conf").is_accepted("one"));
        QVERIFY(!record.is_accepted("two") && !record.is_accepted(""));
        QVERIFY(!record.accept(""));
    }

    // Plain English: no em dash, no ornament, no letter that only another language has.
    void every_text_is_ascii() {
        for (const char* name : {"strings.hpp", "strings_capture.hpp"}) {
            QFile file(QStringLiteral(STT_LAUNCHER_SOURCES "/") + name);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QByteArray content = file.readAll();
            QVERIFY(content.contains("inline constexpr char"));
            for (const char c : content) QVERIFY2(c > 0, name);
            for (const char* sign : {"\\u", "\\x", "->"}) QVERIFY2(!content.contains(sign), sign);
        }
    }
};

QTEST_GUILESS_MAIN(LauncherGuardsTest)
#include "test_launcher_guards.moc"
