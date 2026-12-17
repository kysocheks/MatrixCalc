#include "memory_control.h"
#include "../main_control(1)/error_codes.h"

#include <new>
#include <cmath>

#include <string>
#include <sstream>

#include <fstream>
#include <iostream>
#include <charconv>
#include <system_error>
#include <locale>
#include <limits>

//noexcept означает, что функция выделяет узел и гарантирует,
//что не выбросит ни одного исключения (включая std::bad_alloc),
//а об ошибке нехватки памяти сообщит через возвращаемое значение
//обычно возвращая nullptr.


// УБРАТЬ RETURNЫ
Node* getNode(const Matrix& matrix, NodeId id) noexcept
{
    // невалид
    if (id == INVALID_NODE || matrix.nodeBlocks == nullptr)
    {
        return nullptr;
    }
    // достаем значения из ID
    // [ 0005 ][ 0026 ]
    const uint32_t blockIndex = id >> 16; // достаем левую часть [ 0005 ]
    const uint32_t offset = id & 0xFFFFu; // правую [ 0026 ] (полностью закрыть нулями девую)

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

Node* getFirstNode(const Matrix& matrix, const Colhead* column) noexcept
{
    if (column == nullptr)
    {
        return nullptr;
    }

    return getNode(matrix, column->first_el);
}

Node* getNextNode(const Matrix& matrix, const Node* node) noexcept
{
    if (node == nullptr)
    {
        return nullptr;
    }

    return getNode(matrix, node->next);
}

// матвей ты писал ты обьясняй. комментариев нет. разбираться не буду
Node* allocateNode(Matrix& matrix, NodeId& id) noexcept
{
    id = INVALID_NODE;

    NodeBlock* block = nullptr;

    if (matrix.nodeBlockCount == 0 || matrix.nodeBlocks[matrix.nodeBlockCount - 1]->used == NodeBlock::capacity)
    {
        // При необходимости увеличиваем небольшую таблицу указателей на блоки.
        if (matrix.nodeBlockCount == matrix.nodeBlockCapacity)
        {
            uint32_t newCapacity = (matrix.nodeBlockCapacity == 0) ? 16u : matrix.nodeBlockCapacity * 2u;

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

        // NodeId = blockIndex * 65536 + offset.
        // UINT32_MAX зарезервирован под INVALID_NODE.
        const uint64_t firstId = static_cast<uint64_t>(matrix.nodeBlockCount) * NodeBlock::capacity;

        if (firstId >= static_cast<uint64_t>(INVALID_NODE))
        {
            return nullptr;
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

    id = static_cast<NodeId>(
        static_cast<uint64_t>(blockIndex) * NodeBlock::capacity + offset
    );

    Node* node = &block->nodes[offset];
    block->used++;
    node->next = INVALID_NODE;

    return node;
}

// отказаться от этого.
int insertElement(Matrix* matrix, int row, int col, double value)
{
    int code = OK;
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


    // Ищем место для столбца
    Colhead* previousCol = nullptr;
    Colhead* currentCol = matrix->first_col;
    bool columnCreated = false;

    while (currentCol != nullptr && currentCol->col < col)
    {
        previousCol = currentCol;
        currentCol = currentCol->next;
    }

    // Столбца с таким номером ещё нет
    if (currentCol == nullptr || currentCol->col != col)
    {
        Colhead* newCol = new (std::nothrow) Colhead; // аккуратно выделяем память
        if (newCol == nullptr)  // сразу отлавливаем ошибку
        {
            code = MEMORY_ERROR;
        }
        else // иначе продолжаем работу
        {
            newCol->col = col;
            newCol->first_el = INVALID_NODE;

            // Вставляем новый столбец в начало
            if (previousCol == nullptr)
            {
                newCol->next = matrix->first_col;
                matrix->first_col = newCol;
            }
            // Вставляем между столбцами
            else
            {
                newCol->next = currentCol;
                previousCol->next = newCol;
            }
            currentCol = newCol;
            columnCreated = true;
        }
    }

    if (code == OK) // если стоблец успешно найден, без ошибок
    {
        // Ищем место для строки.
        Node* previousNode = nullptr;
        Node* currentNode = getFirstNode(*matrix, currentCol);
        while (currentNode != nullptr && currentNode->row < row)
        {
            previousNode = currentNode;
            currentNode = getNextNode(*matrix, currentNode);
        }


        // Такой элемент уже существует
        if (currentNode != nullptr && currentNode->row == row)
        {
            code = DUPLICATE_ELEMENT;
        }
        else // элемента нет -> создаем
        {
            NodeId newNodeId = INVALID_NODE;
            Node* newNode = allocateNode(*matrix, newNodeId);
            if (newNode == nullptr)
            {
                code = MEMORY_ERROR;
                // Если узел не создан, новый пустой столбец тоже удаляем
                if (columnCreated)
                {
                    if (previousCol == nullptr)
                    {
                        matrix->first_col = currentCol->next;
                    }
                    else
                    {
                        previousCol->next = currentCol->next;
                    }
                    delete currentCol;
                }
            }
            else
            {
                newNode->row = row;
                newNode->value = storedValue;

                // Вставляем Node в начало
                if (previousNode == nullptr)
                {
                    newNode->next = currentCol->first_el;
                    currentCol->first_el = newNodeId;
                }
                // Вставляем между Node
                else
                {
                    newNode->next = (currentNode == nullptr)
                        ? INVALID_NODE
                        : currentNode->next;
                    previousNode->next = newNodeId;
                }

                matrix->nonZeroCount++;
            }
        }
    }
    return code;
}

int createMatrix(int rows, int cols, Matrix*& result)
{
    if (rows < 1 || rows > 100000 || cols < 1 || cols > 100000)
    {
        return INVALID_SIZE;
    }
    if (result != nullptr)
    {
        return INVALID_ARGUMENT; // поправить. убрать return'ы
    }
    int code = OK;
    // создаем матрицу
    Matrix* matrix = new (std::nothrow) Matrix;
    if (matrix == nullptr)
    {
        code = MEMORY_ERROR;
    }
    else
    {
        // ининициализация всех полей
        matrix->rows = rows;
        matrix->cols = cols;
        matrix->nonZeroCount = 0;
        matrix->first_col = nullptr;

        matrix->nodeBlocks = nullptr;
        matrix->nodeBlockCount = 0;
        matrix->nodeBlockCapacity = 0;
        // возвращаем
        result = matrix;

    }
    return code;
}

void deleteMatrix(Matrix*& matrix)
{
    if (matrix != nullptr)
    {
        Colhead* currentCol = matrix->first_col;
        // проходимся по столбцам, удаляем
        while (currentCol != nullptr)
        {
            Colhead* nextCol = currentCol->next;
            delete currentCol;
            currentCol = nextCol;
        }
        // проходимся по блокам, удаляем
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

    // Первый этап. Создать пустую матрицу
    int createCode = createMatrix(
        rows,
        cols,
        matrix
    );

    if (createCode != OK)
    {
        code = createCode;
    }
    else
    {
        Colhead* lastCol = nullptr; // указатель на последний столбец
        int prevCol = -1;            // предыдущий столбец
        long long loaded = 0;        // сколько реально загрузили

        std::string line;

        // Одна строка = один столбец.
        while (code == OK &&
               std::getline(file, line))
        {
            if (line.find_first_not_of(" \t\r") == std::string::npos)
            {
                // Пропускаем пустую строку
            }
            else
            {
                // Поток для чтения текущей строки
                std::stringstream lineStream(line);

                int fileCol;

                // Считываем первое значение строки — столбец
                if (!(lineStream >> fileCol))
                {
                    code = INVALID_FILETYPE;
                }
                else if (fileCol < 1 || fileCol > cols)
                {
                    code = INVALID_SIZE;
                }
                else
                {
                    // Точка используется в формате из проекта данных.
                    // Старые файлы без точки тоже читаем.
                    lineStream >> std::ws;
                    if (lineStream.peek() == '.')
                    {
                        lineStream.get();
                    }
                    // В файле индексы с 1, в памяти с 0
                    int col = fileCol - 1;

                    // Файл должен быть отсортирован по столбцам
                    if (col <= prevCol)
                    {
                        code = INVALID_FILETYPE;
                    }
                    else
                    {
                        // Создаём новый столбец
                        Colhead* newCol =
                            new (std::nothrow) Colhead;

                        if (newCol == nullptr)
                        {
                            code = MEMORY_ERROR;
                        }
                        else
                        {
                            // Создаём структуру столбца
                            newCol->col = col;
                            newCol->first_el = INVALID_NODE;
                            newCol->next = nullptr;

                            // Вставка столбца в матрицу
                            if (matrix->first_col == nullptr)
                            {
                                // Первый столбец
                                matrix->first_col = newCol;
                            }
                            else
                            {
                                // Добавляем в конец
                                lastCol->next = newCol;
                            }

                            // Запоминаем последний столбец
                            lastCol = newCol;

                            // Работа с элементами текущего столбца
                            Node* lastNode = nullptr;

                            // Предыдущая строка
                            int prevRow = -1;

                            // Читаем пары:
                            // строка значение
                            while (code == OK) // --------- работа с элементами столбца ---
                            {
                                int fileRow;
                                double value;

                                // Если пары закончились,
                                // переходим к следующему столбцу
                                lineStream >> std::ws;
                                if (lineStream.eof())
                                {
                                    break;
                                }
                                if (!(lineStream >> fileRow))
                                {
                                    code = INVALID_FILETYPE;
                                    break;
                                }

                                // После строки обязательно
                                // должно идти значение
                                if (!(lineStream >> value))
                                {
                                    code = INVALID_FILETYPE;
                                }
                                else if (fileRow < 1 ||
                                         fileRow > rows)
                                {
                                    code = INVALID_SIZE;
                                }
                                else if (!std::isfinite(value) || value == 0.0 ||
                                         std::fabs(value) > std::numeric_limits<float>::max() ||
                                         loaded >= expected)
                                {
                                    code = INVALID_FILETYPE;
                                }
                                else if (static_cast<float>(value) == 0.0f)
                                {
                                    code = INVALID_FILETYPE;
                                }
                                else
                                {
                                    // В файле с 1, в памяти с 0
                                    int row = fileRow - 1;

                                    // Строки должны быть отсортированы
                                    if (row <= prevRow)
                                    {
                                        code = INVALID_FILETYPE;
                                    }
                                    else
                                    {
                                        NodeId newNodeId = INVALID_NODE;
                                        Node* newNode = allocateNode(*matrix, newNodeId);

                                        if (newNode == nullptr)
                                        {
                                            code = MEMORY_ERROR;
                                        }
                                        else
                                        {
                                            newNode->row = row;
                                            newNode->value = static_cast<float>(value);
                                            newNode->next = INVALID_NODE;

                                            // Первый элемент столбца
                                            if (newCol->first_el == INVALID_NODE)
                                            {
                                                newCol->first_el = newNodeId;
                                            }
                                            else
                                            {
                                                // Добавляем в конец
                                                lastNode->next = newNodeId;
                                            }

                                            // Запоминаем последний элемент
                                            lastNode = newNode;

                                            // Запоминаем строку
                                            // для следующей проверки
                                            prevRow = row;

                                            // Увеличиваем количество
                                            loaded++;
                                        }
                                    }
                                }
                            }

                            // Работа со строкой завершена.
                            // В каждом столбце должен быть
                            // хотя бы один элемент.
                            if (code == OK &&
                                newCol->first_el == INVALID_NODE)
                            {
                                code = INVALID_FILETYPE;
                            }

                            // Запоминаем столбец для следующей
                            // проверки сортировки
                            prevCol = col;
                        }
                    }
                }

                // После последней пары не должно остаться лишних данных
                if (code == OK)
                {
                    lineStream >> std::ws;

                    if (!lineStream.eof())
                    {
                        code = INVALID_FILETYPE;
                    }
                }
            }
        }

        // Если чтение завершилось не из-за EOF,
        // значит произошла ошибка чтения.
        if (code == OK &&
            (file.bad() || !file.eof()))
        {
            code = IMPORT_ERROR;
        }

        // Количество считанных элементов должно
        // совпадать с количеством из заголовка.
        if (code == OK &&
            loaded != expected)
        {
            code = INVALID_FILETYPE;
        }

        // Если всё прошло успешно,
        // передаём матрицу наружу.
        if (code == OK)
        {
            matrix->nonZeroCount = loaded;
            result = matrix;
        }
    }

    // При любой ошибке удаляем частично
    // созданную матрицу.
    if (code != OK)
    {
        deleteMatrix(matrix);
    }

    return code;
}

// матвей.
int saveMatrixToFile(const Matrix* matrix, const char* path)
{
    using namespace std;

    // Проверка наличия матрицы
    if (matrix == nullptr)
    {
        return INVALID_MATRIX;
    }

    // Проверка пути к файлу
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
    // 64 байт хватает на номер строки, значение и два пробела.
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
            // записываем пару чисел (строка+значение) в массив - массив потом записываем в файл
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
                // result.ptr указывает на первое свободное место в массиве.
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





