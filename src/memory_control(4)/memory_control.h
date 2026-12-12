#pragma once

#include "../main_control(1)/matrix.h"
#include <fstream>

// создать матрицу без узлов; result должен быть nullptr
int createMatrix(int rows, int cols, Matrix*& result);

// получить свободный узел из блока матрицы
Node* allocateNode(Matrix& matrix) noexcept;

// создать и вставить узел
int insertElement(Matrix* matrix, int row, int col, double value);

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

