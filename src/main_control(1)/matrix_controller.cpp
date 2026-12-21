#include "matrix_controller.h"
#include "error_codes.h"
#include "../memory_control(4)/memory_control.h"

#include <algorithm>
#include <memory>
#include <limits>
#include <random>
#include <fstream>
#include <filesystem>
#include <cmath>

#include "progress.h"

static bool entryBefore(const Entry* a, const Entry* b)
{
    if (a->col == b->col)
    {
        return a->row < b->row;
    }
    return a->col < b->col;
}

// Переписать несортированный ввод по столбцам и строкам.
static int writeUnsorted(Matrix* matrix, const Entry* entries, int count)
{
    std::unique_ptr<int[]> sizes(new (std::nothrow) int[matrix->cols]());
    if (!sizes)
    {
        return MEMORY_ERROR;
    }
    for (int i = 0; i < count; i++)
    {
        int col = entries[i].col;
        if (col < 0 || col >= matrix->cols)
        {
            return INVALID_SIZE;
        }
        sizes[col]++;
        if (sizes[col] > matrix->rows)
        {
            return DUPLICATE_ELEMENT;
        }
    }

    int capacity = std::min(count, partSize);
    std::unique_ptr<const Entry*[]> order(new (std::nothrow) const Entry*[capacity]);
    if (!order)
    {
        return MEMORY_ERROR;
    }

    Colhead* lastCol = nullptr;
    Node* lastNode = nullptr;
    int first = 0;
    while (first < matrix->cols)
    {
        int end = first;
        int size = 0;
        while (end < matrix->cols && size + sizes[end] <= capacity)
        {
            size += sizes[end];
            end++;
        }

        int used = 0;
        for (int i = 0; i < count; i++)
        {
            if (entries[i].col >= first && entries[i].col < end)
            {
                order[used++] = &entries[i];
            }
        }
        std::sort(order.get(), order.get() + used, entryBefore);
        for (int i = 0; i < used; i++)
        {
            const Entry& entry = *order[i];
            if (i > 0 && !entryBefore(order[i - 1], order[i]))
            {
                return DUPLICATE_ELEMENT;
            }
            if (!std::isfinite(entry.value) || std::fabs(entry.value) > std::numeric_limits<float>::max())
            {
                return INVALID_ARGUMENT;
            }
            int code = appendElement(matrix, entry.row, entry.col, static_cast<float>(entry.value), lastCol, lastNode);
            if (code != OK)
            {
                return code;
            }
        }
        first = end;
    }
    return OK;
}

