#include <iostream>

#include <QApplication>
#include <QIcon>

#include <unistd.h>

#include "linux/launcher/main_window.hpp"
#include "linux/launcher/programs.hpp"
#include "linux/launcher/quit_signals.hpp"
#include "linux/launcher/strings.hpp"

int main(int argc, char** argv) {
    using namespace stuttometer::launcher;
    if (!may_run_as(::geteuid())) {  // before Qt reads files, plugins or the environment as root
        std::cerr << say(text::NOT_AS_ROOT).toStdString() << "\n";
        return 1;
    }
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("stuttometer-launcher"));
    QApplication::setDesktopFileName(QStringLiteral("stuttometer-launcher"));

    MainWindow window(LauncherSettings::for_this_user(QStringLiteral("/proc/self/exe")));
    const QuitSignals signals_of_the_system(&window, [&window] { window.close(); });
    window.show();
    return QApplication::exec();
}
