// What a page looks like at its limits: the smallest window, long names, and the way of the Tab key.
// Nearest existing test: test_launcher_window. It asks what a page allows, this whether it can be read and reached.
#include "window_fixture.hpp"

#include "linux/launcher/sign_band.hpp"

#include <QAbstractScrollArea>
#include <QScrollBar>

using namespace launcher_test;

class LauncherLayoutTest : public WindowTest {
    Q_OBJECT

    // Names of what takes the focus, in the order of the Tab key, once around.
    QStringList tab_order(const char* first) {
        QStringList names;
        find<QWidget>(*window_, first)->setFocus();
        for (int i = 0; i < 30; ++i) {
            const QString name = window_->focusWidget()->objectName();
            if (names.contains(name)) break;
            names += name;
            QTest::keyClick(window_->focusWidget(), Qt::Key_Tab);
        }
        return names;
    }

    // Every label shows all of its text, and nothing sticks out at the right.
    void check_labels() {
        for (const QLabel* item : window_->findChildren<QLabel*>()) {
            if (!item->isVisible() || item->text().isEmpty()) continue;
            const QByteArray what = (item->objectName() + ": " + item->text()).toUtf8();
            QVERIFY2(item->heightForWidth(item->width()) <= item->height(), what.constData());
            QVERIFY2(item->minimumSizeHint().width() <= item->width(), what.constData());
            QVERIFY2(item->mapTo(window_.get(), QPoint(item->width(), 0)).x() <= window_->width(), what.constData());
        }
        for (const auto* area : window_->findChildren<QAbstractScrollArea*>()) {
            if (area->isVisible() && area->objectName() != "output") QCOMPARE(area->horizontalScrollBar()->maximum(), 0);
        }
    }

private slots:
    void follows_the_theme_while_open() {
        open(true);
        select("Beta Arena");
        const QPalette before = QApplication::palette();
        for (const Theme& theme : {DARK, LIGHT, DARK}) {
            QApplication::setPalette(palette_of(theme));
            QTest::qWait(20);
            for (const char* name : {"start_hint", "verdict_title", "verdict_detail"}) {
                const auto* item = find<QLabel>(*window_, name);
                const bool is_quiet = QLatin1String(name) == "start_hint";
                const QColor back = is_quiet ? theme.window : band_colors(Sign::STOP, palette_of(theme)).back;
                const int difference = std::abs(item->palette().color(QPalette::WindowText).lightness() - back.lightness());
                QVERIFY2(difference > 100, name);
            }
            const QPalette table = find<QTableWidget>(*window_, "reports")->palette();
            QCOMPARE(table.color(QPalette::Base), theme.base);
            QCOMPARE(table.color(QPalette::HighlightedText), theme.text);
        }
        QApplication::setPalette(before);
    }

    void the_tab_key_follows_the_page() {
        open(true);
        window_->activateWindow();
        select("Alpha Quest");
        QCOMPARE(tab_order("games"), (QStringList{"games", "choose_game_folder", "choose_process", "show_disclaimer", "mode_probe", "process_name",
                                                  "refresh_rate", "report_folder", "change_folder", "redact", "start_capture"}));
        select("Beta Arena");
        QCOMPARE(tab_order("mode_mangohud").mid(0, 3), (QStringList{"mode_mangohud", "copy_launch_options", "process_name"}));
        click(*window_, "start_capture");
        QTRY_COMPARE(label(*window_, "capture_title"), say(text::STATE_RUNNING));
        QCOMPARE(tab_order("stop_capture"), (QStringList{"stop_capture", "show_messages", "open_folder"}));
    }

    // The sign, the names and the fields begin on the same two lines, whatever the verdict.
    void the_columns_are_aligned() {
        open(true);
        const auto* band = find<QWidget>(*window_, "verdict_band");
        QTest::qWait(50);
        QVERIFY(band->height() > 60 && band->height() < 160);  // at the top, also before a game is chosen
        QCOMPARE(band->mapTo(window_.get(), QPoint()).y(), 0);
        const auto left = [this](const char* name) { return find<QWidget>(*window_, name)->mapTo(window_.get(), QPoint()).x(); };
        for (const char* game : {"Alpha Quest", "Beta Arena", "Gamma Doubt"}) {
            select(game);
            QTest::qWait(20);
            for (const char* name : {"mode_probe", "mode_kernel", "mode_mangohud", "process_name", "refresh_rate", "report_folder", "redact"}) {
                QVERIFY2(std::abs(left(name) - left("verdict_title")) <= 2, name);
            }
        }
    }

    void long_names_fit_in_small_windows() {
        const QString words = "The Extraordinarily Long Chronicles of a Game Whose Publisher Wanted Eighty Signs";
        const QString one_word = QString("Unbroken").repeated(10);
        add_game(dir_->path(), "60", words, "anti_cheat");
        add_game(dir_->path(), "61", one_word, "undetermined");
        open(true);
        for (const QSize size : {QSize(1024, 700), QSize(1500, 950), window_->minimumSize()}) {
            window_->resize(size);
            for (const QString& name : {QString("Alpha Quest"), QString("Beta Arena"), words, one_word}) {
                select(name);
                QTest::qWait(20);
                QCOMPARE(window_->size(), size);  // the text did not push it wider
                check_labels();
                if (name == words) save_image(*window_, QString("long-name-%1").arg(size.width()));
            }
        }
        click(*window_, "start_capture");
        QTRY_COMPARE(label(*window_, "capture_title"), say(text::STATE_RUNNING));
        check_labels();
    }

    void the_disclaimer_fits_in_small_windows() {
        qputenv("FAKE_DISCLAIMER", "DISCLAIMER: Stuttometer is provided as is, without warranty of any kind. You are responsible for how you\n"
                "use it, with your own games and accounts. The authors are not liable for bans, suspended accounts, lost\ndata or any other damage.");
        open(false);
        QTRY_VERIFY(find<QCheckBox>(*window_, "agree")->isVisible());
        for (const QSize size : {QSize(1024, 700), window_->minimumSize()}) {
            window_->resize(size);
            QTest::qWait(20);
            check_labels();
        }
        window_->activateWindow();
        find<QCheckBox>(*window_, "agree")->setChecked(true);
        QCOMPARE(tab_order("agree"), (QStringList{"agree", "accept_disclaimer"}));
    }
};

QTEST_MAIN(LauncherLayoutTest)
#include "test_launcher_layout.moc"
