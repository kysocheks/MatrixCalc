#pragma once

#include <cstdint>
#include <cstdio>

// Тип callback из интерфейса. Он оставлен в сигнатуре операций для совместимости.
using ConfirmLargeResult = bool (*)(long long bytes);
using NodeId = uint32_t;
constexpr NodeId INVALID_NODE = UINT32_MAX;

// Один ненулевой элемент в связном списке столбца.
struct Node
{
    int row;
    float value;
    NodeId next; // номер следующего узла в этой матрице
};

// Заголовок непустого столбца.
struct Colhead
{
    int col;
    NodeId first_el;
    Colhead* next;
};

// Блок узлов. Адрес блока не меняется при добавлении новых блоков.
struct NodeBlock
{
    static constexpr uint32_t capacity = 65536;

    uint32_t used;
    Node nodes[capacity];
};

// Общее описание матрицы и её текущего способа хранения.
struct Matrix
{
    int rows;
    int cols;
    long long nonZeroCount;
    Colhead* first_col;

    NodeBlock** nodeBlocks; // при росте таблицы узлы остаются на месте
    uint32_t nodeBlockCount;
    uint32_t nodeBlockCapacity;

    std::FILE* file = nullptr;
    long long savedCount = 0; // уже записано во временный файл
};

// Временная запись, которую получает контроллер от ввода или генератора.
struct Entry
{
    int row;
    int col;
    double value;
};
