#include "memory_control.h"
#include "../main_control(1)/error_codes.h"

#include <atomic>
#include <cstdlib>
#include <memory>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <new>
#include <cmath>

#include <string>
#include <cstddef>

#include <fstream>
#include <filesystem>
#include <iostream>
#include <charconv>
#include <system_error>
#include <locale>
#include <limits>

static const long long mb = 1024 * 1024;
static std::atomic<long long> blockBytes = 0;

static long long availableMemory()
{
#ifdef _WIN32
    MEMORYSTATUSEX info = {};
    info.dwLength = sizeof(info);
    if (GlobalMemoryStatusEx(&info))
    {
        return static_cast<long long>(info.ullAvailPhys);
    }
#else
    std::ifstream file("/proc/meminfo");
    std::string name;
    long long value;
    while (file >> name >> value)
    {
        if (name == "MemAvailable:")
        {
            return value * 1024;
        }
        file.ignore(256, '\n');
    }
#endif
    return 0;
}

// Создать временный файл. На Linux имя сразу удаляется, файл живёт до fclose.
static std::FILE* openTempFile()
{
#ifdef _WIN32
    wchar_t folder[MAX_PATH + 1];
    DWORD size = GetTempPathW(MAX_PATH + 1, folder);
    if (size == 0 || size > MAX_PATH)
    {
        return nullptr;
    }
    wchar_t name[MAX_PATH + 1];
    if (!GetTempFileNameW(folder, L"mtx", 0, name))
    {
        return nullptr;
    }
    std::FILE* file = nullptr;
    if (_wfopen_s(&file, name, L"w+bD") != 0)
    {
        DeleteFileW(name);
        return nullptr;
    }
    return file;
#else
    const char* folder = std::getenv("HOME");
    if (folder == nullptr || folder[0] == '\0')
    {
        folder = ".";
    }
    std::string name = std::string(folder) + "/.matrixcalc-XXXXXX";
    int fd = mkstemp(name.data());
    if (fd < 0)
    {
        return nullptr;
    }
    // Файл доступен только через открытый дескриптор.
    if (unlink(name.c_str()) != 0)
    {
        close(fd);
        return nullptr;
    }
    std::FILE* file = fdopen(fd, "w+b");
    if (file == nullptr)
    {
        close(fd);
    }
    return file;
#endif
}

int prepareStorage(Matrix* matrix, long long count, bool useFile, long long extraBytes)
{
    // Сначала пробуем блоки памяти, затем переходим к файлу.
    if (matrix == nullptr || matrix->file != nullptr || matrix->nonZeroCount != 0 || count < 0)
    {
        return INVALID_ARGUMENT;
    }
    if (count > static_cast<long long>(matrix->rows) * matrix->cols)
    {
        return INVALID_SIZE;
    }
    long long blocks = (count + NodeBlock::capacity - 1) / NodeBlock::capacity;
    long long bytes = blocks * sizeof(NodeBlock) + matrix->cols * 64LL + extraBytes;
    long long available = availableMemory();
    // Оставляем 1 ГиБ под систему, интерфейс и рабочие буферы.
    if (!useFile && count <= INVALID_NODE && blockBytes + bytes <= defaultMatrixLimit &&
        (available == 0 || bytes + 1024 * mb <= available))
    {
        return OK;
    }

    matrix->file = openTempFile();
    if (matrix->file == nullptr)
    {
        return EXPORT_ERROR;
    }
    return OK;
}

