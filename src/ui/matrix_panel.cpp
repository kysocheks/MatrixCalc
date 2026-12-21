#include "matrix_panel.h"
#include "matrix_view.h"
#include "theme.h"
#include "main_control(1)/matrix_controller.h"
#include "matrix_operations/matrix_operations.h"

#include <QFileDialog>
#include <QLabel>
#include <QStackedWidget>
#include <QVBoxLayout>

MatrixPanel::MatrixPanel(QWidget* parent) : QWidget(parent)
{
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    // У панели четыре состояния. Переключаем страницы, чтобы при возврате
    // из формы не создавать заново поля ввода и таблицу.
    stack = new QStackedWidget;
    stack->setObjectName("card");
    stack->setContentsMargins(9, 9, 9, 9);
    layout->addWidget(stack, 1);

    start = add_button();
    menu = choices();
    form = editor();
    view = new MatrixView;

    stack->addWidget(start);
    stack->addWidget(menu);
    stack->addWidget(form);
    stack->addWidget(view);

    IconButton* expand = new IconButton(Icon::Expand, "Развернуть матрицу");
    IconButton* remove = new IconButton(Icon::Remove, "Удалить матрицу");
    view->tools->insertWidget(3, expand);
    view->tools->insertWidget(4, remove);

    connect(expand, &QPushButton::clicked, this, [this] { show_matrix(this, value, precision, false); });
    connect(remove, &QPushButton::clicked, this, [this] { set_matrix({}); });

    stats = make_label("", "stats");
    stats->setMargin(12);
    stats->setWordWrap(true);
    stats->setMinimumHeight(68);

    auto policy = stats->sizePolicy();
    policy.setRetainSizeWhenHidden(true);
    stats->setSizePolicy(policy);
    stats->hide();
    layout->addWidget(stats);
}

QWidget* MatrixPanel::add_button()
{
    QPushButton* add = new QPushButton;
    add->setFlat(true);
    add->setAccessibleName("Добавить матрицу");
    add->setCursor(Qt::PointingHandCursor);
    add->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    QVBoxLayout* center = new QVBoxLayout(add);
    center->addStretch();
    center->addWidget(new QLabel("добавить матрицу"), 0, Qt::AlignCenter);
    center->addWidget(make_label("+", "symbol"), 0, Qt::AlignCenter);
    center->addStretch();

    connect(add, &QPushButton::clicked, this, [this] { stack->setCurrentWidget(menu); });
    return add;
}

QWidget* MatrixPanel::choices()
{
    QWidget* widget = new QWidget;
    QVBoxLayout* layout = new QVBoxLayout(widget);
    layout->setContentsMargins(0, 0, 0, 0);

    QPushButton* manualButton = new QPushButton("Ввести элементы\nвручную");
    QPushButton* load = new QPushButton("Загрузить из файла");
    QPushButton* random = new QPushButton("Заполнить\nслучайным образом");

    for (auto button : {manualButton, load, random})
    {
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        layout->addWidget(button, 1);
    }

    QPushButton* cancel = new QPushButton("Отмена");
    cancel->setFlat(true);
    layout->addWidget(cancel);

    connect(cancel, &QPushButton::clicked, this, [this] { stack->setCurrentWidget(start); });
    connect(manualButton, &QPushButton::clicked, this, [this] { begin_input(false); });
    connect(random, &QPushButton::clicked, this, [this] { begin_input(true); });
    connect(load, &QPushButton::clicked, this, &MatrixPanel::import_file);
    return widget;
}

void MatrixPanel::import_file()
{
    QString path = QFileDialog::getOpenFileName(this, "Загрузить матрицу",
        matrix_directory(), "Текстовые файлы (*.txt);;Все файлы (*)");
    if (path.isEmpty())
        return;

    MatrixPtr result = run_matrix_job(this, "Чтение файла…", [&](Matrix*& out)
    {
        return MatrixController().loadMatrixFromFile(path.toStdString(), out);
    });

    if (result)
        set_matrix(result);
}

void MatrixPanel::set_matrix(MatrixPtr matrix)
{
    value = std::move(matrix);
    view->set_matrix(value);

    if (value)
    {
        QString text = QString("Размер матрицы: %1 × %2\nНенулевых элементов: %3")
                           .arg(value->rows).arg(value->cols).arg(value->nonZeroCount);
        if (!canContinue(value.get()))
            text += "\nТолько просмотр и экспорт (заполнено более 10%)";
        stats->setText(text);
        stack->setCurrentWidget(view);
    }
    else
    {
        stats->clear();
        stack->setCurrentWidget(start);
    }

    stats->setVisible(bool(value));
    clear_input();

    // Когда данные и подпись обновлены, главное окно проверит доступность кнопки «=».
    if (changed)
        changed();
}

void MatrixPanel::set_precision(int digits)
{
    precision = digits;
    view->set_precision(digits);
}
