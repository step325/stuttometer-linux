#pragma once

#include <optional>
#include <vector>

#include <QDialog>
#include <QLabel>
#include <QListWidget>

namespace stuttometer::launcher {

struct RunningProgram {
    qint64 pid{0};
    QString name;
};

// Programs of this user, without the launcher itself, sorted by name.
std::vector<RunningProgram> list_own_programs();

class ProcessDialog : public QDialog {
    Q_OBJECT

public:
    explicit ProcessDialog(std::vector<RunningProgram> programs, QWidget* parent = nullptr);
    std::optional<RunningProgram> chosen() const;

private:
    void filter(const QString& text);

    std::vector<RunningProgram> programs_;
    QListWidget* list_;
    QLabel* no_match_;
};

} // namespace stuttometer::launcher
