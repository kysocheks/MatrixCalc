#include "matrix_operations.h"
#include "../main_control(1)/error_codes.h"
#include "../memory_control(4)/memory_control.h"

#include "../main_control(1)/progress.h"

#include <cmath>
#include <new>
#include <limits>

static int appendResult(Matrix* matrix, int row, int col, double value, Colhead*& lastCol, Node*& lastNode)
{
    if (!std::isfinite(value) || std::fabs(value) > std::numeric_limits<float>::max())
    {
        return NUMERIC_ERROR;
    }

    float number = static_cast<float>(value);
    if (number == 0.0f)
    {
        return OK;
    }
    return appendElement(matrix, row, col, number, lastCol, lastNode);
}

static int combineMatrices(const Matrix* A, const Matrix* B, Matrix*& result, int sign)
{
    if (A == nullptr || B == nullptr)
    {
        return INVALID_MATRIX;
    }
    if (A->rows != B->rows || A->cols != B->cols)
    {
        return SIZE_MISMATCH;
    }
    if (result != nullptr)
    {
        return INVALID_ARGUMENT;
    }
    Matrix* temp = nullptr;
    int code = createMatrix(A->rows, A->cols, temp);
    if (code != OK)
    {
        return code;
    }

    Colhead* lastCol = nullptr;
    Node* lastNode = nullptr;
    MatrixReader readerA(A);
    MatrixReader readerB(B);

    long long processed = 0;
    long long total = A->nonZeroCount + B->nonZeroCount;
    long long nextProgress = 1000000;
    const char* operation = "[Сложение]";
    if (sign < 0)
    {
        operation = "[Вычитание]";
    }

    long long maxCount = static_cast<long long>(A->rows) * A->cols;
    if (total < maxCount)
    {
        maxCount = total;
    }
    code = prepareStorage(temp, maxCount, A->file != nullptr || B->file != nullptr);

    while (code == OK)
    {
        code = readerA.nextPart();
        if (code == OK)
        {
            code = readerB.nextPart();
        }
        const Colhead* colA = readerA.column;
        const Colhead* colB = readerB.column;
        if (code != OK || (colA == nullptr && colB == nullptr))
        {
            break;
        }
        int currentCol;
        Node* nodeA = nullptr;
        Node* nodeB = nullptr;
        if (colB == nullptr || (colA != nullptr && colA->col < colB->col))
        {
            currentCol = colA->col;
        }
        else
        {
            currentCol = colB->col;
        }

        if (colA != nullptr && colA->col == currentCol)
        {
            nodeA = getFirstNode(*readerA.data, colA);
            readerA.column = colA->next;
        }
        if (colB != nullptr && colB->col == currentCol)
        {
            nodeB = getFirstNode(*readerB.data, colB);
            readerB.column = colB->next;
        }

        while ((nodeA != nullptr || nodeB != nullptr) && code == OK)
        {
            int row;
            double value;
            if (nodeB == nullptr || (nodeA != nullptr && nodeA->row < nodeB->row))
            {
                row = nodeA->row;
                value = nodeA->value;
                nodeA = getNextNode(*readerA.data, nodeA);
            }
            else if (nodeA == nullptr || nodeB->row < nodeA->row)
            {
                row = nodeB->row;
                value = sign * static_cast<double>(nodeB->value);
                nodeB = getNextNode(*readerB.data, nodeB);
            }
            else
            {
                row = nodeA->row;
                value = nodeA->value + sign * static_cast<double>(nodeB->value);
                nodeA = getNextNode(*readerA.data, nodeA);
                nodeB = getNextNode(*readerB.data, nodeB);
                processed++;
            }

            processed++;
            code = appendResult(temp, row, currentCol, value, lastCol, lastNode);
        }

        if (code == OK && total >= 1000000 && (processed >= nextProgress || processed == total))
        {
            printProgress(operation, processed, total);
            nextProgress = processed + 1000000;
        }
    }

    if (code == OK)
    {
        code = finishStorage(temp);
    }
    if (code != OK)
    {
        deleteMatrix(temp);
        return code;
    }
    result = temp;

    return OK;
}

