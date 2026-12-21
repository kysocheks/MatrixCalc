#pragma once

#include "../main_control(1)/matrix.h"

#include <fstream>

// Доступ к узлам. Идентификатор имеет смысл только в пределах своей матрицы
// или загруженной части файла.
inline Node* getNode(const Matrix& matrix, NodeId id) noexcept
{
    if (id == INVALID_NODE || matrix.nodeBlocks == nullptr)
    {
        return nullptr;
    }

    // Например, узел 65538 лежит во втором блоке со смещением 2.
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

// Начало списка строк непустого столбца.
inline Node* getFirstNode(const Matrix& matrix, const Colhead* column) noexcept
{
    if (column == nullptr)
    {
        return nullptr;
    }

    return getNode(matrix, column->first_el);
}

// После последней строки getNode вернёт nullptr.
inline Node* getNextNode(const Matrix& matrix, const Node* node) noexcept
{
    if (node == nullptr)
    {
        return nullptr;
    }

    return getNode(matrix, node->next);
}

// Создание и изменение матрицы в памяти.
int createMatrix(int rows, int cols, Matrix*& result);
void deleteMatrix(Matrix*& matrix);

// Возвращает адрес свободного узла и записывает его номер в id.
Node* allocateNode(Matrix& matrix, NodeId& id) noexcept;

// Вставляет элемент на своё место, сохраняя порядок строк и столбцов.
int insertElement(Matrix* matrix, int row, int col, double value);

// Добавление в конец требует порядка по столбцам, затем по строкам.
// Перед первым вызовом оба указателя должны быть пустыми.
int appendElement(Matrix* matrix, int row, int col, float value, Colhead*& lastCol, Node*& lastNode);

// Выбор хранилища. Порог учитывает блоки всех матриц, буферы выделяются отдельно.
constexpr long long defaultMatrixLimit = 10LL * 1024 * 1024 * 1024;
constexpr int partSize = 4 * NodeBlock::capacity;
static_assert(partSize >= maxDimension, "В порцию должен помещаться любой столбец");

void setMatrixMemoryLimit(long long bytes);
long long workspaceBytes();
int prepareStorage(Matrix* matrix, long long count, bool useFile = false, long long extraBytes = 0);
int finishStorage(Matrix* matrix);

// Пока запись не завершена, матрица принадлежит этому объекту. При выходе
// по ошибке деструктор освободит блоки и закроет временный файл.
struct MatrixWriter
{
    Matrix* matrix = nullptr;
    Colhead* lastCol = nullptr;
    Node* lastNode = nullptr;

    MatrixWriter() = default;
    ~MatrixWriter() { deleteMatrix(matrix); }
    MatrixWriter(const MatrixWriter&) = delete;
    MatrixWriter& operator=(const MatrixWriter&) = delete;

    int start(int rows, int cols, long long count, bool useFile = false, long long extraBytes = 0);

    int append(int row, int col, float value)
    {
        return appendElement(matrix, row, col, value, lastCol, lastNode);
    }

    int finish(Matrix*& result);
};

// После обработки столбца переходим к column->next. Когда столбцы закончатся,
// nextPart загрузит следующую порцию или оставит column пустым в конце матрицы.
// У каждого прохода своя позиция, поэтому допустимо даже A + A из одного файла.
struct MatrixReader
{
    const Matrix* source;    // полная матрица
    const Matrix* data;      // матрица в памяти или текущая порция
    const Colhead* column;   // следующий необработанный столбец
    Matrix part = {};          // буфер одного читателя
    long long loaded = 0;      // сколько узлов уже прочитано из файла
    std::fpos_t position = {}; // начало следующей порции

    explicit MatrixReader(const Matrix* matrix);
    ~MatrixReader();
    MatrixReader(const MatrixReader&) = delete;
    MatrixReader& operator=(const MatrixReader&) = delete;

    int nextPart();
};

// Текстовый формат обмена. Заголовок читает контроллер, далее идут столбцы.
int loadMatrixDirect(int rows, int cols, long long expected, std::ifstream& file, Matrix*& result);
int saveMatrixToFile(const Matrix* matrix, const char* path);
