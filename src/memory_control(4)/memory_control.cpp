#include "memory_control.h"
#include "../main_control(1)/error_codes.h"

#include <atomic>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <locale>
#include <memory>
#include <new>
#include <string>
#include <system_error>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#endif

// Бюджет памяти общий для исходных матриц и результата.
constexpr long long mebibyte = 1024 * 1024;
constexpr long long systemReserve = 1024 * mebibyte;
static std::atomic<long long> memoryLimit = defaultMatrixLimit;
static std::atomic<long long> blockBytes = 0;

// -------------------- Блоки и узлы --------------------

// При росте копируем только указатели. Узлы могут уже использоваться при обходе.
static bool growBlockTable(Matrix& matrix)
{
    const uint32_t capacity = matrix.nodeBlockCapacity == 0 ? 16 : matrix.nodeBlockCapacity * 2;
    if (capacity < matrix.nodeBlockCapacity)
    {
        return false;
    }

    NodeBlock** blocks = new (std::nothrow) NodeBlock*[capacity];
    if (blocks == nullptr)
    {
        return false;
    }
    for (uint32_t i = 0; i < matrix.nodeBlockCount; ++i)
    {
        blocks[i] = matrix.nodeBlocks[i];
    }
    delete[] matrix.nodeBlocks;
    matrix.nodeBlocks = blocks;
    matrix.nodeBlockCapacity = capacity;
    return true;
}

static bool addBlock(Matrix& matrix)
{
    if (matrix.nodeBlockCount == matrix.nodeBlockCapacity && !growBlockTable(matrix))
    {
        return false;
    }

    NodeBlock* block = new (std::nothrow) NodeBlock;
    if (block == nullptr)
    {
        return false;
    }
    block->used = 0;
    matrix.nodeBlocks[matrix.nodeBlockCount++] = block;
    blockBytes += sizeof(NodeBlock);
    return true;
}