int addMatrices(const Matrix* A, const Matrix* B, Matrix*& result)
{
    return combineMatrices(A, B, result, 1);
}

int subtractMatrices(const Matrix* A, const Matrix* B, Matrix*& result)
{
    return combineMatrices(A, B, result, -1);
}

int multiplyMatrices(const Matrix* A, const Matrix* B, Matrix*& result)
{
    if (A == nullptr || B == nullptr)
    {
        return INVALID_MATRIX;
    }
    if (A->file != nullptr || B->file != nullptr)
    {
        return RESOURCES_ERROR;
    }
    if (A->rows < 1 || A->rows > 100000 || A->cols < 1 || A->cols > 100000 ||
        B->rows < 1 || B->rows > 100000 || B->cols < 1 || B->cols > 100000)
    {
        return INVALID_SIZE;
    }
    if (A->cols != B->rows)
    {
        return SIZE_MISMATCH;
    }
    if (result != nullptr)
    {
        return INVALID_ARGUMENT;
    }

    Matrix* temp = nullptr;
    int code = createMatrix(A->rows, B->cols, temp);
    if (code != OK)
    {
        return code;
    }

    double* sums = new (std::nothrow) double[A->rows]();

    Colhead** columnIndex = new (std::nothrow) Colhead*[A->cols];

    if (sums == nullptr || columnIndex == nullptr)
    {
        delete[] sums;
        delete[] columnIndex;
        deleteMatrix(temp);
        return MEMORY_ERROR;
    }

    for (int i = 0; i < A->cols; i++)
    {
        columnIndex[i] = nullptr;
    }

    // Для B[k, j] нужен столбец k матрицы A.
    Colhead* columnA = A->first_col;

    while (columnA != nullptr && code == OK)
    {
        if (columnA->col < 0 || columnA->col >= A->cols)
        {
            code = INVALID_ARGUMENT;
        }
        else
        {
            columnIndex[columnA->col] = columnA;
        }
        columnA = columnA->next;
    }

    Colhead* lastCol = nullptr;
    Node* lastNode = nullptr;

    Colhead* columnB = B->first_col;

    while (columnB != nullptr && code == OK)
    {
        if (columnB->col < 0 || columnB->col >= B->cols)
        {
            code = INVALID_ARGUMENT;
        }
        int firstRow = A->rows;
        int lastRow = -1;
        Node* nodeB = getNode(*B, columnB->first_el);

        while (nodeB != nullptr && code == OK)
        {
            int k = nodeB->row;
            double v = nodeB->value;

            Colhead* currentColumnA = nullptr;
            if (k < 0 || k >= A->cols)
            {
                code = INVALID_ARGUMENT;
            }
            else
            {
                currentColumnA = columnIndex[k];
            }

            if (currentColumnA != nullptr)
            {
                Node* nodeA = getFirstNode(*A, currentColumnA);
                if (nodeA != nullptr && nodeA->row < firstRow)
                {
                    firstRow = nodeA->row;
                }

                while (nodeA != nullptr && code == OK)
                {
                    int i = nodeA->row;

                    if (i < 0 || i >= A->rows)
                    {
                        code = INVALID_ARGUMENT;
                    }
                    else
                    {
                        if (i > lastRow)
                        {
                            lastRow = i;
                        }
                        double term = nodeA->value * v;

                        if (!std::isfinite(term))
                        {
                            code = NUMERIC_ERROR;
                        }
                        else
                        {
                            sums[i] += term;

                            if (!std::isfinite(sums[i]))
                            {
                                code = NUMERIC_ERROR;
                            }
                        }
                    }

                    nodeA = getNextNode(*A, nodeA);
                }
            }

            nodeB = getNextNode(*B, nodeB);
        }

        // Обнуляем только строки, которые могли попасть в результат.
        for (int i = firstRow; i <= lastRow && code == OK; i++)
        {
            code = appendResult(temp, i, columnB->col, sums[i], lastCol, lastNode);
            sums[i] = 0;
        }

        columnB = columnB->next;
    }

    delete[] columnIndex;
    delete[] sums;

    if (code != OK)
    {
        deleteMatrix(temp);
        return code;
    }
    result = temp;
    return OK;
}
