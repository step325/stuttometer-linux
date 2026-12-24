#include "linux/launcher/process_dialog.hpp"

#include <algorithm>

#include <QHBoxLayout>
#include <QLineEdit>
#include <QVBoxLayout>

#include <unistd.h>

#include "linux/launcher/look.hpp"
#include "linux/launcher/strings.hpp"
#include "linux/launcher/widgets.hpp"
#include "linux/platform_internal.hpp"

namespace stuttometer::launcher {

std::vector<RunningProgram> list_own_programs() {
    std::vector<linux_impl::ProcEntry> processes;
    linux_impl::scan_processes(processes);
    std::vector<RunningProgram> own;
    for (const linux_impl::ProcEntry& entry : processes) {
        if (entry.pid == static_cast<uint32_t>(::getpid()) || !linux_impl::is_owned_by(entry.pid, ::getuid())) continue;
        own.push_back({entry.pid, QString::fromStdString(entry.name)});
    }
    std::sort(own.begin(), own.end(), [](const RunningProgram& a, const RunningProgram& b) {
        const int order = a.name.compare(b.name, Qt::CaseInsensitive);
        return order != 0 ? order < 0 : a.pid < b.pid;
    });
    return own;
}

ProcessDialog::ProcessDialog(std::vector<RunningProgram> programs, QWidget* parent)
    : QDialog(parent), programs_(std::move(programs)), list_(new QListWidget),
      no_match_(make_label(say(text::PROCESS_NO_MATCH), TextRole::HINT, "no_match")) {
    setWindowTitle(say(text::PROCESS_TITLE));
    resize(460, 480);
    list_->setObjectName(QStringLiteral("processes"));
    for (const RunningProgram& program : programs_) {
        new QListWidgetItem(say(text::PROCESS_ENTRY).arg(program.name, QString::number(program.pid)), list_);
    }
    auto* search = new QLineEdit;
    search->setObjectName(QStringLiteral("process_filter"));
    search->setPlaceholderText(say(text::PROCESS_FILTER));
    search->setMinimumHeight(measure::CONTROL);
    auto* cancel = make_button(say(text::CANCEL), "cancel");
    auto* accept = make_button(say(text::PROCESS_CHOOSE), "use_process");
    accept->setDefault(true);
    accept->setEnabled(false);
    no_match_->setVisible(programs_.empty());
    connect(search, &QLineEdit::textChanged, this, &ProcessDialog::filter);
    connect(list_, &QListWidget::itemSelectionChanged, this, [this, accept] { accept->setEnabled(chosen().has_value()); });
    connect(list_, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
    connect(accept, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);

    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(accept);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(measure::MARGIN, measure::MARGIN, measure::MARGIN, measure::MARGIN);
    layout->setSpacing(measure::NEAR);
    layout->addWidget(search);
    layout->addWidget(no_match_);
    layout->addWidget(list_, 1);
    layout->addSpacing(measure::NEAR);
    layout->addLayout(buttons);
}

std::optional<RunningProgram> ProcessDialog::chosen() const {
    const QList<QListWidgetItem*> items = list_->selectedItems();
    if (items.isEmpty() || items.front()->isHidden()) return std::nullopt;
    return programs_[static_cast<size_t>(list_->row(items.front()))];
}

void ProcessDialog::filter(const QString& text) {
    list_->clearSelection();
    bool has_match = false;
    for (int row = 0; row < list_->count(); ++row) {
        const bool matches = programs_[static_cast<size_t>(row)].name.contains(text, Qt::CaseInsensitive);
        list_->item(row)->setHidden(!matches);
        has_match = has_match || matches;
    }
    no_match_->setVisible(!has_match);
}

} // namespace stuttometer::launcher
