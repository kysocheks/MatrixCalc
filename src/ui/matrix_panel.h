#pragma once

#include "tasks.h"
#include <QWidget>
#include <vector>

class QStackedWidget;
class QLabel;
class QLineEdit;
class QTableWidget;
class MatrixView;

class MatrixPanel : public QWidget
{
public:
    explicit MatrixPanel(QWidget* parent = nullptr);
    MatrixPtr matrix() const { return value; }
    void set_matrix(MatrixPtr matrix);
    void set_precision(int digits);
    std::function<void()> changed;

private:
    QWidget* add_button();
    QWidget* choices();
    QWidget* editor();
    QWidget* manual_input();

    void clear_input();
    void begin_input(bool random);
    void update_limit();
    bool read_entries(int r, int c, std::vector<Entry>& mas);
    void submit();
    void import_file();
    void add_row();
    void remove_row();

    MatrixPtr value;
    QStackedWidget* stack;
    QWidget* start;
    QWidget* menu;
    QWidget* form;
    QLabel* stats;
    MatrixView* view;
    int precision = 5;

    QLabel* limit;
    QLineEdit* rows;
    QLineEdit* cols;
    QLineEdit* count;
    QTableWidget* entries;
    QWidget* manual;
    QWidget* generation;
};
