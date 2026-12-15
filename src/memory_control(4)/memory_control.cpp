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


Node* allocateNode(Matrix& matrix) noexcept
{
    NodeBlock* block = matrix.nodeBlocks;
    if (block == nullptr || block->used == NodeBlock::capacity)
    {
        block = new (std::nothrow) NodeBlock;
        if (block == nullptr)
        {
            return nullptr; 
        }
        block->previous = matrix.nodeBlocks;
        block->used = 0;
        matrix.nodeBlocks = block;
    }
    Node* node = &block->nodes[block->used];
    block->used = block->used + 1;
    return node;
}

int insertElement(
    Matrix* matrix,
    int row,
    int col,
    double value,
    Colhead*& lastCol,
    Node*& lastNode
)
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

    // Если столбцы идут по порядку, продолжаем поиск с последнего столбца
    if (lastCol != nullptr && lastCol->col <= col)
    {
        currentCol = lastCol;
    }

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
            newCol->first_el = nullptr;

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
        Node* currentNode = currentCol->first_el;

        // Продолжаем с последнего узла только в том же столбце
        if (lastCol == currentCol && lastNode != nullptr && lastNode->row <= row)
        {
            currentNode = lastNode;
        }

        while (currentNode != nullptr && currentNode->row < row)
        {
            previousNode = currentNode;
            currentNode = currentNode->next;
        }


        // Такой элемент уже существует
        if (currentNode != nullptr && currentNode->row == row)
        {
            code = DUPLICATE_ELEMENT;
        }
        else // элемента нет -> создаем
        {
            Node* newNode = allocateNode(*matrix);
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
                    currentCol->first_el = newNode;
                }
                // Вставляем между Node
                else
                {
                    newNode->next = currentNode;
                    previousNode->next = newNode;
                }

                matrix->nonZeroCount++;
                lastCol = currentCol;
                lastNode = newNode;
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
        return INVALID_ARGUMENT;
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
        matrix->rows = rows;
        matrix->cols = cols;
        matrix->nonZeroCount = 0;
        matrix->first_col = nullptr;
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

        while (currentCol != nullptr)
        {
            Colhead* nextCol = currentCol->next;
            delete currentCol;
            currentCol = nextCol;
        }

        while (matrix->nodeBlocks != nullptr)
        {
            NodeBlock* block = matrix->nodeBlocks;
            matrix->nodeBlocks = block->previous;
            delete block;
        }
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

    // Создаём пустую матрицу
    Matrix* matrix = nullptr;
    code = createMatrix(rows, cols, matrix);
    if (code != OK)
    {
        return code;
    }

    Colhead* lastCol = nullptr; // последний столбец
    long long loaded = 0;       // сколько элементов считали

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
                buffer.resize(searchStart + blockSize);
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

        // Новый столбец
        Colhead* newCol = new (std::nothrow) Colhead;
        if (newCol == nullptr)
        {
            code = MEMORY_ERROR;
            break;
        }

        newCol->col = col;
        newCol->first_el = nullptr;
        newCol->next = nullptr;

        if (lastCol == nullptr) // первый столбец
        {
            matrix->first_col = newCol;
        }
        else // добавляем в конец
        {
            lastCol->next = newCol;
        }
        lastCol = newCol;

        // Считываем пары чисел (номер строки и значение)
        Node* lastNode = nullptr;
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
            if ((lastNode != nullptr && row <= lastNode->row) || loaded >= expected)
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
                Node* newNode = allocateNode(*matrix);
                if (newNode == nullptr)
                {
                    code = MEMORY_ERROR;
                }
                else
                {
                    newNode->row = row;
                    newNode->value = static_cast<float>(value);
                    newNode->next = nullptr;

                    if (lastNode == nullptr) // первый элемент столбца
                    {
                        newCol->first_el = newNode;
                    }
                    else // добавляем в конец
                    {
                        lastNode->next = newNode;
                    }

                    lastNode = newNode;
                    loaded++;
                }
            }
        }
    }

    // Проверяем количество элементов по заголовку файла
    if (code == OK && loaded != expected)
    {
        code = INVALID_FILETYPE;
    }

    // При ошибке удаляем частично созданную матрицу
    if (code != OK)
    {
        deleteMatrix(matrix);
    }
    else
    {
        matrix->nonZeroCount = loaded;
        result = matrix;
    }

    return code;
}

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

        const Node* node = col->first_el;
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
                node = node->next;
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
