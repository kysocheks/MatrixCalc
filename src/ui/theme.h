#pragma once

#include <QPushButton>

class QLabel;

QString read_text(const QString& path);
void apply_theme();
bool show_message(QWidget* parent, const QString& title, const QString& text, bool question = false);

QLabel* make_label(const QString& text, const QString& name);
QPushButton* make_button(const QString& text, const QString& name);
QPushButton* primary_button(const QString& text, const QString& name);

enum class Icon { Settings, Help, Swap, Plus, Minus, Compact, Expand, Remove, List, Confirm };

class IconButton : public QPushButton
{
public:
    IconButton(Icon icon, const QString& hint, const QString& name);
    void paintEvent(QPaintEvent* event) override;

private:
    Icon icon;
};
