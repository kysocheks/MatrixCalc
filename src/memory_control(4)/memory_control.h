#pragma once

#include "../main_control(1)/matrix.h"
#include <fstream>

// Преобразовать номер узла в адрес внутри блока.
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

// Вернуть первый узел столбца.
inline Node* getFirstNode(const Matrix& matrix, const Colhead* column) noexcept
{
    if (column == nullptr)
    {
        return nullptr;
    }

    return getNode(matrix, column->first_el);
}

// Перейти к следующему узлу.
inline Node* getNextNode(const Matrix& matrix, const Node* node) noexcept
{
    if (node == nullptr)
    {
        return nullptr;
    }

    return getNode(matrix, node->next);
}

// Выделить место для нового узла.
Node* allocateNode(Matrix& matrix, NodeId& id) noexcept;

// Для упорядоченного вывода. В начале оба указателя равны nullptr.
int appendElement(Matrix* matrix, int row, int col, float value, Colhead*& lastCol, Node*& lastNode);

// Вставить элемент в уже отсортированный список.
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

constexpr long long defaultMatrixLimit = 10LL * 1024 * 1024 * 1024;
constexpr int partSize = 4 * NodeBlock::capacity;

// Порог для выбора режима. Буферы чтения и записи выделяются отдельно.
// Выбрать хранение в памяти или во временном файле.
int prepareStorage(Matrix* matrix, long long count, bool useFile = false, long long extraBytes = 0);
// Дописать последнюю порцию во временный файл.
int finishStorage(Matrix* matrix);

// У каждого прохода своя позиция, даже для A + A.
struct MatrixReader
{
    const Matrix* source;
    const Matrix* data;
    const Colhead* column;
    Matrix part = {};
    long long loaded = 0;
    std::fpos_t position = {};

    explicit MatrixReader(const Matrix* matrix);
    ~MatrixReader();
    MatrixReader(const MatrixReader&) = delete;
    MatrixReader& operator=(const MatrixReader&) = delete;

    int nextPart();
};
