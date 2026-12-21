#include "matrix_panel.h"
#include "theme.h"
#include "main_control(1)/matrix_controller.h"

#include <QHeaderView>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <cmath>
#include <set>

static QLineEdit* integer_field(const QString& hint, int min, int max)
{
    QLineEdit* field = new QLineEdit;
    field->setPlaceholderText(hint);
    field->setAccessibleName(hint);

    QIntValidator* validator = new QIntValidator(min, max, field);
    QLocale locale = QLocale::c();
    locale.setNumberOptions(QLocale::RejectGroupSeparator);
    validator->setLocale(locale);

    field->setValidator(validator);
    field->setMaxLength(QString::number(max).size());
    field->setAlignment(Qt::AlignCenter);
    return field;
}

QWidget* MatrixPanel::editor()
{
    QWidget* widget = new QWidget;
    QVBoxLayout* layout = new QVBoxLayout(widget);
    layout->setContentsMargins(2, 2, 2, 2);

    QHBoxLayout* dimensions = new QHBoxLayout;
    rows = integer_field("Строки", 1, 100000);
    cols = integer_field("Столбцы", 1, 100000);
    dimensions->addWidget(rows);
    dimensions->addWidget(new QLabel("×"));
    dimensions->addWidget(cols);
    layout->addLayout(dimensions);

    limit = make_label("", "muted");
    limit->setWordWrap(true);
    layout->addWidget(limit);

    connect(rows, &QLineEdit::textChanged, this, &MatrixPanel::update_limit);
    connect(cols, &QLineEdit::textChanged, this, &MatrixPanel::update_limit);

    generation = new QWidget;
    QVBoxLayout* fill = new QVBoxLayout(generation);
    fill->setContentsMargins(0, 12, 0, 0);
    fill->addWidget(new QLabel("Количество ненулевых элементов"));
    count = integer_field("Количество", 0, 1000000000);
    fill->addWidget(count);
    fill->addStretch();
    layout->addWidget(generation, 1);

    manual = manual_input();
    layout->addWidget(manual, 1);

    QHBoxLayout* bottom = new QHBoxLayout;
    QPushButton* back = new QPushButton("Назад");
    back->setFlat(true);

    IconButton* confirm = new IconButton(Icon::Confirm, "Создать матрицу");
    confirm->setProperty("primary", true);
    confirm->setFixedWidth(66);

    bottom->addWidget(back);
    bottom->addStretch();
    bottom->addWidget(confirm);
    layout->addLayout(bottom);

    connect(back, &QPushButton::clicked, this, [this] { stack->setCurrentWidget(menu); });
    connect(confirm, &QPushButton::clicked, this, &MatrixPanel::submit);
    return widget;
}

QWidget* MatrixPanel::manual_input()
{
    QWidget* widget = new QWidget;
    QVBoxLayout* input = new QVBoxLayout(widget);
    input->setContentsMargins(0, 0, 0, 0);

    entries = new QTableWidget(0, 3);
    entries->setHorizontalHeaderLabels({"Строка", "Столбец", "Значение"});
    entries->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    entries->verticalHeader()->hide();
    entries->setSelectionMode(QAbstractItemView::SingleSelection);
    entries->setEditTriggers(QAbstractItemView::AllEditTriggers);
    input->addWidget(entries);

    QHBoxLayout* buttons = new QHBoxLayout;
    IconButton* plus = new IconButton(Icon::Plus, "Добавить элемент");
    IconButton* minus = new IconButton(Icon::Minus, "Удалить выбранный элемент");
    buttons->addWidget(plus);
    buttons->addWidget(minus);
    buttons->addStretch();
    input->addLayout(buttons);

    connect(plus, &QPushButton::clicked, this, &MatrixPanel::add_row);
    connect(minus, &QPushButton::clicked, this, &MatrixPanel::remove_row);

    return widget;
}

void MatrixPanel::clear_input()
{
    entries->setRowCount(0);
    rows->clear();
    cols->clear();
    count->clear();
}

