#include "matrix_controller.h"
#include "error_codes.h"
#include "../memory_control(4)/memory_control.h"

#include <iostream>
#include <random>
#include <fstream>

#include <new>
#include <cmath>

#include "progress.h"

int MatrixController::buildMatrix(
    int rows,
    int cols,
    long long expected,
    const Entry* entries,
    long long count,
    Matrix*& result
)
{
    int code = OK;
    if (result != nullptr)
    {
        return INVALID_ARGUMENT;
    }
    Matrix* matrix = nullptr;

    // Максимально возможное количество элементов
    long long total = static_cast<long long>(rows) * cols/10;
    if (expected != count || count < 0 || count > total)
    {
        code = INVALID_SIZE;
    }
    // границы матрицы
    else if (rows < 1 || rows > 100000 || cols < 1 || cols > 100000)
    {
        code = INVALID_SIZE;
    }
    else if (count > 0 && entries == nullptr)
    {
        code = INVALID_ARGUMENT;
    }
    else
    {
        // создаем пустую матрицу в блоке хранения
        int createCode = createMatrix(rows, cols, matrix);
        if (createCode != OK)   // ошибка create
        {
            code = createCode;
        }
        else
        {
            // смотрим entries, заполняем матрицу
            long long i = 0;
            while (i<count && code == OK) // вставляем только пока все без ошибок
            {
                if (entries[i].col < 0 || entries[i].col >= matrix->cols ||
                    entries[i].row < 0 || entries[i].row >= matrix->rows)
                {
                    code = INVALID_SIZE;
                }
                else
                {
                    int insertCode = insertElement(
                        matrix,
                        entries[i].row,
                        entries[i].col,
                        entries[i].value
                    );
                    // ошибка insert
                    if (insertCode != OK)
                    {
                        code = insertCode;
                    }
                    i++;
                }
            }
        }
    }

    // если произошла ошибка во время создания -> удалить матрицу
    if (code != OK)
    {
        deleteMatrix(matrix);
    }
    else
    {
        result = matrix;
    }

    return code;
}


int MatrixController::loadMatrixFromFile(
    const std::string& filename,
    Matrix*& result
)
{
    int code = OK;
    if (result != nullptr)
    {
        return INVALID_ARGUMENT;
    }

    std::ifstream file;
    // открываем
    file.open(filename);
    if (!file.is_open())
    {
        code = IMPORT_ERROR;
    }
    else
    {
        int rows, cols;
        long long expected;

        // удалось ли считать 3 первых значения
        if (!(file >> rows >> cols >> expected))
        {
            code = INVALID_FILETYPE;
        }
        else //  прочли. теперь проверить эти значения
        {
            // проверка значений: строка столбец
            if (rows < 1 || rows > 100000 ||
                cols < 1 || cols > 100000)
            {
                code = INVALID_SIZE;
            }
            else // проверка значений: кол-во ненулевых эл.
            {
                long long total = static_cast<long long>(rows) * cols / 10;
                if (expected < 0 || expected > total)
                {
                    code = INVALID_SIZE;
                }
                else
                {
                    code = loadMatrixDirect(rows, cols, expected, file, result);
                }
            }
        }
    }

    return code;

}

// РАЗОБРАТЬСЯ В МАТЕМАТИКЕ ЭТОГО

// Случайная дробь для выбора позиции
static double randomOpen01(std::mt19937_64& gen)
{
    unsigned long long value = 0;
    while (value == 0)
    {
        value = gen() >> 11;
    }

    // 53 бита: исключаем ноль и не достигаем единицы
    return static_cast<double>(value) / 9007199254740992.0;
}

// Пропускаем gap пустых позиций перед следующим элементом.
// N - оставшиеся позиции, n - оставшиеся элементы, index - текущая позиция.
static long long generateNextPosition(
    long long& N,
    long long& n,
    long long& index,
    double& V,
    std::mt19937_64& gen
)
{
    long long gap = 0;
    // если осталось выбрать только 1 последний элемент
    if (n == 1)
    {
        gap =static_cast<long long>(N*randomOpen01(gen));

        if (gap >= N) {gap = N - 1;} // защита диапазона
    }
    else if (n > N / 10)
    {
        // Если оставшиеся позиции заполнены плотно, выбираем последовательным проходом
        double value = randomOpen01(gen);
        double quotient = static_cast<double>(N - n) / static_cast<double>(N);

        while (quotient > value)
        {
            gap++;
            quotient *= static_cast<double>(N - n - gap) /
                        static_cast<double>(N - gap);
        }
    }
    else
    {
        const long long quantl = N - n + 1;
        const double quant2 = static_cast<double>(quantl) / static_cast<double>(N);
        bool generated = false;// найден ли подходящий gap

        while (!generated)
        {
            V =std::exp(std::log(randomOpen01(gen)) /static_cast<double>(n));
            double X = static_cast<double>(N) * (1.0 - V);
            gap = static_cast<long long>(X);


            // После пропуска должно хватить места оставшимся элементам
            if (gap >= quantl)  {continue;}

            // Первая проверка позиции
            double y = randomOpen01(gen) / quant2;
            double lhs = std::exp(std::log(y) /static_cast<double>(n - 1));
            double rhs =(static_cast<double>(quantl - gap) /static_cast<double>(quantl)) * (static_cast<double>(N) /(static_cast<double>(N) - X));

            if (lhs < rhs)
            {
                generated = true;
            }
            else
            {
                // Вторая проверка позиции
                long long bottom;
                long long limit;

                if (n - 1 > gap)
                {
                    bottom = N - n;
                    limit = N - gap;
                }
                else
                {
                    bottom = N - gap - 1;
                    limit = quantl;
                }

                double logProduct = std::log(y);

                long long top = N - 1;

                while (top >= limit && bottom > 0)
                {
                    logProduct += std::log(static_cast<double>(top) / static_cast<double>(bottom));
                    bottom--;
                    top--;
                }

                double left = logProduct / static_cast<double>(n - 1);
                double right = std::log(static_cast<double>(N) /(static_cast<double>(N) - X));

                if (left < right)
                {
                    generated = true;
                }
            }
        }
    }

    index += gap;
    N -= gap + 1;
    n--;

    return gap;
}

