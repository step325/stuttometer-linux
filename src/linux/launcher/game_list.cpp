#include "linux/launcher/game_list.hpp"

#include <algorithm>

#include <QApplication>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include "linux/launcher/look.hpp"
#include "linux/launcher/strings.hpp"
#include "linux/launcher/verdict_texts.hpp"
#include "linux/launcher/widgets.hpp"

namespace stuttometer::launcher {

namespace {

constexpr int STATUS_ROLE = Qt::UserRole, SIGN_ROLE = Qt::UserRole + 1;
constexpr int PADDING = 10;
constexpr int SIGN_SIZE = 16;
constexpr int SIDE = measure::MARGIN - 4;  // the signs stand below the title

// Two lines in one item: the game, and what is known about its anti-cheat with the sign of the page.
class GameDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override {
        return {0, 2 * option.fontMetrics.height() + 2 * PADDING + 2};
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const QPalette& palette = option.palette;
        const bool is_selected = option.state.testFlag(QStyle::State_Selected);
        const QColor back = is_selected ? chosen_back(palette) : palette.color(QPalette::Base);
        painter->save();
        painter->fillRect(option.rect, back);
        if (option.state.testFlag(QStyle::State_HasFocus)) {
            painter->setPen(QPen(palette.color(QPalette::Highlight), 2));
            painter->drawRect(option.rect.adjusted(1, 1, -1, -1));
        }
        const QColor text = palette.color(QPalette::Text);
        const int line = option.fontMetrics.height(), left = option.rect.left() + SIDE + SIGN_SIZE + measure::NEAR;
        const auto write = [&](int top, const QVariant& words, const QColor& color) {
            const QRect place(left, top, option.rect.right() - PADDING - left, line);
            painter->setPen(color);
            painter->drawText(place, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                              option.fontMetrics.elidedText(words.toString(), Qt::ElideRight, place.width()));
        };
        painter->setFont(option.font);
        const int top = option.rect.top() + PADDING;
        write(top, index.data(Qt::DisplayRole), text);
        write(top + line + 2, index.data(STATUS_ROLE), mix(text, back, 0.25));
        const QRectF sign(option.rect.left() + SIDE, top + (line - SIGN_SIZE) / 2.0, SIGN_SIZE, SIGN_SIZE);
        draw_sign(*painter, sign, static_cast<Sign>(index.data(SIGN_ROLE).toInt()), {back, text});
        painter->restore();
    }
};

} // namespace

GameList::GameList(QWidget* parent) : QWidget(parent), list_(new QListWidget) {
    list_->setObjectName(QStringLiteral("games"));
    list_->setItemDelegate(new GameDelegate(list_));
    list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->setFrameShape(QFrame::NoFrame);
    connect(list_, &QListWidget::itemSelectionChanged, this, &GameList::selection_changed);
    auto* folder = make_button(say(text::OTHER_FOLDER), "choose_game_folder");
    auto* process = make_button(say(text::OTHER_PROCESS), "choose_process");
    connect(folder, &QPushButton::clicked, this, &GameList::folder_requested);
    connect(process, &QPushButton::clicked, this, &GameList::process_requested);

    auto* risks = make_button(say(text::DISCLAIMER_SHOW), "show_disclaimer");
    risks->setFlat(true);
    connect(risks, &QPushButton::clicked, this, &GameList::risks_requested);

    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);
    auto* title = make_label(say(text::GAMES_TITLE), TextRole::HEADING);
    title->setContentsMargins(measure::MARGIN, measure::MARGIN, measure::MARGIN, measure::NEAR);
    auto* buttons = new QVBoxLayout;
    buttons->setContentsMargins(measure::MARGIN, measure::MARGIN / 2, measure::MARGIN, measure::MARGIN / 2);
    buttons->setSpacing(measure::NEAR);
    for (QPushButton* button : {folder, process, risks}) buttons->addWidget(button);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 1, 0);  // for the line at the right
    layout->setSpacing(0);
    layout->addWidget(title);
    layout->addWidget(list_, 1);
    layout->addLayout(buttons);
}

void GameList::paintEvent(QPaintEvent*) {
    QPainter(this).fillRect(QRect(width() - 1, 0, 1, height()), hairline(palette(), QPalette::Window));
}

void GameList::add(const GameEntry& game) {
    const bool is_known = std::any_of(games_.begin(), games_.end(), [&](const GameEntry& item) { return item.target == game.target; });
    if (is_known) return;
    games_.push_back(game);
    new QListWidgetItem(list_);
    show_entry(games_.size() - 1);
}

GameEntry* GameList::find(const CheckTarget& target) {
    const auto found = std::find_if(games_.begin(), games_.end(), [&](const GameEntry& item) { return item.target == target; });
    return found != games_.end() ? &*found : nullptr;
}

void GameList::ask_again(const CheckTarget& target, const QString& name) {
    GameEntry* const game = find(target);
    if (game == nullptr) return;
    if (target.pid > 0) game->name = name;  // the same process id may be another program now
    if (!game->verdict.is_from_capture()) game->verdict = {};
    show_entry(static_cast<size_t>(game - games_.data()));
}

void GameList::select(const CheckTarget& target) {
    const auto found = std::find_if(games_.begin(), games_.end(), [&](const GameEntry& item) { return item.target == target; });
    if (found != games_.end()) list_->setCurrentRow(static_cast<int>(found - games_.begin()));
}

void GameList::set_verdict(const GameVerdict& verdict) {
    for (size_t i = 0; i < games_.size(); ++i) {
        if (games_[i].target != verdict.target()) continue;
        games_[i].verdict = verdict;
        show_entry(i);
    }
}

const GameEntry* GameList::selected() const {
    const QList<QListWidgetItem*> items = list_->selectedItems();  // the list makes its first line current by itself
    return items.isEmpty() ? nullptr : &games_[static_cast<size_t>(list_->row(items.front()))];
}

void GameList::show_entry(size_t index) {
    QListWidgetItem* item = list_->item(static_cast<int>(index));
    const QString status = short_verdict(games_[index].verdict);
    item->setText(games_[index].name);
    item->setData(STATUS_ROLE, status);
    item->setData(SIGN_ROLE, static_cast<int>(sign_of(games_[index].verdict)));
    item->setToolTip(games_[index].name);
    item->setData(Qt::AccessibleTextRole, QString(games_[index].name + ", " + status));
}

} // namespace stuttometer::launcher
