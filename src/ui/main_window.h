#pragma once

#include <QMainWindow>

class MatrixPanel;
class QPushButton;
class QHBoxLayout;

class MainWindow : public QMainWindow
{
public:
    MainWindow();

private:
    enum Operation { Add, Subtract, Multiply, Invert };

    QWidget* create_menu();
    QHBoxLayout* create_header();
    QHBoxLayout* create_panels();

    void swap_panels();
    void select(Operation operation);
    void update_actions();
    void calculate();
    void settings();
    void help();

    Operation operation = Add;
    QPushButton* buttons[4];
    MatrixPanel* left;
    MatrixPanel* right;
    QHBoxLayout* panels;
    QPushButton* swap;
    QPushButton* equals;
    int precision;
};
