#include "main_control(1)/matrix_controller.h"
#include "main_control(1)/error_codes.h"
#include "memory_control(4)/memory_control.h"
#include "matrix_operations/matrix_operations.h"

#include <iostream>
#include <iomanip>

// Консольный вывод до подключения интерфейса
void tempOutput(Matrix *matrix)
{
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
                Node* node = col->first_el;

                while (node != nullptr && node->row < row)
                {
                    node = node->next;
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

    //int result = controller.generateMatrix(100000,100000,100000000,matrix);
    int result = controller.loadMatrixFromFile("files\\export_100k.txt", matrix);

    if (result == OK)
    {
        std::cout << "Import success\n";
         
        int sumCode = addMatrices(matrix, matrix, sumResult);

        if (sumCode == OK)
        {
            std::cout << "result: \n";
        }
        else
        {
            std::cout << "error code: " << sumCode << "\n";
        }

        //int exportCode = saveMatrixToFile(matrix, "files/export_100k.txt");
        //
        //if (exportCode == OK)
        //{
        //    std::cout << "\nMatrix saved successfully\n";
        //}
        //else
        //{
        //    std::cout << "Export error: " << exportCode << "\n";
        //}
    }
    else
    {
        std::cout << "generate error code: " << result << "\n";
    }

    deleteMatrix(matrix);
    deleteMatrix(sumResult);

    return 0;
}
