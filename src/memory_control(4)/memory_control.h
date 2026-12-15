#pragma once

#include "../main_control(1)/matrix.h"
#include <fstream>

// создать матрицу без узлов; result должен быть nullptr
int createMatrix(int rows, int cols, Matrix*& result);

// получить свободный узел из блока матрицы
Node* allocateNode(Matrix& matrix) noexcept;

// Создать и вставить узел. Для каждой матрицы начинаем с lastCol = nullptr и lastNode = nullptr.
// После успешной вставки сохраняем в них столбец и новый узел.
int insertElement(
    Matrix* matrix,
    int row,
    int col,
    double value,
    Colhead*& lastCol,
    Node*& lastNode
);

// считать файл и создать узлы; result должен быть nullptr
int loadMatrixDirect(
    int rows,
    int cols,
    long long expected,
    std::ifstream& file,
    Matrix*& result
);

int saveMatrixToFile(const Matrix* matrix, const char* path);

// удалить матрицу
void deleteMatrix(Matrix*& matrix);

