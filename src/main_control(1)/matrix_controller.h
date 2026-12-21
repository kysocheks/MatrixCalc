#pragma once

#include "matrix.h"

#include <string>

// Вызывающий передаёт пустой result и получает готовую матрицу только при успехе.
// После использования её нужно освободить через deleteMatrix.
class MatrixController
{
public:
    // Координаты могут идти в любом порядке. Повторять одну ячейку нельзя.
    int buildMatrix(
        int rows,
        int cols,
        long long expected,
        const Entry* entries,
        long long count,
        Matrix*& result
    );

    // Создаёт ровно count ненулевых элементов в разных ячейках.
    int generateMatrix(
        int rows,
        int cols,
        long long count,
        Matrix*& result
    );

    // Разрешает открыть и плотный результат для просмотра или экспорта.
    int loadMatrixFromFile(
        const std::string& filename,
        Matrix*& result
    );
};
