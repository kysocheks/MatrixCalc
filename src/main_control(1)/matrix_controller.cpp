#include "matrix_controller.h"
#include "error_codes.h"
#include "../memory_control(4)/memory_control.h"

#include <iostream>
#include <random>
#include <fstream>

// генерация
#include <vector>
#include <algorithm>
#include <random>
#include <unordered_set>
#include <new>
#include <cmath>

// временно
#include "progress.h"

// эти функции уже вызываются интерфейсом, которому я бы не доверял
// мало ли что пользователь введет и интерфейс это пропустит
// здесь ведутся все проверки

int MatrixController::buildMatrix(
    int rows,
    int cols,
    long long expected,
    const Entry* entries,
    long long count,
    Matrix*& result
)
{
    int code = OK; // по умолчанию у нас все шикарно ваще
    if (result != nullptr)
    {
        return INVALID_ARGUMENT;
    }
    Matrix* matrix = nullptr;

    // Максимально возможное количество элементов
    long long total = static_cast<long long>(rows) * cols/10;
    if (expected != count || count < 0 || count > total)
    {
        code = INVALID_SIZE; // оставить эту или добавить новую?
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
                    code = INVALID_SIZE; // наверное стоит другой написать, новый на индексы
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
                    // значения первой строки верны. передаем управление блоку памяти.
                    // с верными значениями
                    code = loadMatrixDirect(rows, cols, expected, file, result);
                }
            }
        }
    }

    return code;

}


// случайное число из интервала (0; 1)
static double randomOpen01(std::mt19937_64& gen)
{
    const long double maxValue = static_cast<long double>(std::mt19937_64::max()); // максимальное число
    const long double value = static_cast<long double>(gen());                      // случайное

    return (value + 1.0L) / (maxValue + 2.0L);             // получаем число (0,1). +1, +2 исключают получение 0 и 1.
}

// Генерация следующей позиции

// N - количество оставшихся позиций
// n - количество элементов, которые ещё нужно выбрать
// index - текущая абсолютная позиция
// V - текущее состояние генератора
//
// Возвращает gap - количество пустых позиций перед следующим
// выбранным элементом.

// Дополнительная память O(1).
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

        index += gap;  // получаем новый index
        N -= gap + 1; // остается n-gap+1 позиций чтобы выбрать
        n = 0;       // больше не нужно выбирать
    }
    else
    {
        // Основной вариант
        // Для задачи: n <= 0.1 * N
        // поэтому обычно используем Algorithm D.

        const long long quantl = N - n + 1;
        const double quant2 = static_cast<double>(quantl) / static_cast<double>(N);
        bool generated = false;// найден ли подходящий gap

        while (!generated)
        {
            // за обьяснением математики обращаться к шуви!
            // Генерация  gap
            // exp(log((0,1)) / n)
            V =std::exp(std::log(randomOpen01(gen)) /static_cast<double>(n));
            //   X = N * (1 - V)
            double X = static_cast<double>(N) * (1.0 - V);
            // непрерывное X в целое gap
            gap = static_cast<long long>(X);


            // Кандидат должен находиться в допустимом диапазоне
            // Например, если после gap уже невозможно
            // разместить оставшиеся элементы, кандидат
            // отбрасывается.
            if (gap >= quantl)  {continue;}

            // !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!! - математическое обоснование разобраться
            // первая проверка
            double y = randomOpen01(gen) / quant2;
            double lhs = std::exp(std::log(y) /static_cast<double>(n - 1));
            double rhs =(static_cast<double>(quantl - gap) /static_cast<double>(quantl)) * (static_cast<double>(N) /(static_cast<double>(N) - X));

            if (lhs <= rhs)
            {
                generated = true;
            }
            else
            {
                // Кандидат не прошёл первую проверку
                // Выполняем вторую проверку

                // !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
                // математическое обоснование разобраться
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

                double logProduct = 0.0;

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

        index += gap; // формируем новую позицию
        N -= gap + 1; // формируем новое оставшееся число позиций
        n--;          // осталось генерировать на 1 элемент меньше
    }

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
    result = nullptr;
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

                    std::uniform_real_distribution<float> valueDist(-100.0f, 100.0f);// отредачить диапазон!!!!!!!!!!!!!!!
                    long long generated = 0;


                    // Основной цикл генерации
                    while (n > 0 && code == OK)
                    {

                        // Получаем количество пропускаемых позиций
                        long long gap = generateNextPosition(N, n, index, V, gen);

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
                                        newCol->first_el = nullptr;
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
                                    Node* newNode = new (std::nothrow) Node;
                                    if (newNode == nullptr)
                                    {
                                        code = MEMORY_ERROR;
                                    }
                                    else
                                    {
                                        newNode->row = row;
                                        newNode->value = valueDist(gen);
                                        newNode->next = nullptr;

                                        // Первый элемент столбца
                                        if (lastCol->first_el == nullptr)
                                        {
                                            lastCol->first_el = newNode;
                                        }
                                        else
                                        {
                                            // Добавление в конец списка
                                            lastNode->next = newNode;
                                        }

                                        lastNode = newNode;
                                        matrix->nonZeroCount++;
                                        generated++;

                                        // Прогресс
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

        result = nullptr;
    }

    return code;
}

