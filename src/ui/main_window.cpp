#include "main_window.h"
#include "matrix_panel.h"
#include "matrix_view.h"
#include "theme.h"
#include "matrix_operations/matrix_operations.h"
#include "main_control(1)/error_codes.h"

#include <QDialog>
#include <QLabel>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

MainWindow::MainWindow()
{
    setWindowTitle("MatrixCalc");
    resize(1024, 800);
    setMinimumSize(820, 620);

    apply_theme();
    precision = qBound(0, QSettings().value("precision", 5).toInt(), 9);

    QWidget* body = new QWidget;
    setCentralWidget(body);
    QHBoxLayout* layout = new QHBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(create_menu());

    QVBoxLayout* workspace = new QVBoxLayout;
    layout->addLayout(workspace, 1);
    workspace->setContentsMargins(24, 8, 24, 24);
    workspace->setSpacing(0);

    workspace->addLayout(create_header());
    workspace->addSpacing(20);
    workspace->addLayout(create_panels(), 7);
    workspace->addStretch(2);
    workspace->addSpacing(12);

    equals = primary_button("=");
    equals->setAccessibleName("Вычислить");
    equals->setFixedSize(126, 54);
    equals->setToolTip("Вычислить");
    connect(equals, &QPushButton::clicked, this, &MainWindow::calculate);
    workspace->addWidget(equals, 0, Qt::AlignRight);

    select(Add);
}

QHBoxLayout* MainWindow::create_header()
{
    QHBoxLayout* top = new QHBoxLayout;
    top->addStretch();

    IconButton* preferences = new IconButton(Icon::Settings, "Настройки");
    IconButton* info = new IconButton(Icon::Help, "Справка");
    preferences->setFlat(true);
    info->setFlat(true);
    top->addWidget(preferences);
    top->addWidget(info);

    connect(preferences, &QPushButton::clicked, this, &MainWindow::settings);
    connect(info, &QPushButton::clicked, this, &MainWindow::help);
    return top;
}

QHBoxLayout* MainWindow::create_panels()
{
    panels = new QHBoxLayout;
    panels->setSpacing(4);

    left = new MatrixPanel;
    right = new MatrixPanel;

    swap = new IconButton(Icon::Swap, "Поменять матрицы местами");
    swap->setFlat(true);

    panels->addStretch(0);
    panels->addWidget(left, 1);
    panels->addWidget(swap, 0, Qt::AlignVCenter);
    panels->addWidget(right, 1);
    panels->addStretch(0);

    for (auto panel : {left, right})
    {
        panel->set_precision(precision);
        panel->changed = [this] { update_actions(); };
    }
    connect(swap, &QPushButton::clicked, this, &MainWindow::swap_panels);
    return panels;
}

QWidget* MainWindow::create_menu()
{
    QFrame* sidebar = new QFrame;
    sidebar->setObjectName("sidebar");
    sidebar->setFixedWidth(148);

    QVBoxLayout* nav = new QVBoxLayout(sidebar);
    nav->setContentsMargins(0, 62, 0, 0);
    nav->setSpacing(0);

    QStringList names{"Сложение", "Вычитание", "Умножение", "Обратная\nматрица"};
    QStringList symbols{"+", "−", "×", "A⁻¹"};

    for (int i = 0; i < 4; i++)
    {
        QPushButton* button = new QPushButton;
        button->setAccessibleName(names[i]);
        button->setProperty("nav", true);
        button->setCheckable(true);
        button->setAutoExclusive(true);
        button->setCursor(Qt::PointingHandCursor);
        button->setFixedHeight(94);

        QVBoxLayout* content = new QVBoxLayout(button);
        content->setContentsMargins(18, 8, 4, 8);
        content->setSpacing(0);

        content->addWidget(make_label(symbols[i], "symbol"));
        content->addWidget(new QLabel(names[i]));

        nav->addWidget(button);
        buttons[i] = button;
        connect(button, &QPushButton::clicked, this, [this, i] { select(Operation(i)); });
    }

    nav->addStretch();

    return sidebar;
}

// Меняем местами сами панели. Так матрицы не копируются, а у каждой
// сохраняются выбранный масштаб и текущая страница.
void MainWindow::swap_panels()
{
    panels->removeWidget(left);
    panels->removeWidget(right);

    MatrixPanel* temp = left;
    left = right;
    right = temp;

    panels->insertWidget(1, left, 1);
    panels->insertWidget(3, right, 1);
    update_actions();
}

void MainWindow::select(Operation op)
{
    operation = op;
    buttons[op]->setChecked(true);

    bool single = op == Invert;
    right->setVisible(!single);

    auto policy = swap->sizePolicy();
    policy.setRetainSizeWhenHidden(!single);
    swap->setSizePolicy(policy);

    // При одной матрице оставляем одинаковые отступы по краям.
    panels->setStretch(0, single ? 1 : 0);
    panels->setStretch(1, single ? 4 : 1);
    panels->setStretch(4, single ? 1 : 0);
    update_actions();
}

void MainWindow::update_actions()
{
    MatrixPtr a = left->matrix();
    MatrixPtr b = right->matrix();
    swap->setVisible(operation != Invert && (a || b));

    bool ready = canContinue(a.get());
    if (operation != Invert)
        ready = ready && canContinue(b.get());
    equals->setEnabled(ready);
}

void MainWindow::calculate()
{
    MatrixPtr a = left->matrix();
    MatrixPtr b = right->matrix();

    // Задача получает ссылки на обе матрицы и выбранную операцию в момент нажатия «=».
    MatrixPtr result = run_matrix_job(this, "Вычисление…", [a, b, op = operation](Matrix*& out) -> int
    {
        switch (op)
        {
        case Add: return addMatrices(a.get(), b.get(), out);
        case Subtract: return subtractMatrices(a.get(), b.get(), out);
        case Multiply: return multiplyMatrices(a.get(), b.get(), out, confirm_large_result);
        case Invert: return invertMatrix(a.get(), out, confirm_large_result);
        }
        return INVALID_ARGUMENT;
    });

    // Заменяем исходные данные только по кнопке «Продолжить с этой матрицей».
    // Если просто закрыть окно результата, обе панели останутся прежними.
    if (result && show_matrix(this, result, precision, true))
    {
        left->set_matrix(result);
        right->set_matrix({});
        select(Add);
    }
}

void MainWindow::settings()
{
    QDialog dialog(this);
    dialog.setWindowTitle("Настройки");
    dialog.setMinimumWidth(390);

    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(15);

    layout->addWidget(new QLabel("Знаков после запятой при отображении"));
    QSpinBox* digits = new QSpinBox;
    digits->setRange(0, 9);
    digits->setValue(precision);
    layout->addWidget(digits);

    QPushButton* apply = primary_button("Применить");
    layout->addWidget(apply, 0, Qt::AlignRight);
    connect(apply, &QPushButton::clicked, &dialog, &QDialog::accept);

    if (dialog.exec() != QDialog::Accepted)
        return;

    precision = digits->value();
    QSettings().setValue("precision", precision);
    left->set_precision(precision);
    right->set_precision(precision);
}

void MainWindow::help()
{
    show_message(this, "Справка", read_text(":/help.txt"));
}
