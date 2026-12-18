#include "memory_control.h"
#include "../main_control(1)/error_codes.h"

#include <new>
#include <cmath>

#include <string>
#include <cstddef>

#include <fstream>
#include <iostream>
#include <charconv>
#include <system_error>
#include <locale>
#include <limits>

Node* allocateNode(Matrix& matrix, NodeId& id) noexcept
{
    id = INVALID_NODE;

    NodeBlock* block = nullptr;

    if (matrix.nodeBlockCount == 0 || matrix.nodeBlocks[matrix.nodeBlockCount - 1]->used == NodeBlock::capacity)
    {
        if (matrix.nodeBlockCount == matrix.nodeBlockCapacity)
        {
            uint32_t newCapacity = 16;
            if (matrix.nodeBlockCapacity > 0)
            {
                newCapacity = matrix.nodeBlockCapacity * 2;
            }

            if (newCapacity < matrix.nodeBlockCapacity)
            {
                return nullptr;
            }

            NodeBlock** newBlocks = new (std::nothrow) NodeBlock*[newCapacity];

            if (newBlocks == nullptr)
            {
                return nullptr;
            }

            for (uint32_t i = 0; i < matrix.nodeBlockCount; ++i)
            {
                newBlocks[i] = matrix.nodeBlocks[i];
            }

            delete[] matrix.nodeBlocks;
            matrix.nodeBlocks = newBlocks;
            matrix.nodeBlockCapacity = newCapacity;
        }

        block = new (std::nothrow) NodeBlock;
        if (block == nullptr)
        {
            return nullptr;
        }

        block->used = 0;
        matrix.nodeBlocks[matrix.nodeBlockCount] = block;
        matrix.nodeBlockCount++;
    }

    block = matrix.nodeBlocks[matrix.nodeBlockCount - 1];

    const uint32_t offset = block->used;
    const uint32_t blockIndex = matrix.nodeBlockCount - 1;

    // Последний номер зарезервирован для конца списка.
    uint64_t number = static_cast<uint64_t>(blockIndex) * NodeBlock::capacity + offset;
    if (number >= INVALID_NODE)
    {
        return nullptr;
    }
    id = static_cast<NodeId>(number);

    Node* node = &block->nodes[offset];
    block->used++;
    node->next = INVALID_NODE;

    return node;
}

int appendElement(Matrix* matrix, int row, int col, float value, Colhead*& lastCol, Node*& lastNode)
{
    if (matrix == nullptr)
    {
        return INVALID_MATRIX;
    }
    if (row < 0 || row >= matrix->rows || col < 0 || col >= matrix->cols ||
        !std::isfinite(value) || value == 0.0f)
    {
        return INVALID_ARGUMENT;
    }

    if (matrix->nonZeroCount >= INVALID_NODE)
    {
        return RESOURCES_ERROR;
    }

    bool newColumn = lastCol == nullptr || lastCol->col != col;
    if (lastCol == nullptr && matrix->first_col != nullptr)
    {
        return INVALID_ARGUMENT;
    }
    if (lastCol != nullptr && (lastCol->col > col || lastCol->next != nullptr))
    {
        return INVALID_ARGUMENT;
    }
    if (!newColumn && (lastNode == nullptr || lastNode->row >= row || lastNode->next != INVALID_NODE))
    {
        return INVALID_ARGUMENT;
    }

    Colhead* column = lastCol;
    if (newColumn)
    {
        column = new (std::nothrow) Colhead;
        if (column == nullptr)
        {
            return MEMORY_ERROR;
        }
    }

    NodeId id;
    Node* node = allocateNode(*matrix, id);
    if (node == nullptr)
    {
        if (newColumn)
        {
            delete column;
        }
        return MEMORY_ERROR;
    }
    node->row = row;
    node->value = value;

    if (newColumn)
    {
        column->col = col;
        column->first_el = id;
        column->next = nullptr;
        if (lastCol == nullptr)
        {
            matrix->first_col = column;
        }
        else
        {
            lastCol->next = column;
        }
        lastCol = column;
    }
    else
    {
        lastNode->next = id;
    }
    lastNode = node;
    matrix->nonZeroCount++;
    return OK;
}

