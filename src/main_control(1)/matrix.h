#pragma once

#include <cstdint>
#include <cstdio>

using ConfirmLargeResult = bool (*)(long long bytes);
using NodeId = uint32_t;
constexpr NodeId INVALID_NODE = UINT32_MAX;

struct Node
{
    int row;
    float value;
    NodeId next; // номер следующего узла в этой матрице
};

struct Colhead
{
    int col;
    NodeId first_el;
    Colhead* next;
};

struct NodeBlock
{
    static constexpr uint32_t capacity = 65536;

    uint32_t used;
    Node nodes[capacity];
};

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
    long long fileBytes = 0;
    bool checkResultSize = false;
    ConfirmLargeResult confirm = nullptr;
};

struct Entry
{
    int row;
    int col;
    double value;
};
