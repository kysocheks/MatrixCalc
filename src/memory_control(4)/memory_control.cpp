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
            // Создаём новый Node (аккуратно)
            Node* newNode = new (std::nothrow) Node;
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
            // проходимся по каждому столбцу
            Colhead* nextCol = currentCol->next;
            Node* currentNode = currentCol->first_el;

            // проходимся по каждому элементу
            while (currentNode != nullptr)
            {
                Node* nextNode = currentNode->next;
                delete currentNode;
                currentNode = nextNode;
            }
            delete currentCol;

            currentCol = nextCol;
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
                            newCol->first_el = nullptr;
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
                                        // Создаём новый элемент
                                        Node* newNode =
                                            new (std::nothrow) Node;

                                        if (newNode == nullptr)
                                        {
                                            code = MEMORY_ERROR;
                                        }
                                        else
                                        {
                                            newNode->row = row;
                                            newNode->value = static_cast<float>(value);
                                            newNode->next = nullptr;

                                            // Первый элемент столбца
                                            if (newCol->first_el == nullptr)
                                            {
                                                newCol->first_el = newNode;
                                            }
                                            else
                                            {
                                                // Добавляем в конец
                                                lastNode->next = newNode;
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
                                newCol->first_el == nullptr)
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

int saveMatrixToFile(const Matrix* matrix, const char* path)
{
    // Проверка наличия матрицы
    if (matrix == nullptr)
    {
        return INVALID_MATRIX;
    }

    // Проверка корректности пути к файлу
    if (path == nullptr || path[0] == '\0')
    {
        std::cout << "Invalid path\n";
        return EXPORT_ERROR;
    }

    std::ofstream file(path);

    // Проверка открытия файла
    if (!file.is_open())
    {
        std::cout << "File opening error: " << path << "\n";
        return EXPORT_ERROR;
    }

    file.imbue(std::locale::classic());

    // Запись заголовка файла
    file << matrix->rows << " " << matrix->cols << " " << matrix->nonZeroCount << "\n";

    const Colhead* col = matrix->first_col;
    char buffer[64];

    // Проход по непустым столбцам матрицы
    while (col != nullptr)
    {
        file << col->col + 1;

        const Node* node = col->first_el;

        // Проход по элементам текущего столбца
        while (node != nullptr)
        {
            if (!std::isfinite(node->value) || node->value == 0.0f)
            {
                return EXPORT_ERROR;
            }

            // Преобразование значения в текст без потери точности
            std::to_chars_result result = std::to_chars(
                buffer,
                buffer + sizeof(buffer),
                static_cast<double>(node->value)
            );

            // Проверка ошибки преобразования
            if (result.ec != std::errc{})
            {
                std::cout << "Number conversion error: " << node->value << "\n";
                return EXPORT_ERROR;
            }

            // Запись номера строки и значения элемента
            file << " " << node->row + 1 << " ";
            file.write(buffer, result.ptr - buffer);

            node = node->next;
        }

        file << "\n";

        // Проверка успешности записи столбца
        if (!file)
        {
            std::cout << "Column writing error\n";
            return EXPORT_ERROR;
        }

        col = col->next;
    }

    file.close();

    // Проверка ошибок при завершении записи
    if (!file)
    {
        std::cout << "File closing error\n";
        return EXPORT_ERROR;
    }

    return OK;
}