int insertElement(Matrix* matrix, int row, int col, double value)
{
    if (matrix == nullptr)
    {
        return INVALID_MATRIX;
    }
    if (row < 0 || row >= matrix->rows || col < 0 || col >= matrix->cols ||
        !std::isfinite(value) || value == 0.0)
    {
        return INVALID_ARGUMENT;
    }
    if (std::fabs(value) > std::numeric_limits<float>::max())
    {
        return INVALID_ARGUMENT;
    }

    float storedValue = static_cast<float>(value);
    if (storedValue == 0.0f)
    {
        return INVALID_ARGUMENT;
    }

    Colhead** place = &matrix->first_col;
    while (*place != nullptr && (*place)->col < col)
    {
        place = &(*place)->next;
    }

    Colhead* column = *place;
    bool newColumn = column == nullptr || column->col != col;
    if (newColumn)
    {
        column = new (std::nothrow) Colhead;
        if (column == nullptr)
        {
            return MEMORY_ERROR;
        }
        column->col = col;
        column->first_el = INVALID_NODE;
        column->next = *place;
    }

    // Меняем ссылку на текущий узел, чтобы не потерять остаток списка.
    NodeId* link = &column->first_el;
    Node* current = getNode(*matrix, *link);
    while (current != nullptr && current->row < row)
    {
        link = &current->next;
        current = getNode(*matrix, *link);
    }
    if (current != nullptr && current->row == row)
    {
        return DUPLICATE_ELEMENT;
    }

    NodeId id;
    Node* node = allocateNode(*matrix, id);
    if (node == nullptr)
    {
        if (newColumn)
        {
            delete column;
        }
        return MEMORY_ERROR;
    }
    node->row = row;
    node->value = storedValue;
    node->next = *link;
    *link = id;
    *place = column;
    matrix->nonZeroCount++;
    return OK;
}

int createMatrix(int rows, int cols, Matrix*& result)
{
    if (rows < 1 || rows > 100000 || cols < 1 || cols > 100000)
    {
        return INVALID_SIZE;
    }
    if (result != nullptr)
    {
        return INVALID_ARGUMENT;
    }
    int code = OK;
    Matrix* matrix = new (std::nothrow) Matrix;
    if (matrix == nullptr)
    {
        code = MEMORY_ERROR;
    }
    else
    {
        matrix->rows = rows;
        matrix->cols = cols;
        matrix->nonZeroCount = 0;
        matrix->first_col = nullptr;

        matrix->nodeBlocks = nullptr;
        matrix->nodeBlockCount = 0;
        matrix->nodeBlockCapacity = 0;
        result = matrix;
    }
    return code;
}

void deleteMatrix(Matrix*& matrix)
{
    if (matrix != nullptr)
    {
        Colhead* currentCol = matrix->first_col;
        while (currentCol != nullptr)
        {
            Colhead* nextCol = currentCol->next;
            delete currentCol;
            currentCol = nextCol;
        }
        for (uint32_t i = 0; i < matrix->nodeBlockCount; ++i)
        {
            delete matrix->nodeBlocks[i];
        }
        delete[] matrix->nodeBlocks;

        delete matrix;
        matrix = nullptr;
    }
}

