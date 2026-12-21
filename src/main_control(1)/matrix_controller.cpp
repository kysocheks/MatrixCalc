#include "matrix_controller.h"
#include "error_codes.h"
#include "progress.h"
#include "../memory_control(4)/memory_control.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <random>

// -------------------- Ручной ввод --------------------

static bool entryBefore(const Entry& a, const Entry& b)
{
    if (a.col == b.col)
    {
        return a.row < b.row;
    }
    return a.col < b.col;
}

static int addEntry(MatrixWriter& writer, const Entry& entry)
{
    const Matrix& matrix = *writer.matrix;
    if (entry.row < 0 || entry.row >= matrix.rows || entry.col < 0 || entry.col >= matrix.cols)
    {
        return INVALID_SIZE;
    }
    if (!fitsFloat(entry.value))
    {
        return INVALID_ARGUMENT;
    }

    // При вводе по порядку сразу дописываем узел. Если пользователь вернулся
    // к предыдущей строке или столбцу, ищем место в уже построенном списке.
    const Colhead* last = writer.lastCol;
    if (last == nullptr || entry.col > last->col ||
        (entry.col == last->col && entry.row > writer.lastNode->row))
    {
        return writer.append(entry.row, entry.col, static_cast<float>(entry.value));
    }
    if (entry.col == last->col && entry.row == writer.lastNode->row)
    {
        return DUPLICATE_ELEMENT;
    }
    return insertElement(writer.matrix, entry.row, entry.col, entry.value);
}

