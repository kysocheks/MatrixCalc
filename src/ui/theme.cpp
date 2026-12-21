#include "theme.h"

#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QLabel>
#include <QPainter>
#include <QStyle>
#include <QVBoxLayout>

QString read_text(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    return QString::fromUtf8(file.readAll()).trimmed();
}

bool show_message(QWidget* parent, const QString& title, const QString& text, bool question)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);

    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(26, 22, 26, 22);
    layout->setSpacing(22);

    QLabel* label = new QLabel(text);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setFixedWidth(410);
    layout->addWidget(label);

    QHBoxLayout* actions = new QHBoxLayout;
    actions->addStretch();
    QPushButton* ok = primary_button(question ? "Продолжить" : "Понятно", "ok");
    if (question)
    {
        QPushButton* cancel = new QPushButton("Отмена");
        cancel->setDefault(true);
        actions->addWidget(cancel);
        QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    }

    actions->addWidget(ok);
    QObject::connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    layout->addLayout(actions);

    return dialog.exec() == QDialog::Accepted;
}

void apply_theme()
{
    QPalette palette = qApp->style()->standardPalette();
    palette.setColor(QPalette::Window, QColor("#252f39"));
    palette.setColor(QPalette::Base, QColor("#2c3844"));
    palette.setColor(QPalette::AlternateBase, QColor("#28323e"));
    palette.setColor(QPalette::Button, QColor("#3c4755"));
    palette.setColor(QPalette::Highlight, QColor("#4296ff"));
    palette.setColor(QPalette::HighlightedText, Qt::white);
    palette.setColor(QPalette::PlaceholderText, QColor("#b4c0cf"));

    for (auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText})
        palette.setColor(role, QColor("#f4f7fc"));
    qApp->setPalette(palette);

    qApp->setStyleSheet(read_text(":/style.qss"));
}

QLabel* make_label(const QString& text, const QString& name)
{
    QLabel* label = new QLabel(text);
    label->setObjectName(name);
    return label;
}

QPushButton* make_button(const QString& text, const QString& name)
{
    QPushButton* button = new QPushButton(text);
    button->setObjectName(name);
    return button;
}

QPushButton* primary_button(const QString& text, const QString& name)
{
    QPushButton* button = make_button(text, name);
    button->setProperty("primary", true);
    return button;
}

IconButton::IconButton(Icon icon, const QString& hint, const QString& name)
    : icon(icon)
{
    setObjectName(name);
    setProperty("iconOnly", true);
    setFixedSize(34, 34);
    setToolTip(hint);
    setAccessibleName(hint);
    setCursor(Qt::PointingHandCursor);
}

void IconButton::paintEvent(QPaintEvent* event)
{
    QPushButton::paintEvent(event);

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(width() / 2., height() / 2.);

    QColor color = isChecked() || isDown() ? Qt::white : palette().buttonText().color();
    if (!isEnabled())
        p.setOpacity(.4);
    p.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));

    switch (icon)
    {
    case Icon::Settings:
        p.drawEllipse(QPoint(), 7, 7);
        p.drawEllipse(QPoint(), 2, 2);
        for (int i = 0; i < 8; i++)
        {
            p.drawLine(0, 7, 0, 10);
            p.rotate(45);
        }
        break;

    case Icon::Help:
        p.drawEllipse(QPoint(), 10, 10);
        p.drawArc(-3, -6, 6, 6, 180 * 16, -270 * 16);
        p.drawLine(0, 0, 0, 2);
        p.drawPoint(0, 6);
        break;

    case Icon::Swap:
        for (int i = 0; i < 2; i++)
        {
            p.drawLine(-9, -3, 9, -3);
            p.drawLine(5, -7, 9, -3);
            p.rotate(180);
        }
        break;

    case Icon::Plus:
    case Icon::Minus:
        p.drawLine(-6, 0, 6, 0);
        if (icon == Icon::Plus)
            p.drawLine(0, -6, 0, 6);
        break;

    case Icon::Compact:
        for (int i = 0; i < 2; i++)
        {
            p.drawLine(-6, -7, 0, -2);
            p.drawLine(6, -7, 0, -2);
            p.rotate(180);
        }
        break;

    case Icon::Expand:
        for (int i = 0; i < 4; i++)
        {
            p.drawLine(-8, -8, -3, -8);
            p.drawLine(-8, -8, -8, -3);
            p.rotate(90);
        }
        break;

    case Icon::Remove:
        p.drawRoundedRect(-6, -5, 12, 14, 2, 2);
        p.drawLine(-8, -5, 8, -5);
        p.drawLine(-2, -8, 2, -8);
        p.drawLine(-2, -1, -2, 5);
        p.drawLine(2, -1, 2, 5);
        break;

    case Icon::List:
        for (int i = -6; i <= 6; i += 6)
        {
            p.drawPoint(-8, i);
            p.drawLine(-3, i, 8, i);
        }
        break;

    case Icon::Confirm:
        p.drawLine(-8, 0, -3, 5);
        p.drawLine(-3, 5, 8, -6);
        break;
    }
}
