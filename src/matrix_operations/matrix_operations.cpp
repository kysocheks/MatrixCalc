#include "matrix_operations.h"
#include "../main_control(1)/error_codes.h"
#include "../memory_control(4)/memory_control.h"

#include <iostream>
#include <cmath>
#include <algorithm>
#include <new>
#include <limits>

#include "../main_control(1)/progress.h"

// ПЕРЕПИСАТЬ ПОД ОЧИСТКУ A, B В РЕАЛЬНОМ ВРЕМЕНИ ДЛЯ ФОРМИРВОАНИЯ С
// A,B СКЛАДЫВАТЬ ПО ФАЙЛАМ

// ПОЛНОСТЬЮ ПОДЛЕЖИТ ПЕРЕПИСЫВАНИЮ

// ДОБАВИТЬ РАБОТУ С ДИСКОМ ИЛИ КАК ТО БЛОЧНО РАБОТАТЬ С МАТРИЦАМИ (ОГРОМНЫМИ)
// ТАК КАК ТРИ(ИЛИ ДВЕ) МАТРИЦЫ НА 1МЛПД ЭЛЕМЕНТОВ МЫ НЕ МОЖЕМ ХРАНИТЬ ОДНОВРЕМЕННО В ОП

int addMatrices(const Matrix* A, const Matrix* B, Matrix*& result)
{
    int code = OK;
    Matrix* temp = nullptr;

    // Проверка входных данных
    if (A == nullptr || B == nullptr)
    {
        code = INVALID_MATRIX;
    }
    else if (A->rows != B->rows || A->cols != B->cols)
    {
        code = SIZE_MISMATCH;
    }
    else if (result != nullptr)
    {
        code = INVALID_ARGUMENT;
    }
    else
    {
        std::cout << "[Сложение] Начало..." << std::endl;

        // Создание результирующей матрицы
        code = createMatrix(A->rows, A->cols, temp);

        if (code == OK)
        {
            // Количество непустых столбцов для вывода прогресса
            long long totalCols = 0;

            Colhead* tempA = A->first_col;
            Colhead* tempB = B->first_col;

            while (tempA != nullptr || tempB != nullptr)
            {
                totalCols++;

                if (tempB == nullptr ||
                    (tempA != nullptr && tempA->col < tempB->col))
                {
                    tempA = tempA->next;
                }
                else if (tempA == nullptr ||
                         (tempB != nullptr && tempB->col < tempA->col))
                {
                    tempB = tempB->next;
                }
                else
                {
                    // Столбец есть и в A, и в B
                    tempA = tempA->next;
                    tempB = tempB->next;
                }
            }

            std::cout << "[Сложение] Непустых столбцов: "
                      << totalCols << std::endl;

            Colhead* colA = A->first_col;
            Colhead* colB = B->first_col;

            // Последний столбец результата.
            // Нужен, чтобы добавлять новые столбцы в конец
            // без повторного поиска.
            Colhead* lastResultCol = nullptr;

            long long processedCols = 0;

            // Обновляем прогресс примерно 100 раз
            long long progressStep =
                std::max(1LL, totalCols / 100);

            while ((colA != nullptr || colB != nullptr) &&
                   code == OK)
            {
                int currentCol;

                Node* nodeA = nullptr;
                Node* nodeB = nullptr;

                // Выбираем текущий столбец
                if (colB == nullptr ||
                    (colA != nullptr && colA->col < colB->col))
                {
                    // Столбец есть только в A
                    currentCol = colA->col;

                    nodeA =
                        getNode(
                            *A,
                            colA->first_el
                        );

                    colA = colA->next;
                }
                else if (colA == nullptr ||
                         (colB != nullptr && colB->col < colA->col))
                {
                    // Столбец есть только в B
                    currentCol = colB->col;

                    nodeB =
                        getNode(
                            *B,
                            colB->first_el
                        );

                    colB = colB->next;
                }
                else
                {
                    // Столбец есть и в A, и в B
                    currentCol = colA->col;

                    nodeA =
                        getNode(
                            *A,
                            colA->first_el
                        );

                    nodeB =
                        getNode(
                            *B,
                            colB->first_el
                        );

                    colA = colA->next;
                    colB = colB->next;
                }


                // -------------------------------------------------
                // Результирующий столбец.
                //
                // Он создаётся только тогда, когда в результате
                // действительно появляется ненулевой элемент.
                // -------------------------------------------------

                Colhead* resultCol = nullptr;

                // Последний Node текущего результирующего столбца.
                Node* lastResultNode = nullptr;


                // Обрабатываем элементы выбранного столбца
                while ((nodeA != nullptr || nodeB != nullptr) &&
                       code == OK)
                {
                    int currentRow;
                    double sum;


                    if (nodeA == nullptr)
                    {
                        // Элемент есть только в B
                        currentRow = nodeB->row;
                        sum = nodeB->value;

                        nodeB =
                            getNextNode(
                                *B,
                                nodeB
                            );
                    }
                    else if (nodeB == nullptr)
                    {
                        // Элемент есть только в A
                        currentRow = nodeA->row;
                        sum = nodeA->value;

                        nodeA =
                            getNextNode(
                                *A,
                                nodeA
                            );
                    }
                    else if (nodeA->row < nodeB->row)
                    {
                        // Элемент есть только в A
                        currentRow = nodeA->row;
                        sum = nodeA->value;

                        nodeA =
                            getNextNode(
                                *A,
                                nodeA
                            );
                    }
                    else if (nodeB->row < nodeA->row)
                    {
                        // Элемент есть только в B
                        currentRow = nodeB->row;
                        sum = nodeB->value;

                        nodeB =
                            getNextNode(
                                *B,
                                nodeB
                            );
                    }
                    else
                    {
                        // Элемент есть и в A, и в B
                        currentRow = nodeA->row;

                        sum =
                            static_cast<double>(nodeA->value)
                            + nodeB->value;

                        nodeA =
                            getNextNode(
                                *A,
                                nodeA
                            );

                        nodeB =
                            getNextNode(
                                *B,
                                nodeB
                            );
                    }


                    // Проверка результата сложения
                    if (!std::isfinite(sum) ||
                        std::fabs(sum) >
                        std::numeric_limits<float>::max())
                    {
                        code = NUMERIC_ERROR;
                    }
                    else
                    {
                        float value =
                            static_cast<float>(sum);


                        // Нулевые элементы не храним
                        if (value != 0.0f)
                        {
                            // -----------------------------------------
                            // Если это первый ненулевой элемент
                            // текущего столбца, создаём Colhead.
                            // -----------------------------------------
                            if (resultCol == nullptr)
                            {
                                resultCol =
                                    new (std::nothrow) Colhead;

                                if (resultCol == nullptr)
                                {
                                    code = MEMORY_ERROR;
                                }
                                else
                                {
                                    resultCol->col =
                                        currentCol;

                                    resultCol->first_el =
                                        INVALID_NODE;

                                    resultCol->next =
                                        nullptr;


                                    // Добавляем столбец
                                    // в конец результата.
                                    if (temp->first_col == nullptr)
                                    {
                                        temp->first_col =
                                            resultCol;
                                    }
                                    else
                                    {
                                        lastResultCol->next =
                                            resultCol;
                                    }

                                    lastResultCol =
                                        resultCol;
                                }
                            }


                            // -----------------------------------------
                            // Создаём Node напрямую.
                            //
                            // insertElement() здесь НЕ используем,
                            // потому что строки уже идут по возрастанию.
                            // -----------------------------------------
                            if (code == OK)
                            {
                                NodeId newNodeId =
                                    INVALID_NODE;

                                Node* newNode =
                                    allocateNode(
                                        *temp,
                                        newNodeId
                                    );

                                if (newNode == nullptr)
                                {
                                    code = MEMORY_ERROR;
                                }
                                else
                                {
                                    newNode->row =
                                        currentRow;

                                    newNode->value =
                                        value;

                                    newNode->next =
                                        INVALID_NODE;


                                    // Первый элемент столбца
                                    if (resultCol->first_el ==
                                        INVALID_NODE)
                                    {
                                        resultCol->first_el =
                                            newNodeId;
                                    }
                                    else
                                    {
                                        // Добавляем в конец.
                                        lastResultNode->next =
                                            newNodeId;
                                    }

                                    lastResultNode =
                                        newNode;

                                    temp->nonZeroCount++;
                                }
                            }
                        }
                    }
                }


                // Текущий столбец полностью обработан
                processedCols++;

                if (processedCols % progressStep == 0 ||
                    processedCols == totalCols)
                {
                    printProgress(
                        "[Сложение]",
                        processedCols,
                        totalCols
                    );
                }
            }


            // Переход на новую строку после прогресса
            if (totalCols > 0)
            {
                std::cout << std::endl;
            }
        }
    }


    // Если произошла ошибка — удаляем частично созданную матрицу
    if (code != OK)
    {
        deleteMatrix(temp);

        std::cout << "[Сложение] Ошибка. Код: "
                  << code
                  << std::endl;
    }
    else
    {
        result = temp;

        std::cout << "[Сложение] Завершено."
                  << std::endl;
    }

    return code;
}