void MatrixPanel::begin_input(bool random)
{
    generation->setVisible(random);
    manual->setVisible(!random);
    if (!random && !entries->rowCount())
        add_row();

    update_limit();
    stack->setCurrentWidget(form);
    rows->setFocus();
}

void MatrixPanel::update_limit()
{
    long long max = rows->text().toLongLong() * cols->text().toLongLong() / 10;
    if (rows->hasAcceptableInput() && cols->hasAcceptableInput())
        limit->setText(QString("До %1 ненулевых элементов (10%)").arg(max));
    else
        limit->setText("Размер по каждой оси от 1 до 100 000");
}

void MatrixPanel::add_row()
{
    int row = entries->rowCount();
    entries->insertRow(row);

    for (int i = 0; i < 3; i++)
    {
        QTableWidgetItem* item = new QTableWidgetItem;
        item->setTextAlignment(Qt::AlignCenter);
        entries->setItem(row, i, item);
    }

    entries->setCurrentCell(row, 0);
    entries->scrollToBottom();
}

void MatrixPanel::remove_row()
{
    entries->removeRow(entries->currentRow());
}

bool MatrixPanel::read_entries(int r, int c, std::vector<Entry>& mas)
{
    // Проверяем повторы прямо в форме, чтобы сразу показать строку с ошибкой.
    std::set<std::pair<int, int>> seen;

    for (int i = 0; i < entries->rowCount(); i++)
    {
        QString a = entries->item(i, 0)->text().trimmed();
        QString b = entries->item(i, 1)->text().trimmed();
        QString v = entries->item(i, 2)->text().trimmed();
        if (a.isEmpty() && b.isEmpty() && v.isEmpty())
            continue;

        int row = a.toInt();
        int col = b.toInt();
        bool valid;
        float number = v.replace(',', '.').toFloat(&valid);

        QString error;
        if (row < 1 || row > r || col < 1 || col > c)
            error = QString("Укажите строку от 1 до %1 и столбец от 1 до %2.").arg(r).arg(c);
        else if (!valid || !std::isfinite(number) || number == 0)
            error = "Введите конечное ненулевое число.";
        else if (!seen.emplace(row, col).second)
            error = "Такие координаты уже заданы.";

        if (!error.isEmpty())
        {
            entries->setCurrentCell(i, 0);
            show_message(this, QString("Элемент %1").arg(i + 1), error);
            return false;
        }

        // В форме нумерация с единицы, в матрице с нуля.
        mas.push_back({row - 1, col - 1, number});
    }
    return true;
}

void MatrixPanel::submit()
{
    if (!rows->hasAcceptableInput() || !cols->hasAcceptableInput())
    {
        show_message(this, "Размер матрицы", "Укажите от 1 до 100 000 строк и столбцов.");
        return;
    }

    int r = rows->text().toInt();
    int c = cols->text().toInt();
    long long max = 1LL * r * c / 10;
    bool random = !generation->isHidden();
    std::vector<Entry> mas;
    long long n;

    if (!random && !read_entries(r, c, mas))
        return;

    if (random)
        n = count->text().toLongLong();
    else
        n = mas.size();

    if ((random && !count->hasAcceptableInput()) || n > max)
    {
        show_message(this, "Количество элементов",
            QString("Для размера %1 × %2 допустимо от 0 до %3 ненулевых элементов.").arg(r).arg(c).arg(max));
        return;
    }

    // К этому моменту все значения считаны из полей. Рабочий поток получает
    // только числа и массив элементов, обращаться к виджетам ему не нужно.
    MatrixPtr result = run_matrix_job(this, "Формирование матрицы…", [&](Matrix*& out)
    {
        MatrixController controller;
        if (random)
            return controller.generateMatrix(r, c, n, out);
        return controller.buildMatrix(r, c, n, mas.data(), n, out);
    });

    if (result)
        set_matrix(result);
}