static int writePart(Matrix* matrix);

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

        blockBytes += sizeof(NodeBlock);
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
    // Быстрый путь используется, когда элементы уже идут по порядку.
    if (matrix == nullptr)
    {
        return INVALID_MATRIX;
    }
    if (row < 0 || row >= matrix->rows || col < 0 || col >= matrix->cols ||
        !std::isfinite(value) || value == 0.0f)
    {
        return INVALID_ARGUMENT;
    }

    // Столбец целиком попадает в одну порцию.
    if (matrix->file != nullptr && lastCol != nullptr && col > lastCol->col &&
        matrix->nonZeroCount - matrix->savedCount >= partSize)
    {
        int code = writePart(matrix);
        if (code != OK)
        {
            return code;
        }
        lastCol = nullptr;
        lastNode = nullptr;
    }
    if (matrix->nonZeroCount - matrix->savedCount >= INVALID_NODE)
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
    // Этот путь нужен для ручного ввода, где порядок может быть любым.
    if (matrix == nullptr)
    {
        return INVALID_MATRIX;
    }
    if (row < 0 || row >= matrix->rows || col < 0 || col >= matrix->cols ||
        !std::isfinite(value) || value == 0.0)
    {
        return INVALID_ARGUMENT;
    }
    if (matrix->file != nullptr)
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

    Colhead* previousCol = nullptr;
    Colhead* currentCol = matrix->first_col;
    while (currentCol != nullptr && currentCol->col < col)
    {
        previousCol = currentCol;
        currentCol = currentCol->next;
    }

    bool newColumn = currentCol == nullptr || currentCol->col != col;
    if (newColumn)
    {
        currentCol = new (std::nothrow) Colhead;
        if (currentCol == nullptr)
        {
            return MEMORY_ERROR;
        }
        currentCol->col = col;
        currentCol->first_el = INVALID_NODE;
        currentCol->next = matrix->first_col;
        if (previousCol != nullptr)
        {
            currentCol->next = previousCol->next;
        }
    }

    Node* previousNode = nullptr;
    NodeId currentId = currentCol->first_el;
    Node* currentNode = getNode(*matrix, currentId);
    while (currentNode != nullptr && currentNode->row < row)
    {
        previousNode = currentNode;
        currentId = currentNode->next;
        currentNode = getNode(*matrix, currentId);
    }
    if (currentNode != nullptr && currentNode->row == row)
    {
        if (newColumn)
        {
            delete currentCol;
        }
        return DUPLICATE_ELEMENT;
    }

    NodeId id;
    Node* node = allocateNode(*matrix, id);
    if (node == nullptr)
    {
        if (newColumn)
        {
            delete currentCol;
        }
        return MEMORY_ERROR;
    }
    node->row = row;
    node->value = storedValue;
    node->next = currentId;
    if (previousNode == nullptr)
    {
        currentCol->first_el = id;
    }
    else
    {
        previousNode->next = id;
    }
    if (newColumn)
    {
        if (previousCol == nullptr)
        {
            matrix->first_col = currentCol;
        }
        else
        {
            previousCol->next = currentCol;
        }
    }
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

static void clearPart(Matrix* matrix)
{
    while (matrix->first_col != nullptr)
    {
        Colhead* col = matrix->first_col;
        matrix->first_col = col->next;
        delete col;
    }

    for (uint32_t i = 0; i < matrix->nodeBlockCount; i++)
    {
        delete matrix->nodeBlocks[i];
    }
    blockBytes -= matrix->nodeBlockCount * sizeof(NodeBlock);
    delete[] matrix->nodeBlocks;
    matrix->nodeBlocks = nullptr;
    matrix->nodeBlockCount = 0;
    matrix->nodeBlockCapacity = 0;
}

void deleteMatrix(Matrix*& matrix)
{
    if (matrix != nullptr)
    {
        clearPart(matrix);
        if (matrix->file != nullptr)
        {
            std::fclose(matrix->file);
        }
        delete matrix;
        matrix = nullptr;
    }
}

// В бинарной порции отрицательная запись открывает столбец.
struct FileEntry
{
    int index;
    float value;
};

static int writePart(Matrix* matrix)
{
    // Порция хранится в памяти до полной записи и затем очищается.
    if (matrix->first_col == nullptr)
    {
        return OK;
    }

    long long count = matrix->nonZeroCount - matrix->savedCount;
    std::unique_ptr<FileEntry[]> buffer(new (std::nothrow) FileEntry[count + matrix->cols]);
    if (!buffer)
    {
        return MEMORY_ERROR;
    }

    int size = 0;
    for (Colhead* col = matrix->first_col; col != nullptr; col = col->next)
    {
        buffer[size++] = {-col->col - 1, 0.0f};
        Node* node = getFirstNode(*matrix, col);
        while (node != nullptr)
        {
            buffer[size++] = {node->row, node->value};
            node = getNextNode(*matrix, node);
        }
    }

    if (std::fwrite(&size, sizeof(size), 1, matrix->file) != 1 ||
        std::fwrite(buffer.get(), sizeof(FileEntry), size, matrix->file) != static_cast<size_t>(size))
    {
        return EXPORT_ERROR;
    }
    matrix->savedCount = matrix->nonZeroCount;
    clearPart(matrix);
    return OK;
}