int subtractMatrices(const Matrix* A, const Matrix* B, Matrix*& result)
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

    Colhead* colA = A->first_col;
    Colhead* colB = B->first_col;

    while ((colA != nullptr || colB != nullptr) && code == OK)
    {
        int currentCol;
        Node* nodeA = nullptr;
        Node* nodeB = nullptr;
        // если столбец в A меньше чем в B, то берем столбец из A, иначе из B, если они равны, то берем оба
        if (colB == nullptr || (colA != nullptr && colA->col < colB->col))
        {
            currentCol = colA->col;
            nodeA = getNode(*A, colA->first_el);
            colA = colA->next;
        }
        else if (colA == nullptr || colB->col < colA->col)
        {
            currentCol = colB->col;
            nodeB = getNode(*B, colB->first_el);
            colB = colB->next;
        }
        else
        {
            currentCol = colA->col;
            nodeA = getNode(*A, colA->first_el);
            nodeB = getNode(*B, colB->first_el);
            colA = colA->next;
            colB = colB->next;

        }

        while ((nodeA != nullptr || nodeB != nullptr) && code == OK)
        {
            int currentRow;
            double difference;

            if (nodeA == nullptr)
            {
                currentRow = nodeB->row;
                difference = -nodeB->value;
                nodeB = getNextNode(*B, nodeB);
            }
            else if (nodeB == nullptr)
            {
                currentRow = nodeA->row;
                difference = nodeA->value;
                nodeA = getNextNode(*A, nodeA);
            }
            else if (nodeA->row < nodeB->row)
            {
                currentRow = nodeA->row;
                difference = nodeA->value;
                nodeA = getNextNode(*A, nodeA);
            }
            else if (nodeB->row < nodeA->row)
            {
                currentRow = nodeB->row;
                difference = -nodeB->value;
                nodeB = getNextNode(*B, nodeB);
            }
            else
            {
                currentRow = nodeA->row;
                difference = static_cast<double>(nodeA->value) - nodeB->value;

                nodeA = getNextNode(*A, nodeA);
                nodeB = getNextNode(*B, nodeB);
            }

            if (!std::isfinite(difference) ||
                std::fabs(difference) > std::numeric_limits<float>::max())
            {
                code = NUMERIC_ERROR;
            }
            else
            {
                float value = static_cast<float>(difference);
                if (value != 0.0f)
                {
                    code = insertElement(temp, currentRow, currentCol, value);
                }
            }



        }

    }
    if (code != OK)
    {
        deleteMatrix(temp);
        return code;
    }
    result = temp;

    return OK;
}