int loadMatrixDirect(
    int rows,
    int cols,
    long long expected,
    std::ifstream& file,
    Matrix*& result
)
{
    int code = OK;
    if (result != nullptr || expected < 0 ||
        expected > static_cast<long long>(rows) * cols)
    {
        return INVALID_ARGUMENT;
    }

    Matrix* matrix = nullptr;
    code = createMatrix(rows, cols, matrix);
    if (code != OK)
    {
        return code;
    }

    if (expected > INVALID_NODE)
    {
        deleteMatrix(matrix);
        return RESOURCES_ERROR;
    }

    Colhead* lastCol = nullptr;
    Node* lastNode = nullptr;

    const std::size_t blockSize = 1024 * 1024;
    const char* spaces = " \t\r";
    std::string buffer;
    std::size_t lineStart = 0;   // начало строки
    std::size_t searchStart = 0; // откуда ищем конец строки

    // Одна строка файла = один непустой столбец
    while (code == OK)
    {
        std::size_t n = buffer.find('\n', searchStart);
        if (n == std::string::npos)
        {
            if (file.eof())
            {
                break;
            }

            // Если строка не поместилась в блок, оставляем её начало в буфере
            buffer.erase(0, lineStart);
            lineStart = 0;
            searchStart = buffer.size();

            try
            {
                buffer.resize(searchStart + blockSize + 1);
            }
            catch (const std::bad_alloc&)
            {
                code = MEMORY_ERROR;
                break;
            }

            // Считываем следующий блок
            file.read(buffer.data() + searchStart, blockSize);
            if (file.bad() || (file.fail() && !file.eof()))
            {
                code = IMPORT_ERROR;
                break;
            }
            buffer.resize(searchStart + file.gcount());

            // В конце файла может не быть переноса строки
            if (file.eof())
            {
                buffer += '\n';
            }
            continue;
        }

        // Считываем столбец до конца строки (позиция n)
        const char* mas = buffer.data();
        std::size_t i = buffer.find_first_not_of(spaces, lineStart);
        lineStart = n + 1;
        searchStart = lineStart;

        if (i >= n) // пустая строка
        {
            continue;
        }

        // Считываем номер столбца
        int fileCol;
        if (mas[i] == '+' && mas[i + 1] != '-') // from_chars не читает плюс перед числом
        {
            i++;
        }

        std::from_chars_result readResult = std::from_chars(mas + i, mas + n, fileCol);
        if (readResult.ec != std::errc{})
        {
            code = INVALID_FILETYPE;
            break;
        }
        if (fileCol < 1 || fileCol > cols)
        {
            code = INVALID_SIZE;
            break;
        }

        // После номера столбца может стоять точка
        std::size_t endCol = readResult.ptr - mas;
        i = buffer.find_first_not_of(spaces, endCol);
        if (i < n && mas[i] == '.')
        {
            i = buffer.find_first_not_of(spaces, i + 1);
        }
        else if (i == endCol)
        {
            code = INVALID_FILETYPE;
            break;
        }

        // В файле нумерация с 1, в памяти с 0
        int col = fileCol - 1;

        // Столбец не должен быть пустым. Номера идут по возрастанию
        if (i >= n || (lastCol != nullptr && col <= lastCol->col))
        {
            code = INVALID_FILETYPE;
            break;
        }

        // Считываем пары чисел (номер строки и значение)
        while (i < n && code == OK)
        {
            int fileRow;
            double value;

            // Номер строки
            if (mas[i] == '+' && mas[i + 1] != '-')
            {
                i++;
            }
            readResult = std::from_chars(mas + i, mas + n, fileRow);

            // Между номером строки и значением должен быть пробел
            std::size_t endRow = readResult.ptr - mas;
            i = endRow;
            while (i < n && (mas[i] == ' ' || mas[i] == '\t' || mas[i] == '\r'))
            {
                i++;
            }
            if (readResult.ec != std::errc{} || i == endRow || i == n)
            {
                code = INVALID_FILETYPE;
                break;
            }

            // Значение элемента
            if (mas[i] == '+' && mas[i + 1] != '-')
            {
                i++;
            }
            readResult = std::from_chars(
                mas + i, mas + n, value, std::chars_format::general
            );

            // Переходим к следующей паре или к концу строки
            std::size_t endValue = readResult.ptr - mas;
            i = endValue;
            while (i < n && (mas[i] == ' ' || mas[i] == '\t' || mas[i] == '\r'))
            {
                i++;
            }

            if (readResult.ec != std::errc{} || (i < n && i == endValue))
            {
                code = INVALID_FILETYPE;
                break;
            }
            if (fileRow < 1 || fileRow > rows)
            {
                code = INVALID_SIZE;
                break;
            }

            int row = fileRow - 1;
            // Строки в столбце должны идти по возрастанию
            if ((lastCol != nullptr && lastCol->col == col && row <= lastNode->row) || matrix->nonZeroCount >= expected)
            {
                code = INVALID_FILETYPE;
            }
            else if (!std::isfinite(value) ||
                     std::fabs(value) > std::numeric_limits<float>::max() ||
                     static_cast<float>(value) == 0.0f)
            {
                code = INVALID_FILETYPE;
            }
            else
            {
                code = appendElement(matrix, row, col, static_cast<float>(value), lastCol, lastNode);
            }
        }
    }

    if (code == OK && matrix->nonZeroCount != expected)
    {
        code = INVALID_FILETYPE;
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

int saveMatrixToFile(const Matrix* matrix, const char* path)
{
    using namespace std;

    if (matrix == nullptr)
    {
        return INVALID_MATRIX;
    }

    if (path == nullptr || path[0] == '\0')
    {
        cout << "Не указан путь к файлу." << endl;
        return EXPORT_ERROR;
    }

    ofstream file(path);
    if (!file.is_open())
    {
        cout << "Не удалось открыть файл " << path << endl;
        return EXPORT_ERROR;
    }

    cout << "Началось сохранение матрицы." << endl;

    file.imbue(locale::classic());

    // Записываем размеры матрицы и количество ненулевых элементов
    file << matrix->rows << " " << matrix->cols << " "
        << matrix->nonZeroCount << "\n";

    const int n = 64 * 1024;
    char mas[n];
    // Запас под одну пару чисел с пробелами.
    const int pairReserve = 64;
    const Colhead* col = matrix->first_col;

    // Одна строка файла = один непустой столбец
    while (col != nullptr)
    {
        file << col->col + 1;

        const Node* node = getFirstNode(*matrix, col);
        while (node != nullptr)
        {
            ptrdiff_t i = 0;
            while (node != nullptr && n - i >= pairReserve)
            {
                if (!isfinite(node->value) || node->value == 0.0f)
                {
                    return EXPORT_ERROR;
                }

                mas[i] = ' ';
                i++;
                to_chars_result result = to_chars(mas + i, mas + n, node->row + 1);
                if (result.ec != errc{})
                {
                    return EXPORT_ERROR;
                }
                i = result.ptr - mas;

                mas[i] = ' ';
                i++;
                result = to_chars(mas + i, mas + n, static_cast<double>(node->value), chars_format::general, numeric_limits<double>::max_digits10);

                if (result.ec != errc{})
                {
                    return EXPORT_ERROR;
                }
                i = result.ptr - mas;
                node = getNextNode(*matrix, node);
            }

            file.write(mas, i);
            if (!file)
            {
                cout << "Ошибка записи столбца." << endl;
                return EXPORT_ERROR;
            }
        }

        file << "\n";

        if (!file)
        {
            cout << "Ошибка записи столбца." << endl;
            return EXPORT_ERROR;
        }

        col = col->next;
    }

    file.close();
    if (!file)
    {
        cout << "Ошибка при закрытии файла." << endl;
        return EXPORT_ERROR;
    }

    return OK;
}
