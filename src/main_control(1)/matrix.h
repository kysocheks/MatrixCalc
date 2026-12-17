#pragma once

#include <cstdint>

// Идентификатор узла внутри общего пула матрицы
using NodeId = uint32_t;
// Специальное значение - следующего узла нет
constexpr NodeId INVALID_NODE = UINT32_MAX;

// Ненулевой элемент матрицы.
struct Node
{
    int row;         // номер строки
    float value;     // значение элемента
    NodeId next;     // идентификатор следующего узла
};

// Ненулевой столбец.
struct Colhead
{
    int col;         // номер столбца
    NodeId first_el; // идентификатор первого ненулевого элемента
    Colhead* next;   // следующий ненулевой столбец
};

// Блок узлов.
// Блоки физически выделяются отдельно, поэтому их адреса не меняются.
struct NodeBlock
{
    static constexpr uint32_t capacity = 65536; // 2**16

    uint32_t used;   // сколько узлов уже занято в блоке
    Node nodes[capacity]; // ноды
};

// Матрица.
struct Matrix
{
    int rows;                  // кол-во строк
    int cols;                  // кол-во столбцов
    long long nonZeroCount;    // кол-во ненулевых элементов
    Colhead* first_col;        // первый ненулевой столбец

    // Таблица физических блоков
    // NodeId -> blockIndex + offset внутри этого блока
    NodeBlock** nodeBlocks; // указатели на блоки (массив)
    uint32_t nodeBlockCount; // кол-во созданных блоков
    uint32_t nodeBlockCapacity; // размер массива nodeblocks
};

// Временное представление матрицы.
struct Entry
{
    int row;      // строка
    int col;      // столбец
    double value; // значение
};