int MatrixController::buildMatrix(
    int rows,
    int cols,
    long long expected,
    const Entry* entries,
    long long count,
    Matrix*& result
)
{
    // Входная матрица обязана оставаться разреженной.
    if (result != nullptr || (count > 0 && entries == nullptr))
    {
        return INVALID_ARGUMENT;
    }
    if (expected != count || count < 0 || count > static_cast<long long>(rows) * cols / 10)
    {
        return INVALID_SIZE;
    }

    Matrix* matrix = nullptr;
    int code = createMatrix(rows, cols, matrix);
    if (code == OK)
    {
        code = prepareStorage(matrix, count);
    }

    bool sorted = true;
    if (code == OK && matrix->file != nullptr)
    {
        for (int i = 1; i < count; i++)
        {
            if (entryBefore(&entries[i], &entries[i - 1]))
            {
                code = writeUnsorted(matrix, entries, static_cast<int>(count));
                sorted = false;
                break;
            }
        }
    }

    Colhead* lastCol = nullptr;
    Node* lastNode = nullptr;
    for (long long i = 0; sorted && i < count && code == OK; i++)
    {
        const Entry& entry = entries[i];
        if (entry.row < 0 || entry.row >= rows || entry.col < 0 || entry.col >= cols)
        {
            code = INVALID_SIZE;
        }
        else if (!std::isfinite(entry.value) || std::fabs(entry.value) > std::numeric_limits<float>::max())
        {
            code = INVALID_ARGUMENT;
        }
        else if (lastCol != nullptr && entry.col == lastCol->col && entry.row == lastNode->row)
        {
            code = DUPLICATE_ELEMENT;
        }
        else if (lastCol == nullptr || entry.col > lastCol->col ||
                 (entry.col == lastCol->col && entry.row > lastNode->row))
        {
            code = appendElement(matrix, entry.row, entry.col, static_cast<float>(entry.value), lastCol, lastNode);
        }
        else
        {
            code = insertElement(matrix, entry.row, entry.col, entry.value);
        }
    }

    if (code == OK)
    {
        code = finishStorage(matrix);
    }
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

int MatrixController::loadMatrixFromFile(const std::string& filename, Matrix*& result)
{
    if (result != nullptr)
    {
        return INVALID_ARGUMENT;
    }

    std::ifstream file(std::filesystem::u8path(filename), std::ios::binary);
    if (!file.is_open())
    {
        return IMPORT_ERROR;
    }

    int rows, cols;
    long long expected;
    if (!(file >> rows >> cols >> expected))
    {
        return INVALID_FILETYPE;
    }

    if (rows < 1 || rows > 100000 || cols < 1 || cols > 100000 ||
        expected < 0 || expected > static_cast<long long>(rows) * cols / 10)
    {
        return INVALID_SIZE;
    }
    // После заголовка проверяем остаток первой строки.
    char ch;
    while (file.get(ch) && ch != '\n')
    {
        if (ch != ' ' && ch != '\t' && ch != '\r')
        {
            return INVALID_FILETYPE;
        }
    }
    return loadMatrixDirect(rows, cols, expected, file, result);
}

// Случайное число от нуля до единицы без самих границ.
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

// Выбрать следующий индекс без создания массива всех клеток.
// N - оставшиеся позиции, n - оставшиеся элементы, index - текущая позиция.
static void generateNextPosition(
    long long& N,
    long long& n,
    long long& index,
    std::mt19937_64& gen
)
{
    long long gap = 0;
    if (n == 1)
    {
        gap = static_cast<long long>(N * randomOpen01(gen));

        if (gap >= N)
        {
            gap = N - 1;
        }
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
        const long long limitGap = N - n + 1;
        const double ratio = static_cast<double>(limitGap) / static_cast<double>(N);
        bool generated = false;

        while (!generated)
        {
            double V = std::exp(std::log(randomOpen01(gen)) / static_cast<double>(n));
            double X = static_cast<double>(N) * (1.0 - V);
            gap = static_cast<long long>(X);

            // После пропуска должно хватить места оставшимся элементам
            if (gap >= limitGap)
            {
                continue;
            }

            // Первая проверка позиции
            double y = randomOpen01(gen) / ratio;
            double lhs = std::exp(std::log(y) / static_cast<double>(n - 1));
            double scale = static_cast<double>(N) / (static_cast<double>(N) - X);
            double rhs = static_cast<double>(limitGap - gap) / static_cast<double>(limitGap) * scale;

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
                    limit = limitGap;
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
                double right = std::log(scale);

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
}

int MatrixController::generateMatrix(int rows, int cols, long long count, Matrix*& result)
{
    // Генератор принимает только разрежённые исходные данные.
    if (result != nullptr)
    {
        return INVALID_ARGUMENT;
    }

    long long total = static_cast<long long>(rows) * cols;
    if (count < 0 || count > total / 10)
    {
        return INVALID_SIZE;
    }

    Matrix* matrix = nullptr;
    int code = createMatrix(rows, cols, matrix);
    if (code != OK)
    {
        return code;
    }

    if (count == 0)
    {
        result = matrix;
        return OK;
    }

    code = prepareStorage(matrix, count);
    if (code != OK)
    {
        deleteMatrix(matrix);
        return code;
    }

    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::uniform_real_distribution<float> valueDist(-100.0f, 100.0f);
    Colhead* lastCol = nullptr;
    Node* lastNode = nullptr;
    long long positions = total;
    long long remaining = count;
    long long index = 0;

    while (remaining > 0 && code == OK)
    {
        generateNextPosition(positions, remaining, index, gen);
        int col = static_cast<int>(index / rows);
        int row = static_cast<int>(index % rows);
        float value = valueDist(gen);
        while (value == 0.0f)
        {
            value = valueDist(gen);
        }

        code = appendElement(matrix, row, col, value, lastCol, lastNode);
        index++;
        long long generated = matrix->nonZeroCount;
        if (code == OK && (generated % 1000000 == 0 || generated == count))
        {
            printProgress("[Генерация]", generated, count);
        }
    }

    if (code == OK)
    {
        code = finishStorage(matrix);
    }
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