Node* allocateNode(Matrix& matrix, NodeId& id) noexcept
{
    id = INVALID_NODE;
    if (matrix.nodeBlockCount == 0 ||
        matrix.nodeBlocks[matrix.nodeBlockCount - 1]->used == NodeBlock::capacity)
    {
        if (!addBlock(matrix))
        {
            return nullptr;
        }
    }

    NodeBlock* block = matrix.nodeBlocks[matrix.nodeBlockCount - 1];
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

// -------------------- Добавление элементов --------------------

static int writePart(Matrix* matrix);

// Последовательная запись не требует поиска места в списке.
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

    // Порцию сбрасываем только при переходе к новому столбцу. Иначе при
    // чтении пришлось бы собирать один столбец из двух разных порций.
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

    // Последние записанные узел и столбец должны оставаться концами своих списков.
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

// Ручной ввод может прийти в произвольном порядке. Ищем место для вставки
// сначала в списке столбцов, затем среди строк выбранного столбца.
int insertElement(Matrix* matrix, int row, int col, double value)
{
    if (matrix == nullptr)
    {
        return INVALID_MATRIX;
    }
    if (row < 0 || row >= matrix->rows || col < 0 || col >= matrix->cols ||
        !fitsFloat(value) || value == 0.0)
    {
        return INVALID_ARGUMENT;
    }
    if (matrix->file != nullptr)
    {
        return INVALID_ARGUMENT;
    }

    float storedValue = static_cast<float>(value);
    if (storedValue == 0.0f)
    {
        return INVALID_ARGUMENT;
    }

    // place указывает либо на first_col, либо на next предыдущего столбца.
    // В обоих случаях одна и та же операция *place = column свяжет список.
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

    // Для строк повторяем тот же поиск, но в списке хранятся номера узлов.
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

// -------------------- Создание и удаление матрицы --------------------

int createMatrix(int rows, int cols, Matrix*& result)
{
    if (!validSize(rows, cols))
    {
        return INVALID_SIZE;
    }
    if (result != nullptr)
    {
        return INVALID_ARGUMENT;
    }

    result = new (std::nothrow) Matrix;
    if (result == nullptr)
    {
        return MEMORY_ERROR;
    }
    result->rows = rows;
    result->cols = cols;
    return OK;
}

// При смене порции сохраняем размер матрицы, счётчики и открытый файл.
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

// -------------------- Выбор между памятью и файлом --------------------

void setMatrixMemoryLimit(long long bytes)
{
    if (bytes >= 0)
    {
        memoryLimit = bytes;
    }
}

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

long long workspaceBytes()
{
    const long long available = availableMemory();
    if (available == 0)
    {
        return 64 * mebibyte;
    }
    if (available <= systemReserve)
    {
        return available / 8;
    }
    return available - systemReserve;
}

// Временный файл удаляется при закрытии последнего дескриптора.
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
    if (matrix == nullptr || matrix->file != nullptr || matrix->nonZeroCount != 0 || count < 0)
    {
        return INVALID_ARGUMENT;
    }
    if (count > cellCount(matrix->rows, matrix->cols))
    {
        return INVALID_SIZE;
    }

    // Округляем вверх до целых блоков и оставляем запас на заголовки столбцов.
    const long long blocks = (count + NodeBlock::capacity - 1) / NodeBlock::capacity;
    const long long bytes = blocks * sizeof(NodeBlock) + matrix->cols * 64LL + extraBytes;
    const long long available = availableMemory();

    // Оставляем 1 ГиБ под систему, интерфейс и рабочие буферы.
    if (!useFile && count <= INVALID_NODE && blockBytes + bytes <= memoryLimit &&
        (available == 0 || bytes + systemReserve <= available))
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

// -------------------- Запись во временный файл --------------------

// В начале порции хранится число записей. Заголовок столбца j кодируем
// как -(j + 1), чтобы отличить даже нулевой столбец от строки с номером 0.
struct FileEntry
{
    int index;
    float value;
};

static int checkFileSize(Matrix* matrix, long long bytes)
{
    constexpr long long resultWarningBytes = 20000000000LL;
    if (!matrix->checkResultSize || bytes < resultWarningBytes)
    {
        return OK;
    }
    if (matrix->confirm == nullptr)
    {
        return RESULT_TOO_LARGE;
    }
    if (!matrix->confirm(bytes))
    {
        return OPERATION_CANCELLED;
    }

    // Разрешение действует до конца текущего вычисления.
    matrix->checkResultSize = false;
    return OK;
}

static int writePart(Matrix* matrix)
{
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

    long long bytes = matrix->fileBytes + sizeof(size) + size * sizeof(FileEntry);
    int code = checkFileSize(matrix, bytes);
    if (code != OK)
    {
        return code;
    }

    if (std::fwrite(&size, sizeof(size), 1, matrix->file) != 1 ||
        std::fwrite(buffer.get(), sizeof(FileEntry), size, matrix->file) != static_cast<size_t>(size))
    {
        return EXPORT_ERROR;
    }
    matrix->fileBytes = bytes;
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

// -------------------- Формирование результата --------------------

int MatrixWriter::start(int rows, int cols, long long count, bool useFile, long long extraBytes)
{
    int code = createMatrix(rows, cols, matrix);
    if (code != OK)
    {
        return code;
    }
    return prepareStorage(matrix, count, useFile, extraBytes);
}

int MatrixWriter::finish(Matrix*& result)
{
    if (matrix == nullptr || result != nullptr)
    {
        return INVALID_ARGUMENT;
    }
    int code = finishStorage(matrix);
    if (code != OK)
    {
        return code;
    }

    // Передаём владение только после успешной записи последней порции.
    matrix->confirm = nullptr;
    matrix->checkResultSize = false;
    result = matrix;
    matrix = nullptr;
    lastCol = nullptr;
    lastNode = nullptr;
    return OK;
}

// -------------------- Чтение из временного файла --------------------

// При работе в памяти data сразу указывает на исходную матрицу.
// Для файла каждый читатель восстанавливает столбцы в собственный буфер part.
MatrixReader::MatrixReader(const Matrix* matrix)
    : source(matrix), data(matrix), column(matrix->first_col)
{
    part.rows = matrix->rows;
    part.cols = matrix->cols;
}

MatrixReader::~MatrixReader()
{
    clearPart(&part);
}

static int unpackPart(Matrix& part, const FileEntry* buffer, int size)
{
    Colhead* lastCol = nullptr;
    Node* lastNode = nullptr;
    int col = -1;
    for (int i = 0; i < size; i++)
    {
        int index = buffer[i].index;
        if (index < 0)
        {
            // За заголовком должен идти хотя бы один узел этого столбца.
            if (index < -part.cols || -index - 1 <= col ||
                i + 1 == size || buffer[i + 1].index < 0)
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

    return OK;
}

int MatrixReader::nextPart()
{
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

    // Последний столбец может выйти за порог partSize. Добавляем место
    // под его строки и под заголовки всех непустых столбцов.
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

    int code = unpackPart(part, buffer.get(), size);
    if (code != OK)
    {
        return code;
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

// -------------------- Импорт текстовой матрицы --------------------

// Внутри строки разделителями служат пробелы и табуляция.
// При чтении в двоичном режиме в конце строки Windows остаётся '\r'.
static bool skipSpaces(const char*& pos, const char* end)
{
    const char* start = pos;
    while (pos < end && (*pos == ' ' || *pos == '\t' || *pos == '\r'))
    {
        ++pos;
    }
    return pos != start;
}

// Одинаковые правила для целых координат и дробных значений.
// from_chars читает число до первого чужого символа и не принимает ведущий плюс.
template <typename Number>
static bool readNumber(const char*& pos, const char* end, Number& number)
{
    if (pos < end && *pos == '+')
    {
        ++pos;
        if (pos == end || *pos == '-')
        {
            return false;
        }
    }

    auto result = std::from_chars(pos, end, number);
    pos = result.ptr;
    return result.ec == std::errc{};
}

// Одна строка задаёт столбец. Например, «3. 1 4.5 7 -2» означает,
// что в третьем столбце стоят 4.5 в первой строке и -2 в седьмой.
static int readColumn(const char* pos, const char* end, long long expected, MatrixWriter& writer)
{
    skipSpaces(pos, end);
    if (pos == end)
    {
        return OK;
    }

    int fileCol;
    if (!readNumber(pos, end, fileCol))
    {
        return INVALID_FILETYPE;
    }
    if (fileCol < 1 || fileCol > writer.matrix->cols)
    {
        return INVALID_SIZE;
    }

    // Точка после номера столбца необязательна.
    bool separated = skipSpaces(pos, end);
    if (pos < end && *pos == '.')
    {
        ++pos;
        skipSpaces(pos, end);
    }
    else if (!separated)
    {
        return INVALID_FILETYPE;
    }

    const int col = fileCol - 1;
    if (pos == end || (writer.lastCol != nullptr && col <= writer.lastCol->col))
    {
        return INVALID_FILETYPE;
    }

    // В файле координаты начинаются с единицы. Пока проверяем порядок,
    // оставляем номера строк в исходной нумерации.
    int previousRow = 0;
    while (pos < end)
    {
        int fileRow;
        double value;
        if (!readNumber(pos, end, fileRow) || !skipSpaces(pos, end) || !readNumber(pos, end, value))
        {
            return INVALID_FILETYPE;
        }
        if (pos < end && !skipSpaces(pos, end))
        {
            return INVALID_FILETYPE;
        }
        if (fileRow < 1 || fileRow > writer.matrix->rows)
        {
            return INVALID_SIZE;
        }
        if (fileRow <= previousRow || writer.matrix->nonZeroCount >= expected ||
            !fitsFloat(value) || static_cast<float>(value) == 0.0f)
        {
            return INVALID_FILETYPE;
        }

        int code = writer.append(fileRow - 1, col, static_cast<float>(value));
        if (code != OK)
        {
            return code;
        }
        previousRow = fileRow;
    }
    return OK;
}

// Читаем по 1 МиБ, чтобы не обращаться к файлу за каждым числом.
// Незавершённую строку переносим в начало буфера и дописываем следующий блок.
static int readColumns(std::ifstream& file, long long expected, MatrixWriter& writer)
{
    constexpr std::size_t blockSize = 1024 * 1024;
    std::string buffer;
    while (!file.eof())
    {
        const std::size_t previousSize = buffer.size();
        buffer.resize(previousSize + blockSize);
        file.read(buffer.data() + previousSize, blockSize);
        if (file.bad() || (file.fail() && !file.eof()))
        {
            return IMPORT_ERROR;
        }
        buffer.resize(previousSize + file.gcount());

        std::size_t start = 0;
        std::size_t end = buffer.find('\n', previousSize);
        while (end != std::string::npos)
        {
            int code = readColumn(buffer.data() + start, buffer.data() + end, expected, writer);
            if (code != OK)
            {
                return code;
            }
            start = end + 1;
            end = buffer.find('\n', start);
        }
        buffer.erase(0, start);
    }

    // Последняя строка может не заканчиваться переводом строки.
    return readColumn(buffer.data(), buffer.data() + buffer.size(), expected, writer);
}

int loadMatrixDirect(
    int rows,
    int cols,
    long long expected,
    std::ifstream& file,
    Matrix*& result
)
{
    if (result != nullptr || expected < 0 || expected > cellCount(rows, cols))
    {
        return INVALID_ARGUMENT;
    }

    MatrixWriter writer;
    int code = writer.start(rows, cols, expected);
    if (code != OK)
    {
        return code;
    }

    try
    {
        code = readColumns(file, expected, writer);
    }
    catch (const std::bad_alloc&)
    {
        return MEMORY_ERROR;
    }
    if (code != OK)
    {
        return code;
    }
    if (writer.matrix->nonZeroCount != expected)
    {
        return INVALID_FILETYPE;
    }
    return writer.finish(result);
}

// -------------------- Экспорт текстовой матрицы --------------------

// Сначала собираем несколько пар «строка значение» в буфере, затем
// записываем их за один вызов. В файле всегда используем десятичную точку.
static int writeColumn(std::ofstream& file, const Matrix& data, const Colhead* column)
{
    char buffer[64 * 1024];
    constexpr int pairReserve = 64;  // запас под номер строки, значение и два пробела
    char* const end = buffer + sizeof(buffer);
    file << column->col + 1;

    const Node* node = getFirstNode(data, column);
    while (node != nullptr)
    {
        char* pos = buffer;
        while (node != nullptr && end - pos >= pairReserve)
        {
            if (!std::isfinite(node->value) || node->value == 0.0f)
            {
                return EXPORT_ERROR;
            }

            *pos++ = ' ';
            auto row = std::to_chars(pos, end, node->row + 1);
            if (row.ec != std::errc{})
            {
                return EXPORT_ERROR;
            }

            pos = row.ptr;
            *pos++ = ' ';
            auto value = std::to_chars(
                pos, end, static_cast<double>(node->value),
                std::chars_format::general, std::numeric_limits<double>::max_digits10
            );
            if (value.ec != std::errc{})
            {
                return EXPORT_ERROR;
            }
            pos = value.ptr;
            node = getNextNode(data, node);
        }

        file.write(buffer, pos - buffer);
        if (!file)
        {
            return EXPORT_ERROR;
        }
    }
    file << '\n';
    return file ? OK : EXPORT_ERROR;
}

int saveMatrixToFile(const Matrix* matrix, const char* path)
{
    if (matrix == nullptr)
    {
        return INVALID_MATRIX;
    }
    if (path == nullptr || path[0] == '\0')
    {
        std::cout << "Не указан путь к файлу." << std::endl;
        return EXPORT_ERROR;
    }

    std::ofstream file(std::filesystem::u8path(path));
    if (!file.is_open())
    {
        std::cout << "Не удалось открыть файл " << path << std::endl;
        return EXPORT_ERROR;
    }

    std::cout << "Началось сохранение матрицы." << std::endl;
    file.imbue(std::locale::classic());
    file << matrix->rows << " " << matrix->cols << " " << matrix->nonZeroCount << "\n";

    MatrixReader reader(matrix);
    int code = reader.nextPart();
    while (code == OK && reader.column != nullptr)
    {
        code = writeColumn(file, *reader.data, reader.column);
        if (code != OK)
        {
            std::cout << "Ошибка записи столбца." << std::endl;
            return code;
        }
        reader.column = reader.column->next;
        code = reader.nextPart();
    }

    file.close();
    if (!file)
    {
        std::cout << "Ошибка при закрытии файла." << std::endl;
        return EXPORT_ERROR;
    }
    return code;
}
