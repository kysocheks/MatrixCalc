#include "matrix_view.h"
#include "matrix_model.h"
#include "theme.h"
#include "main_control(1)/error_codes.h"
#include "matrix_operations/matrix_operations.h"

#include <QDialog>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QScrollBar>
#include <QTableView>
#include <QToolTip>
#include <QVBoxLayout>

namespace
{
// Маленькую матрицу располагаем по центру таблицы.
class Grid : public QTableView
{
public:
    QSize minimumSizeHint() const override { return {80, 80}; }
    QSize sizeHint() const override { return maximumSize().boundedTo({1200, 900}); }
};
}

MatrixView::MatrixView(QWidget* parent) : QWidget(parent)
{
    model = new MatrixModel(this);
    table = new Grid;
    table->setObjectName("matrixTable");
    table->setModel(model);
    table->setWordWrap(false);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setFrameShape(QFrame::NoFrame);

    for (auto header : {table->horizontalHeader(), table->verticalHeader()})
    {
        header->setMinimumSectionSize(22);
        header->setSectionResizeMode(QHeaderView::Fixed);
    }

    // Метка поверх сетки не сдвигает столбцы и помещается даже над матрицей 1 × 1.
    fullValue = new QLabel(this);
    fullValue->setObjectName("fullValue");
    fullValue->setAlignment(Qt::AlignCenter);
    fullValue->setAttribute(Qt::WA_TransparentForMouseEvents);
    fullValue->hide();

    table->installEventFilter(this);
    table->viewport()->installEventFilter(this);

    for (auto bar : {table->horizontalScrollBar(), table->verticalScrollBar()})
        connect(bar, &QScrollBar::valueChanged, fullValue, &QLabel::hide);
    connect(table, &QTableView::doubleClicked, this, &MatrixView::show_value);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(table, 1, Qt::AlignCenter);

    empty = new QLabel("Нет ненулевых элементов");
    layout->addWidget(empty, 1, Qt::AlignCenter);

    layout->addLayout(create_paging());
    layout->addLayout(create_tools());
}

QHBoxLayout* MatrixView::create_paging()
{
    QHBoxLayout* paging = new QHBoxLayout;
    previous = make_button("‹", "previousPage");
    next = make_button("›", "nextPage");
    page = new QLabel;

    paging->addWidget(previous);
    paging->addWidget(page, 1, Qt::AlignCenter);
    paging->addWidget(next);

    connect(previous, &QPushButton::clicked, this, [this] { change_page(-1); });
    connect(next, &QPushButton::clicked, this, [this] { change_page(1); });

    return paging;
}

QHBoxLayout* MatrixView::create_tools()
{
    tools = new QHBoxLayout;
    tools->setSpacing(5);

    IconButton* plus = new IconButton(Icon::Plus, "Увеличить", "zoomIn");
    IconButton* minus = new IconButton(Icon::Minus, "Уменьшить", "zoomOut");
    compact = new IconButton(Icon::Compact, "Скрыть пустые строки и столбцы", "compact");
    list = new IconButton(Icon::List, "Показать узлы в памяти по столбцам", "list");
    compact->setCheckable(true);
    list->setCheckable(true);

    tools->addWidget(plus);
    tools->addWidget(minus);
    tools->addWidget(compact);
    tools->addWidget(list);
    tools->addStretch();

    auto zoom = [=](int delta)
    {
        cell = qBound(24, cell + delta, 120);
        plus->setEnabled(cell < 120);
        minus->setEnabled(cell > 24);
        adjust_table();
    };
    connect(plus, &QPushButton::clicked, this, [zoom] { zoom(6); });
    connect(minus, &QPushButton::clicked, this, [zoom] { zoom(-6); });

    connect(list, &QPushButton::clicked, this, &MatrixView::change_mode);
    connect(compact, &QPushButton::clicked, this, &MatrixView::change_mode);
    return tools;
}

void MatrixView::show_value(const QModelIndex& index)
{
    if (model->list && index.column() != 3)
        return;

    const QString value = index.data(Qt::ToolTipRole).toString();
    if (value.isEmpty())
        return;

    QToolTip::hideText();
    fullValue->setText(value);

    const QRect rect = table->visualRect(index);
    const QPoint center = table->viewport()->mapTo(this, rect.center());
    const QSize size = fullValue->sizeHint().expandedTo(rect.size()).boundedTo(this->size());

    fullValue->resize(size);
    fullValue->move(qBound(0, center.x() - size.width() / 2, width() - size.width()),
                    qBound(0, center.y() - size.height() / 2, height() - size.height()));
    fullValue->raise();
    fullValue->show();
}