// В файл можно только дописывать. Делим ввод на группы целых столбцов
// и сортируем указатели внутри каждой группы, не меняя массив пользователя.
static int writeUnsorted(MatrixWriter& writer, const Entry* entries, int count)
{
    const Matrix& matrix = *writer.matrix;
    std::unique_ptr<int[]> sizes(new (std::nothrow) int[matrix.cols]());
    if (!sizes)
    {
        return MEMORY_ERROR;
    }

    // Считаем элементы в каждом столбце, чтобы заранее знать размер группы.
    for (int i = 0; i < count; ++i)
    {
        int col = entries[i].col;
        if (col < 0 || col >= matrix.cols)
        {
            return INVALID_SIZE;
        }
        if (++sizes[col] > matrix.rows)
        {
            return DUPLICATE_ELEMENT;
        }
    }

    const int capacity = std::min(count, partSize);
    std::unique_ptr<const Entry*[]> order(new (std::nothrow) const Entry*[capacity]);
    if (!order)
    {
        return MEMORY_ERROR;
    }

    int first = 0;
    while (first < matrix.cols)
    {
        // Любой столбец помещается целиком, поскольку partSize больше числа строк.
        int end = first;
        int size = 0;
        while (end < matrix.cols && size + sizes[end] <= capacity)
        {
            size += sizes[end];
            ++end;
        }

        int used = 0;
        for (int i = 0; i < count; ++i)
        {
            if (entries[i].col >= first && entries[i].col < end)
            {
                order[used++] = &entries[i];
            }
        }
        std::sort(order.get(), order.get() + used, [](const Entry* a, const Entry* b)
        {
            return entryBefore(*a, *b);
        });

        for (int i = 0; i < used; ++i)
        {
            int code = addEntry(writer, *order[i]);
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
    if (result != nullptr || (count > 0 && entries == nullptr))
    {
        return INVALID_ARGUMENT;
    }
    if (!validSize(rows, cols) || expected != count || count < 0 || count > inputLimit(rows, cols))
    {
        return INVALID_SIZE;
    }

    MatrixWriter writer;
    int code = writer.start(rows, cols, count);
    if (code != OK)
    {
        return code;
    }

    // В памяти можем вставлять элементы в середину списка. Для файла
    // сортировка нужна только тогда, когда нарушен порядок координат.
    if (writer.matrix->file != nullptr && count > 1 &&
        !std::is_sorted(entries, entries + count, entryBefore))
    {
        code = writeUnsorted(writer, entries, static_cast<int>(count));
    }
    else
    {
        for (long long i = 0; i < count && code == OK; ++i)
        {
            code = addEntry(writer, entries[i]);
        }
    }

    if (code != OK)
    {
        return code;
    }
    return writer.finish(result);
}

// -------------------- Загрузка из файла --------------------

int MatrixController::loadMatrixFromFile(
    const std::string& filename,
    Matrix*& result
)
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

    // Результат операции может содержать больше 10% ненулевых элементов.
    if (!validSize(rows, cols) || expected < 0 || expected > cellCount(rows, cols))
    {
        return INVALID_SIZE;
    }

    // После заголовка столбцы начинаются с новой строки.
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

// -------------------- Случайное заполнение --------------------

// Берём 53 значащих бита для double. Исключаем оба конца интервала (0, 1),
// чтобы логарифм был определён, а выбранная позиция не вышла за границы.
static double randomOpen01(std::mt19937_64& generator)
{
    uint64_t bits = 0;
    while (bits == 0)
    {
        bits = generator() >> 11;
    }
    return static_cast<double>(bits) / static_cast<double>(1ULL << 53);
}

// Если оставшаяся часть заполнена плотнее 10%, пропуски обычно короткие.
// Доля пустых ячеек даёт вероятность пропустить первую позицию. Для двух
// пропусков подряд умножаем её на долю пустых после первого пропуска и т. д.
static long long denseGap(long long cells, long long remaining, std::mt19937_64& generator)
{
    const double sample = randomOpen01(generator);
    long long gap = 0;
    double probability = static_cast<double>(cells - remaining) / cells;
    while (probability > sample)
    {
        ++gap;
        probability *= static_cast<double>(cells - remaining - gap) / (cells - gap);
    }
    return gap;
}

// Для редких элементов сразу выбираем длину пропуска с приближённым
// распределением. Быстрая проверка позволяет принять часть вариантов сразу.
// В остальных случаях уточняем вероятность через произведение дробей.
static bool acceptGap(long long cells, long long remaining, long long gap, double sample, double scale)
{
    const long long limitGap = cells - remaining + 1;
    const double left = std::exp(std::log(sample) / (remaining - 1));
    const double right = static_cast<double>(limitGap - gap) / limitGap * scale;
    if (left < right)
    {
        return true;
    }

    // Сокращаем общие множители. Остаётся не более min(gap, remaining - 1) дробей.
    long long bottom;
    long long limit;
    if (gap < remaining - 1)
    {
        bottom = cells - remaining;
        limit = cells - gap;
    }
    else
    {
        bottom = cells - gap - 1;
        limit = limitGap;
    }

    // Вместо длинного произведения складываем логарифмы, чтобы избежать переполнения.
    double logProduct = std::log(sample);
    for (long long top = cells - 1; top >= limit && bottom > 0; --top)
    {
        logProduct += std::log(static_cast<double>(top) / bottom);
        --bottom;
    }
    return logProduct / (remaining - 1) < std::log(scale);
}

// Выбираем число пустых ячеек перед следующим узлом без повторного выбора
// уже занятых координат. cells и remaining относятся к необработанной части.
static long long chooseGap(long long cells, long long remaining, std::mt19937_64& generator)
{
    if (remaining == 1)
    {
        long long gap = static_cast<long long>(cells * randomOpen01(generator));
        return std::min(gap, cells - 1);
    }
    if (remaining > cells / 10)
    {
        return denseGap(cells, remaining, generator);
    }

    const long long limitGap = cells - remaining + 1;
    const double ratio = static_cast<double>(limitGap) / cells;
    while (true)
    {
        const double fraction = std::exp(std::log(randomOpen01(generator)) / remaining);
        const double position = cells * (1.0 - fraction);
        const long long gap = static_cast<long long>(position);
        if (gap >= limitGap)
        {
            // После такого пропуска все оставшиеся элементы уже не поместятся.
            continue;
        }

        const double sample = randomOpen01(generator) / ratio;
        const double scale = cells / (cells - position);
        if (acceptGap(cells, remaining, gap, sample, scale))
        {
            return gap;
        }
    }
}

int MatrixController::generateMatrix(
    int rows,
    int cols,
    long long count,
    Matrix*& result
)
{
    if (result != nullptr)
    {
        return INVALID_ARGUMENT;
    }
    if (!validSize(rows, cols) || count < 0 || count > inputLimit(rows, cols))
    {
        return INVALID_SIZE;
    }
    if (count == 0)
    {
        return createMatrix(rows, cols, result);
    }

    MatrixWriter writer;
    int code = writer.start(rows, cols, count);
    if (code != OK)
    {
        return code;
    }

    std::random_device seed;
    std::mt19937_64 generator(seed());
    std::uniform_real_distribution<float> distribution(-100.0f, 100.0f);

    // Мысленно записываем столбцы друг за другом. Например, при 5 строках
    // позиция 7 соответствует строке 2 столбца 1 в нумерации с нуля.
    const long long total = cellCount(rows, cols);
    long long index = 0;
    for (long long remaining = count; remaining > 0; --remaining)
    {
        index += chooseGap(total - index, remaining, generator);
        const int col = static_cast<int>(index / rows);
        const int row = static_cast<int>(index % rows);

        float value;
        do
        {
            value = distribution(generator);
        } while (value == 0.0f);

        code = writer.append(row, col, value);
        if (code != OK)
        {
            return code;
        }
        ++index;

        const long long generated = writer.matrix->nonZeroCount;
        if (generated % progressStep == 0 || generated == count)
        {
            printProgress("[Генерация]", generated, count);
        }
    }
    return writer.finish(result);
}
