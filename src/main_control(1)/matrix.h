#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>

// Номера узлов действуют только внутри одной матрицы или одной порции файла.
using NodeId = uint32_t;
constexpr NodeId INVALID_NODE = UINT32_MAX;  // конец списка
using ConfirmLargeResult = bool (*)(long long bytes);

// Ненулевые элементы одного столбца идут по возрастанию номера строки.
struct Node
{
    int row;       // номер строки, начиная с нуля
    float value;   // значение элемента
    NodeId next;   // номер следующего узла в этом столбце
};

// Пустые столбцы пропускаем. Остальные связываем по возрастанию номера.
struct Colhead
{
    int col;          // номер столбца, начиная с нуля
    NodeId first_el;  // номер первого узла
    Colhead* next;    // следующий непустой столбец
};

// Блоки выделяются отдельно. При росте таблицы указателей адреса узлов сохраняются.
struct NodeBlock
{
    static constexpr uint32_t capacity = 65536;

    uint32_t used;         // сколько мест уже занято
    Node nodes[capacity];
};

struct Matrix
{
    int rows = 0;
    int cols = 0;
    long long nonZeroCount = 0;    // число узлов во всей матрице
    Colhead* first_col = nullptr;  // первый непустой столбец в памяти

    // Таблица блоков в оперативной памяти.
    NodeBlock** nodeBlocks = nullptr;
    uint32_t nodeBlockCount = 0;     // выделено блоков
    uint32_t nodeBlockCapacity = 0;  // предусмотрено мест в таблице

    // Большие матрицы записываем во временный файл целыми столбцами.
    std::FILE* file = nullptr;
    long long savedCount = 0;  // сколько узлов уже записано
    long long fileBytes = 0;   // размер с учётом заголовков

    // Перед записью большого результата один раз запрашиваем подтверждение.
    bool checkResultSize = false;
    ConfirmLargeResult confirm = nullptr;
};

// Элемент ручного ввода до включения в список.
struct Entry
{
    int row;
    int col;
    double value;
};

// -------------------- Общие ограничения --------------------

// Размеры и координаты помещаются в int. Число ячеек может достигать 10 миллиардов.
constexpr int maxDimension = 100000;

inline bool validSize(int rows, int cols)
{
    return rows >= 1 && rows <= maxDimension && cols >= 1 && cols <= maxDimension;
}

inline long long cellCount(int rows, int cols)
{
    return static_cast<long long>(rows) * cols;
}

// Ограничение в 10% относится к исходным данным. Результат может быть плотнее.
inline long long inputLimit(int rows, int cols)
{
    return cellCount(rows, cols) / 10;
}

// Промежуточные вычисления идут в double, а в узле хранится float.
inline bool fitsFloat(double value)
{
    return std::isfinite(value) && std::fabs(value) <= std::numeric_limits<float>::max();
}
