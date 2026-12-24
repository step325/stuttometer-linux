#pragma once

#include <QTableWidget>

#include "linux/launcher/report_file.hpp"

namespace stuttometer::launcher {

QString time_text(qint64 at_ms);           // on the clock of the user
QString duration_text(double duration_ms);  // "--" when there is none

// The stutters of this capture, newest first.
class ReportTable : public QTableWidget {
    Q_OBJECT

public:
    explicit ReportTable(QWidget* parent = nullptr);

    void add(int number, const ReportEntry& entry);
    void choose(int number);

signals:
    void stutter_chosen(int number);  // 0 for none

protected:
    void changeEvent(QEvent* event) override;

private:
    void apply_colors();
};

} // namespace stuttometer::launcher
