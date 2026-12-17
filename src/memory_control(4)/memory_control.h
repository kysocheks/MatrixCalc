#pragma once

#include "../main_control(1)/matrix.h"
#include <fstream>

// Получить адрес узла по его компактному идентификатору.
Node* getNode(const Matrix& matrix, NodeId id) noexcept;

// Получить первый узел столбца.
Node* getFirstNode(const Matrix& matrix, const Colhead* column) noexcept;

// Получить следующий узел связного списка.
Node* getNextNode(const Matrix& matrix, const Node* node) noexcept;

// Получить свободный узел из блока матрицы.
// id получает NodeId нового узла.
Node* allocateNode(Matrix& matrix, NodeId& id) noexcept;

// Создать и вставить узел.
int insertElement(Matrix* matrix, int row, int col, double value);

// Создать матрицу без узлов; result должен быть nullptr.
int createMatrix(int rows, int cols, Matrix*& result);

// Считать файл и создать узлы; result должен быть nullptr.
int loadMatrixDirect(
    int rows,
    int cols,
    long long expected,
    std::ifstream& file,
    Matrix*& result
);

int saveMatrixToFile(const Matrix* matrix, const char* path);

// Удалить матрицу.
void deleteMatrix(Matrix*& matrix);