int finishStorage(Matrix* matrix)
{
    if (matrix->file == nullptr)
    {
        return OK;
    }
    int code = writePart(matrix);
    if (code == OK && std::fflush(matrix->file) != 0)
    {
        code = EXPORT_ERROR;
    }
    return code;
}

MatrixReader::MatrixReader(const Matrix* matrix)
{
    source = matrix;
    data = matrix;
    column = matrix->first_col;
    part.rows = matrix->rows;
    part.cols = matrix->cols;
}

MatrixReader::~MatrixReader()
{
    clearPart(&part);
}

int MatrixReader::nextPart()
{
    // Для матрицы в памяти возвращаем её список, для файла читаем одну порцию.
    if (column != nullptr || source->file == nullptr || loaded == source->nonZeroCount)
    {
        return OK;
    }

    clearPart(&part);
    part.nonZeroCount = 0;
    std::FILE* file = source->file;
    if (loaded == 0)
    {
        if (std::fseek(file, 0, SEEK_SET) != 0)
        {
            return IMPORT_ERROR;
        }
    }
    else if (std::fsetpos(file, &position) != 0)
    {
        return IMPORT_ERROR;
    }

    int size;
    if (std::fread(&size, sizeof(size), 1, file) != 1 ||
        size < 2 || size > partSize + source->rows + source->cols)
    {
        return IMPORT_ERROR;
    }
    std::unique_ptr<FileEntry[]> buffer(new (std::nothrow) FileEntry[size]);
    if (!buffer)
    {
        return MEMORY_ERROR;
    }
    if (std::fread(buffer.get(), sizeof(FileEntry), size, file) != static_cast<size_t>(size) ||
        std::fgetpos(file, &position) != 0)
    {
        return IMPORT_ERROR;
    }

    Colhead* lastCol = nullptr;
    Node* lastNode = nullptr;
    int col = -1;
    for (int i = 0; i < size; i++)
    {
        int index = buffer[i].index;
        if (index < 0)
        {
            if (index < -source->cols || -index - 1 <= col || i + 1 == size || buffer[i + 1].index < 0)
            {
                return IMPORT_ERROR;
            }
            col = -index - 1;
        }
        else
        {
            int code = appendElement(&part, index, col, buffer[i].value, lastCol, lastNode);
            if (code != OK)
            {
                return code;
            }
        }
    }

    loaded += part.nonZeroCount;
    if (loaded > source->nonZeroCount)
    {
        return IMPORT_ERROR;
    }
    data = &part;
    column = part.first_col;
    return OK;
}

int loadMatrixDirect(
    int rows,
    int cols,
    long long expected,
    std::ifstream& file,
    Matrix*& result
)
{
    // Читаем текстовый файл небольшими кусками, а не целиком.
    int code = OK;
    if (result != nullptr || expected < 0 ||
        expected > static_cast<long long>(rows) * cols / 10)
    {
        return INVALID_ARGUMENT;
    }

    Matrix* matrix = nullptr;
    code = createMatrix(rows, cols, matrix);
    if (code != OK)
    {
        return code;
    }

    code = prepareStorage(matrix, expected);
    if (code != OK)
    {
        deleteMatrix(matrix);
        return code;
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

    if (code == OK)
    {
        code = finishStorage(matrix);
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

    ofstream file(filesystem::u8path(path));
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
    MatrixReader reader(matrix);
    while (true)
    {
        int code = reader.nextPart();
        if (code != OK)
        {
            return code;
        }
        const Colhead* col = reader.column;
        if (col == nullptr)
        {
            break;
        }
        file << col->col + 1;

        const Node* node = getFirstNode(*reader.data, col);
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
                node = getNextNode(*reader.data, node);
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

        reader.column = col->next;
    }

    file.close();
    if (!file)
    {
        cout << "Ошибка при закрытии файла." << endl;
        return EXPORT_ERROR;
    }

    return OK;
}
