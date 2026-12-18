#pragma once

#include "../main_control(1)/matrix.h"
#include <fstream>

inline Node* getNode(const Matrix& matrix, NodeId id) noexcept
{
    if (id == INVALID_NODE || matrix.nodeBlocks == nullptr)
    {
        return nullptr;
    }
    const uint32_t blockIndex = id / NodeBlock::capacity;
    const uint32_t offset = id % NodeBlock::capacity;

    if (blockIndex >= matrix.nodeBlockCount)
    {
        return nullptr;
    }

    NodeBlock* block = matrix.nodeBlocks[blockIndex];
    if (block == nullptr || offset >= block->used)
    {
        return nullptr;
    }

    return &block->nodes[offset];
}

inline Node* getFirstNode(const Matrix& matrix, const Colhead* column) noexcept
{
    if (column == nullptr)
    {
        return nullptr;
    }

    return getNode(matrix, column->first_el);
}

inline Node* getNextNode(const Matrix& matrix, const Node* node) noexcept
{
    if (node == nullptr)
    {
        return nullptr;
    }

    return getNode(matrix, node->next);
}

Node* allocateNode(Matrix& matrix, NodeId& id) noexcept;

// Для упорядоченного вывода. В начале оба указателя равны nullptr.
int appendElement(Matrix* matrix, int row, int col, float value, Colhead*& lastCol, Node*& lastNode);

int insertElement(Matrix* matrix, int row, int col, double value);

// Создать матрицу без узлов; result должен быть nullptr.
int createMatrix(int rows, int cols, Matrix*& result);

// Считать файл и создать узлы; result должен быть nullptr.
int loadMatrixDirect(
    int rows,
    int cols,
    long long expected,
    std::ifstream& file,
    Matrix*& result
);

int saveMatrixToFile(const Matrix* matrix, const char* path);

// Удалить матрицу.
void deleteMatrix(Matrix*& matrix);