int multiplyMatrices(const Matrix* A, const Matrix* B, Matrix*& result)
{
    if (A == nullptr || B == nullptr)
    {
        return INVALID_MATRIX;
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

    double* sums = new (std::nothrow) double[A->rows]; // массив для хранения сумм

    Colhead** columnIndex = new (std::nothrow) Colhead * [A->cols]; // временный список указателей на ненулевые столбцы

    if (sums == nullptr || columnIndex == nullptr)
    {
        delete[] sums;
        delete[] columnIndex;
        deleteMatrix(temp);
        return MEMORY_ERROR;
    }

    // инициализируем массив
    for (int i = 0; i < A->cols; i++)
    {
        columnIndex[i] = nullptr;
    }

    // проходимся по столбцам матрицы A и добавляем ссылки первые эл-ты в список временный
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


    // Проходимся по столбцам матрицы B

    Colhead* columnB = B->first_col;

    while (columnB != nullptr && code == OK)
    {
        if (columnB->col < 0 || columnB->col >= B->cols)
        {
            code = INVALID_ARGUMENT;
        }
        // обнуляем суммы перед обходом нового столбца
        for (int i = 0; i < A->rows; i++)
        {
            sums[i] = 0;
        }


        // проходка по столбцу
        Node* nodeB = getNode(*B, columnB->first_el);

        // Элементы текущего столбца B
        while (nodeB != nullptr && code == OK)
        {
            int k = nodeB->row;  // номер строки
            double v = nodeB->value; // значение элемента

            Colhead* currentColumnA = nullptr;
            if (k < 0 || k >= A->cols)
            {
                code = INVALID_ARGUMENT;
            }
            else
            {
                currentColumnA = columnIndex[k]; // сразу получаем ссылку на нужный столбец
            }

            if (currentColumnA != nullptr)
            {
                Node* nodeA = getNode(*A, currentColumnA->first_el);

                while (nodeA != nullptr && code == OK)
                {
                    int i = nodeA->row;

                    if (i < 0 || i >= A->rows)
                    {
                        code = INVALID_ARGUMENT;
                    }
                    else
                    {
                        double term = nodeA->value * v;

                        // проверка получившегося произведения на корректность
                        if (!std::isfinite(term))
                        {
                            code = NUMERIC_ERROR;
                        }
                        else
                        {
                            sums[i] += term;

                            // проверка получившейся суммы на корректность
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

        // Записываем полученный столбец результата
        for (int i = 0; i < A->rows && code == OK; i++)
        {
            if (!std::isfinite(sums[i]) ||
                std::fabs(sums[i]) > std::numeric_limits<float>::max())
            {
                code = NUMERIC_ERROR;
            }
            else
            {
                float value = static_cast<float>(sums[i]);
                if (value != 0.0f)
                {
                    code = insertElement(temp, i, columnB->col, value);
                }
            }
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

