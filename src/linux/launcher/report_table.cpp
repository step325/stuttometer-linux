#include "linux/launcher/report_table.hpp"

#include <QGuiApplication>
#include <QHeaderView>
#include <QLocale>

#include "linux/launcher/look.hpp"
#include "linux/launcher/strings.hpp"

namespace stuttometer::launcher {

namespace {

constexpr int MAX_ROWS = 1000;
constexpr int NUMBER_ROLE = Qt::UserRole;
constexpr int ROW_HEIGHT = 30;
constexpr int NUMBER_WIDTH = 116;
enum Column { TIME, CAUSE, DURATION, USUAL, COLUMNS };

} // namespace

QString time_text(qint64 at_ms) { return QLocale::c().toString(QDateTime::fromMSecsSinceEpoch(at_ms).time(), "HH:mm:ss"); }

QString duration_text(double duration_ms) {
    return duration_ms > 0 ? QLocale::c().toString(duration_ms, 'f', 1) + " ms" : QStringLiteral("--");
}

ReportTable::ReportTable(QWidget* parent) : QTableWidget(0, COLUMNS, parent) {
    setObjectName(QStringLiteral("reports"));
    setHorizontalHeaderLabels({say(text::COLUMN_TIME), say(text::COLUMN_CAUSE), say(text::COLUMN_DURATION), say(text::COLUMN_USUAL)});
    for (const int column : {TIME, CAUSE, DURATION, USUAL}) {
        const bool is_number = column == DURATION || column == USUAL;
        horizontalHeaderItem(column)->setTextAlignment((is_number ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
        setColumnWidth(column, NUMBER_WIDTH);
    }
    horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    horizontalHeader()->setSectionResizeMode(CAUSE, QHeaderView::Stretch);
    horizontalHeader()->setHighlightSections(false);
    verticalHeader()->hide();
    verticalHeader()->setDefaultSectionSize(ROW_HEIGHT);
    setShowGrid(false);
    setFrameShape(QFrame::NoFrame);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setTabKeyNavigation(false);  // Tab leaves the table
    apply_colors();
    connect(this, &QTableWidget::itemSelectionChanged, this, [this] {
        const auto chosen = selectedItems();
        emit stutter_chosen(chosen.isEmpty() ? 0 : item(chosen.front()->row(), TIME)->data(NUMBER_ROLE).toInt());
    });
}

void ReportTable::apply_colors() {
    const QPalette theme = QGuiApplication::palette();
    if (palette().color(QPalette::Highlight) == chosen_back(theme)) return;
    QPalette own;  // of these two only: the others keep following the theme
    own.setColor(QPalette::Highlight, chosen_back(theme));
    own.setColor(QPalette::HighlightedText, theme.color(QPalette::Text));
    setPalette(own);
}

void ReportTable::changeEvent(QEvent* event) {
    QTableWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange) apply_colors();
}

void ReportTable::add(int number, const ReportEntry& entry) {
    const QString cells[] = {entry.time.isValid() ? time_text(entry.time.toMSecsSinceEpoch()) : QStringLiteral("--"),
                             cause_label(entry.cause), duration_text(entry.duration_ms), duration_text(entry.usual_ms)};
    insertRow(0);
    for (int column = 0; column < COLUMNS; ++column) {
        auto* cell = new QTableWidgetItem(cells[column]);
        const bool is_number = column == DURATION || column == USUAL;
        cell->setTextAlignment((is_number ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
        if (column == TIME) cell->setData(NUMBER_ROLE, number);
        setItem(0, column, cell);
    }
    if (rowCount() > MAX_ROWS) removeRow(MAX_ROWS);
}

void ReportTable::choose(int number) {
    for (int row = 0; row < rowCount(); ++row) {
        if (item(row, TIME)->data(NUMBER_ROLE).toInt() != number) continue;
        setCurrentCell(row, TIME);
        return;
    }
}

} // namespace stuttometer::launcher