bool MatrixView::eventFilter(QObject* watched, QEvent* event)
{
    if (fullValue->isVisible())
    {
        if (event->type() == QEvent::ToolTip)
            return true;
        if (event->type() == QEvent::KeyPress)
        {
            fullValue->hide();
            if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape)
                return true;
        }
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::FocusOut ||
            event->type() == QEvent::Hide || event->type() == QEvent::Resize)
            fullValue->hide();
    }
    return QWidget::eventFilter(watched, event);
}

void MatrixView::set_matrix(MatrixPtr matrix)
{
    fullValue->hide();
    compact->setChecked(false);
    compact->setEnabled(true);
    list->setChecked(false);

    model->set_matrix(std::move(matrix));
    if (model->source)
        change_page(0);
    else
        update_paging();
}

void MatrixView::change_page(int delta)
{
    int code = model->load(model->page + delta);
    if (code != OK)
    {
        show_message(this, "Просмотр матрицы", error_text(code));
        return;
    }

    table->scrollToTop();
    update_paging();
}

void MatrixView::update_paging()
{
    bool hasNext = model->has_next();
    bool multi = model->page > 0 || hasNext;

    previous->setVisible(multi);
    previous->setEnabled(model->page > 0);
    next->setVisible(multi);
    next->setEnabled(hasNext);
    page->setVisible(multi);
    page->setText(QString("Часть %1").arg(model->page + 1));
    adjust_table();
}

void MatrixView::set_precision(int digits)
{
    model->precision = digits;
    fullValue->hide();
    table->viewport()->update();
}

void MatrixView::change_mode()
{
    model->set_mode(this, list->isChecked(), compact->isChecked());
    list->setChecked(model->list);
    compact->setChecked(model->compact);
    compact->setEnabled(!model->list);
    update_paging();
}

void MatrixView::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    adjust_table();
}

void MatrixView::adjust_table()
{
    fullValue->hide();
    bool blank = model->rowCount() == 0;
    empty->setVisible(blank);
    table->setVisible(!blank);
    if (blank)
        return;

    QHeaderView* rows = table->verticalHeader();
    QHeaderView* cols = table->horizontalHeader();
    rows->setDefaultSectionSize(cell);
    int headerWidth = cols->fontMetrics()
        .horizontalAdvance(QString::number(model->source->cols)) + 8;
    cols->setDefaultSectionSize(qMax(cell, headerWidth));

    if (model->list)
    {
        table->setColumnWidth(0, 168);
        table->setColumnWidth(1, 80);
        table->setColumnWidth(2, 80);
        table->setColumnWidth(3, 118);
    }

    int w = cols->length() + rows->sizeHint().width();
    int h = rows->length() + cols->sizeHint().height();
    int maxH = qMax(80, height() - 48 - (page->isHidden() ? 0 : 46));
    table->setMaximumSize(qMin(width(), w + (h > maxH ? 12 : 2)),
                          qMin(maxH, h + (w > width() ? 12 : 2)));
}

bool show_matrix(QWidget* parent, MatrixPtr matrix, int precision, bool result)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(result ? "Результат вычисления" : "Просмотр матрицы");
    dialog.resize(parent->window()->size());

    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    MatrixView* view = new MatrixView;
    layout->addWidget(view, 1);
    view->set_precision(precision);
    view->set_matrix(matrix);

    QHBoxLayout* actions = new QHBoxLayout;
    layout->addLayout(actions);
    actions->addWidget(new QLabel(QString("%1 × %2   •   Ненулевых элементов: %3")
        .arg(matrix->rows).arg(matrix->cols).arg(matrix->nonZeroCount)));
    actions->addStretch();

    if (result)
    {
        QPushButton* use = primary_button("Продолжить с этой матрицей", "useResult");
        use->setEnabled(canContinue(matrix.get()));
        if (!use->isEnabled())
            use->setToolTip(error_text(TOO_DENSE));
        actions->addWidget(use);
        QObject::connect(use, &QPushButton::clicked, &dialog, &QDialog::accept);
    }

    QPushButton* save = make_button("Экспорт", "export");
    QPushButton* close = new QPushButton("Закрыть");
    actions->addWidget(save);
    actions->addWidget(close);

    QObject::connect(save, &QPushButton::clicked, &dialog, [&] { export_matrix(&dialog, matrix); });
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);

    return dialog.exec() == QDialog::Accepted;
}
