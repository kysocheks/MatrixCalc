#pragma once

#include "tasks.h"
#include <QWidget>

class QHBoxLayout;
class QTableView;
class QPushButton;
class QLabel;
class MatrixModel;
class QModelIndex;

class MatrixView : public QWidget
{
public:
    explicit MatrixView(QWidget* parent = nullptr);
    void set_matrix(MatrixPtr matrix);
    void set_precision(int digits);
    QHBoxLayout* tools;

private:
    QHBoxLayout* create_paging();
    QHBoxLayout* create_tools();

    void show_value(const QModelIndex& index);
    void change_mode();
    void adjust_table();
    void change_page(int delta);
    void update_paging();
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

    MatrixModel* model;
    QTableView* table;
    QPushButton* compact;
    QPushButton* list;
    QPushButton* previous;
    QPushButton* next;
    QLabel* page;
    QLabel* empty;
    QLabel* fullValue;
    int cell = 32;
};

bool show_matrix(QWidget* parent, MatrixPtr matrix, int precision, bool result);
