// The command for the terminal, read back by the shells that people log in with. No word of it may become a command.
// Nearest existing test: test_launcher_command. It decides which commands exist; this how one is written down.
#include <QtTest>

#include "linux/launcher/capture_command.hpp"

using namespace stuttometer::launcher;

namespace {

// The words a shell makes of the line. In it the first word is a function that prints the others: nothing is run.
QStringList read_back(const QString& shell, const QString& line) {
    const bool is_fish = shell.endsWith("fish");
    QProcess process;
    process.start(shell, is_fish ? QStringList{"--no-config", "-c", "function sudo; printf '%s\\n' $argv; end; " + line}
                                 : QStringList{"-c", "sudo() { printf '%s\\n' \"$@\"; }; " + line});
    if (!process.waitForFinished()) return {"no answer"};
    return QString::fromUtf8(process.readAllStandardOutput()).chopped(1).split('\n');
}

} // namespace

class LauncherTerminalTest : public QObject {
    Q_OBJECT

private slots:
    // Hostile names stay one argument each, and the line for the terminal is read back as the same words.
    void hostile_names_stay_one_argument() {
        CaptureRequest request;
        request.disclaimer_accepted = true;
        request.report_folder = "/home/me/it's; $(id) \"x\"";
        for (const QString& name : {QString("--run-as=x"), QString("$(id) `id` ;id| \"'\\ *~"), QString("a --frame-source probe")}) {
            request.process_name = name;
            const QStringList arguments = build_capture_command(request).arguments;
            QCOMPARE(arguments.size(), 3);
            QCOMPARE(arguments.front(), "--target-process=" + name);

            const QString line = as_terminal_line("/a b/stuttometer", arguments);
            QVERIFY2(line.startsWith("sudo '/a b/stuttometer' "), qPrintable(line));
            QCOMPARE(read_back("/bin/sh", line), QStringList{"/a b/stuttometer"} + arguments);
        }
    }

    // The login shell reads the line, and that need not be a POSIX one: fish knows escapes inside single quotes.
    void the_terminal_line_is_the_same_in_every_shell_data() {
        QTest::addColumn<QString>("shell");
        for (const char* shell : {"/bin/sh", "/usr/bin/fish"}) QTest::newRow(shell) << QString::fromLatin1(shell);
    }
    void the_terminal_line_is_the_same_in_every_shell() {
        QFETCH(QString, shell);
        if (!QFile::exists(shell)) QSKIP("this shell is not installed");
        for (const QString& word : {QString("a\\"), QString("\\'"), QString("'"), QString("\\\\'"), QString("''\\"), QString("a;b"),
                                    QString("$(echo x)"), QString("`echo x` $HOME ~ * ? {a,b} (echo x) !! % # & | < >"),
                                    QString("  two  spaces "), QString(), QString("\\n\\t\\x41"), QString::fromUtf8("\u00e8\\"),
                                    QString("\\' ; echo INJECTED ; echo '\\")}) {
            const QStringList words{word, "x" + word + "y", "last"};
            QCOMPARE(read_back(shell, as_terminal_line("/p" + word, words)), QStringList{"/p" + word} + words);
        }
    }
};

QTEST_GUILESS_MAIN(LauncherTerminalTest)
#include "test_launcher_terminal.moc"