// Генерация  матрицы

int MatrixController::generateMatrix(
    int rows,
    int cols,
    long long count,
    Matrix*& result
)
{
    int code = OK;
    if (result != nullptr)
    {
        return INVALID_ARGUMENT;
    }
    Matrix* matrix = nullptr;


    if (rows <= 0 || rows > 100000 || cols <= 0 || cols > 100000)// размеры
    {
        code = INVALID_SIZE;
    }
    else
    {
        const long long total = static_cast<long long>(rows) * static_cast<long long>(cols);

        if (count < 0 ||count > total / 10) // 10%
        {
            code = INVALID_SIZE;
        }
        else
        {
            int createCode = createMatrix(rows,cols,matrix);
            if (createCode != OK)
            {
                code = createCode;
            }
            else
            {
                // матрица пустая
                if (count == 0)
                {
                    result = matrix;
                }
                else
                {
                    // Генератор случайных чисел
                    std::random_device rd;
                    std::mt19937_64 gen(rd());

                    // Состояние генератора

                    long long N = total;//  сколько позиций осталось
                    long long n = count;//  сколько элементов осталось выбрать
                    long long index = 0;//  текущий абсолютный индекс
                    double V = 0.0;//  внутреннее состояние
                    // Указатели на последние элементы.
                    Colhead* lastCol = nullptr;
                    Node* lastNode = nullptr;
                    int currentCol = -1;

                    std::uniform_real_distribution<float> valueDist(-100.0f, 100.0f);
                    long long generated = 0;


                    // Основной цикл генерации
                    while (n > 0 && code == OK)
                    {

                        // Получаем количество пропускаемых позиций
                        generateNextPosition(N, n, index, V, gen);

                        if (index < 0 || index >= total)
                        {
                            code = INVALID_SIZE;
                        }
                        else
                        {
                            // Обратное преобразование линейного индекса
                            // index = col * rows + row
                            int col = static_cast<int>(index / rows);
                            int row = static_cast<int>(index % rows);

                            // Проверка координат
                            if (col < 0 ||col >= cols ||row < 0 ||row >= rows)
                            {
                                code = INVALID_SIZE;
                            }
                            else
                            {
                                // Новый столбец
                                if (col != currentCol)
                                {
                                    Colhead* newCol = new (std::nothrow) Colhead;

                                    if (newCol == nullptr)
                                    {
                                        code = MEMORY_ERROR;
                                    }
                                    else
                                    {
                                        newCol->col = col;
                                        newCol->first_el = INVALID_NODE;
                                        newCol->next = nullptr;

                                        // Первый столбец
                                        if (matrix->first_col == nullptr)
                                        {
                                            matrix->first_col = newCol;
                                        }
                                        else
                                        {
                                            // Добавление столбца в конец
                                            lastCol->next = newCol;
                                        }

                                        lastCol = newCol;
                                        lastNode = nullptr;
                                        currentCol = col;
                                    }
                                }

                                // Новый элемент
                                if (code == OK)
                                {
                                    // создаем ноду ПО НОВОМУ!!!
                                    NodeId newNodeId = INVALID_NODE;
                                    Node* newNode = allocateNode(*matrix, newNodeId);
                                    if (newNode == nullptr)
                                    {
                                        code = MEMORY_ERROR;
                                    }
                                    else
                                    {
                                        float value = 0.0f;
                                        while (value == 0.0f)
                                        {
                                            value = valueDist(gen);
                                        }

                                        newNode->row = row;
                                        newNode->value = value;
                                        newNode->next = INVALID_NODE;

                                        // Первый элемент столбца
                                        if (lastCol->first_el == INVALID_NODE)
                                        {
                                            lastCol->first_el = newNodeId;
                                        }
                                        else
                                        {
                                            // Добавление в конец списка
                                            lastNode->next = newNodeId;
                                            // lastNode используется только для быстрого добавления
                                            // следующего элемента в конец текущего столбца.
                                            // Сама постоянная связь между Node хранится через NodeId.
                                        }

                                        lastNode = newNode;
                                        matrix->nonZeroCount++;
                                        generated++;

                                        if (generated % 1000000 == 0 || generated == count)
                                        {
                                            printProgress("[Генерация]",generated,count);
                                        }
                                        index++;
                                    }
                                }
                            }
                        }
                    }
                    if (code == OK)
                    {
                        result = matrix;
                    }
                }
            }
        }
    }

    // Очистка при ошибке
    if (code != OK)
    {
        deleteMatrix(matrix);
    }

    return code;
}

