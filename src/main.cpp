#include "main_control(1)/matrix_controller.h"
#include "main_control(1)/error_codes.h"
#include "memory_control(4)/memory_control.h"
#include "matrix_operations/matrix_operations.h"

#include <iostream>
#include <iomanip>

// Консольный вывод до подключения интерфейса
void tempOutput(Matrix *matrix)
{
    if (matrix->file != nullptr || static_cast<long long>(matrix->rows) * matrix->cols > 10000)
    {
        std::cout << matrix->rows << " x " << matrix->cols << ", nnz = " << matrix->nonZeroCount << "\n";
        return;
    }
    std::cout << std::fixed << std::setprecision(1);
    for (int row = 0; row < matrix->rows; row++)
    {
        Colhead* col = matrix->first_col;

        for (int currentCol = 0; currentCol < matrix->cols; currentCol++)
        {
            double value = 0.0;

            while (col != nullptr && col->col < currentCol)
            {
                col = col->next;
            }

            if (col != nullptr && col->col == currentCol)
            {
                Node* node = getNode(*matrix, col->first_el);

                while (node != nullptr && node->row < row)
                {
                    node = getNextNode(*matrix, node);
                }

                if (node != nullptr && node->row == row)
                {
                    value = node->value;
                }
            }

            std::cout << value << "\t";
        }

        std::cout << "\n";
    }
}

int main()
{
    MatrixController controller;
    Matrix* matrix = nullptr;
    Matrix* sumResult = nullptr;

    int result = controller.loadMatrixFromFile("files/test.txt", matrix);

    if (result == OK)
    {
        tempOutput(matrix);
        result = addMatrices(matrix, matrix, sumResult);
    }
    if (result == OK)
    {
        std::cout << "result:\n";
        tempOutput(sumResult);
        result = saveMatrixToFile(sumResult, "files/export.txt");
    }
    if (result != OK)
    {
        std::cout << "error code: " << result << "\n";
    }

    deleteMatrix(matrix);
    deleteMatrix(sumResult);
    return result;
}
