#pragma once

// The few widgets that the pages share. Every label shows plain text: names and messages come from others.

#include <QAbstractButton>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QString>

namespace stuttometer::launcher {

enum class TextRole { TITLE, HEADING, NORMAL, HINT };

QLabel* make_label(const QString& text, TextRole role = TextRole::NORMAL, const char* object_name = "");
QPushButton* make_button(const QString& text, const char* object_name);

// A line to copy into another program, and the button that copies it.
QWidget* make_copy_row(QLineEdit* line, const QString& button_text, const char* button_name);

// Two columns as wide on every page: names at the left, what they belong to at the right.
QGridLayout* make_side_grid();
QLabel* make_side_name(const char* text);

// Puts a widget below a radio button or a check box, beginning where its text begins.
QHBoxLayout* under_the_text_of(const QAbstractButton* button, QWidget* widget);

// Lets a label break words that are longer than any line: names of games and files.
QString breakable(const QString& text);

} // namespace stuttometer::launcher
