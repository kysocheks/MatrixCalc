#include "matrix_operations.h"
#include "../main_control(1)/error_codes.h"
#include "../memory_control(4)/memory_control.h"

#include "../main_control(1)/progress.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <cmath>
#include <new>
#include <limits>

using Clock = std::chrono::steady_clock;
static const int operationSeconds = 300;

bool canContinue(const Matrix* matrix)
{
    return matrix != nullptr &&
        matrix->nonZeroCount <= static_cast<long long>(matrix->rows) * matrix->cols / 10;
}

static int appendResult(Matrix* matrix, int row, int col, double value, Colhead*& lastCol, Node*& lastNode)
{
    if (!std::isfinite(value) || std::fabs(value) > std::numeric_limits<float>::max())
    {
        return NUMERIC_ERROR;
    }

    float number = static_cast<float>(value);
    if (number == 0.0f)
    {
        return OK;
    }
    return appendElement(matrix, row, col, number, lastCol, lastNode);
}

static int completeOperation(Matrix* temp, Matrix*& result, int code,
                             Clock::time_point deadline = Clock::time_point::max())
{
    if (code == OK && Clock::now() >= deadline)
    {
        code = TIME_LIMIT;
    }
    if (code == OK)
    {
        code = finishStorage(temp);
        if (code == OK && Clock::now() >= deadline)
        {
            code = TIME_LIMIT;
        }
    }
    if (code != OK)
    {
        deleteMatrix(temp);
        return code;
    }
    temp->confirm = nullptr;
    temp->checkResultSize = false;
    result = temp;
    return OK;
}

static int combineMatrices(const Matrix* A, const Matrix* B, Matrix*& result, int sign)
{
    if (A == nullptr || B == nullptr)
    {
        return INVALID_MATRIX;
    }
    if (A->rows != B->rows || A->cols != B->cols)
    {
        return SIZE_MISMATCH;
    }
    if (result != nullptr)
    {
        return INVALID_ARGUMENT;
    }
    if (!canContinue(A) || !canContinue(B))
    {
        return TOO_DENSE;
    }
    Matrix* temp = nullptr;
    int code = createMatrix(A->rows, A->cols, temp);
    if (code != OK)
    {
        return code;
    }

    Colhead* lastCol = nullptr;
    Node* lastNode = nullptr;
    MatrixReader readerA(A);
    MatrixReader readerB(B);

    long long processed = 0;
    long long total = A->nonZeroCount + B->nonZeroCount;
    long long nextProgress = 1000000;
    const char* operation = "[Сложение]";
    if (sign < 0)
    {
        operation = "[Вычитание]";
    }

    long long maxCount = static_cast<long long>(A->rows) * A->cols;
    if (total < maxCount)
    {
        maxCount = total;
    }
    code = prepareStorage(temp, maxCount, A->file != nullptr || B->file != nullptr);

    while (code == OK)
    {
        code = readerA.nextPart();
        if (code == OK)
        {
            code = readerB.nextPart();
        }
        const Colhead* colA = readerA.column;
        const Colhead* colB = readerB.column;
        if (code != OK || (colA == nullptr && colB == nullptr))
        {
            break;
        }
        int currentCol;
        Node* nodeA = nullptr;
        Node* nodeB = nullptr;
        if (colB == nullptr || (colA != nullptr && colA->col < colB->col))
        {
            currentCol = colA->col;
        }
        else
        {
            currentCol = colB->col;
        }

        if (colA != nullptr && colA->col == currentCol)
        {
            nodeA = getFirstNode(*readerA.data, colA);
            readerA.column = colA->next;
        }
        if (colB != nullptr && colB->col == currentCol)
        {
            nodeB = getFirstNode(*readerB.data, colB);
            readerB.column = colB->next;
        }

        while ((nodeA != nullptr || nodeB != nullptr) && code == OK)
        {
            int row;
            double value;
            if (nodeB == nullptr || (nodeA != nullptr && nodeA->row < nodeB->row))
            {
                row = nodeA->row;
                value = nodeA->value;
                nodeA = getNextNode(*readerA.data, nodeA);
            }
            else if (nodeA == nullptr || nodeB->row < nodeA->row)
            {
                row = nodeB->row;
                value = sign * static_cast<double>(nodeB->value);
                nodeB = getNextNode(*readerB.data, nodeB);
            }
            else
            {
                row = nodeA->row;
                value = nodeA->value + sign * static_cast<double>(nodeB->value);
                nodeA = getNextNode(*readerA.data, nodeA);
                nodeB = getNextNode(*readerB.data, nodeB);
                processed++;
            }

            processed++;
            code = appendResult(temp, row, currentCol, value, lastCol, lastNode);
        }

        if (code == OK && total >= 1000000 && (processed >= nextProgress || processed == total))
        {
            printProgress(operation, processed, total);
            nextProgress = processed + 1000000;
        }
    }

    return completeOperation(temp, result, code);
}

int addMatrices(const Matrix* A, const Matrix* B, Matrix*& result)
{
    return combineMatrices(A, B, result, 1);
}

int subtractMatrices(const Matrix* A, const Matrix* B, Matrix*& result)
{
    return combineMatrices(A, B, result, -1);
}

static const int inverseLimit = 10000;
static const int blockSize = 64;
static const int inverseWidth = 128;

// Верхняя оценка числа узлов нужна для выбора между ОЗУ и файлом.
static int estimateProduct(const Matrix* A, const Matrix* B, long long& products, Clock::time_point deadline)
{
    std::unique_ptr<int[]> counts(new (std::nothrow) int[A->cols]());
    if (!counts)
    {
        return MEMORY_ERROR;
    }

    MatrixReader left(A);
    while (true)
    {
        if (Clock::now() >= deadline)
        {
            return TIME_LIMIT;
        }
        int code = left.nextPart();
        if (code != OK)
        {
            return code;
        }
        const Colhead* col = left.column;
        if (col == nullptr)
        {
            break;
        }
        Node* node = getFirstNode(*left.data, col);
        while (node != nullptr)
        {
            if (col->col < 0 || col->col >= A->cols || node->row < 0 || node->row >= A->rows)
            {
                return INVALID_ARGUMENT;
            }
            counts[col->col]++;
            node = getNextNode(*left.data, node);
        }
        left.column = col->next;
    }

    MatrixReader right(B);
    products = 0;
    while (true)
    {
        if (Clock::now() >= deadline)
        {
            return TIME_LIMIT;
        }
        int code = right.nextPart();
        if (code != OK || right.column == nullptr)
        {
            return code;
        }

        while (right.column != nullptr)
        {
            if (Clock::now() >= deadline)
            {
                return TIME_LIMIT;
            }
            // Каждый B[k,j] использует весь столбец k из A.
            Node* node = getFirstNode(*right.data, right.column);
            while (node != nullptr)
            {
                if (node->row < 0 || node->row >= B->rows)
                {
                    return INVALID_ARGUMENT;
                }
                products += counts[node->row];
                node = getNextNode(*right.data, node);
            }
            right.column = right.column->next;
        }
    }
}

struct ProductColumn
{
    int col;
    int first;
    int last;
    Node* current;
    double* sums;
};

static void accumulateColumn(const Matrix& left, const Colhead* col, double factor, ProductColumn& out)
{
    Node* node = getFirstNode(left, col);
    while (node != nullptr)
    {
        int row = node->row;
        out.first = std::min(out.first, row);
        out.last = std::max(out.last, row);
        out.sums[row] += factor * node->value;
        node = getNextNode(left, node);
    }
}

static int multiplyGroup(const Matrix* A, const Matrix& B, ProductColumn* group, int count,
                         const Colhead** index, Clock::time_point deadline)
{
    MatrixReader left(A);
    while (true)
    {
        if (Clock::now() >= deadline)
        {
            return TIME_LIMIT;
        }
        int code = left.nextPart();
        if (code != OK || left.column == nullptr)
        {
            return code;
        }

        int end = A->cols - 1;
        if (A->file != nullptr)
        {
            while (left.column != nullptr)
            {
                end = left.column->col;
                index[end] = left.column;
                left.column = left.column->next;
            }
        }

        // В следующей порции A продолжаем с той же строки каждого столбца B.
        for (int j = 0; j < count; j++)
        {
            ProductColumn& out = group[j];
            Node* node = out.current;
            while (node != nullptr && node->row <= end)
            {
                if (Clock::now() >= deadline)
                {
                    return TIME_LIMIT;
                }
                const Colhead* col = index[node->row];
                if (col != nullptr)
                {
                    accumulateColumn(*left.data, col, node->value, out);
                }
                node = getNextNode(B, node);
            }
            out.current = node;
        }

        if (A->file == nullptr)
        {
            return OK;
        }
        for (Colhead* col = left.part.first_col; col != nullptr; col = col->next)
        {
            index[col->col] = nullptr;
        }
    }
}

static int buildProduct(const Matrix* A, const Matrix* B, Matrix* temp, int width,
                        Clock::time_point deadline)
{
    std::unique_ptr<const Colhead*[]> index(new (std::nothrow) const Colhead*[A->cols]());
    std::unique_ptr<ProductColumn[]> group(new (std::nothrow) ProductColumn[width]);
    std::unique_ptr<double[]> sums(new (std::nothrow) double[width * A->rows]());
    if (!index || !group || !sums)
    {
        return MEMORY_ERROR;
    }

    for (Colhead* col = A->first_col; col != nullptr; col = col->next)
    {
        index[col->col] = col;
    }

    MatrixReader right(B);
    Colhead* lastCol = nullptr;
    Node* lastNode = nullptr;
    while (true)
    {
        if (Clock::now() >= deadline)
        {
            return TIME_LIMIT;
        }
        int code = right.nextPart();
        if (code != OK || right.column == nullptr)
        {
            return code;
        }

        int count = 0;
        while (count < width && right.column != nullptr)
        {
            ProductColumn& out = group[count];
            out.col = right.column->col;
            out.first = A->rows;
            out.last = -1;
            out.current = getFirstNode(*right.data, right.column);
            out.sums = sums.get() + count * A->rows;
            right.column = right.column->next;
            count++;
        }

        code = multiplyGroup(A, *right.data, group.get(), count, index.get(), deadline);
        if (code != OK)
        {
            return code;
        }

        for (int j = 0; j < count; j++)
        {
            ProductColumn& out = group[j];
            if (Clock::now() >= deadline)
            {
                return TIME_LIMIT;
            }
            for (int row = out.first; row <= out.last; row++)
            {
                code = appendResult(temp, row, out.col, out.sums[row], lastCol, lastNode);
                if (code != OK)
                {
                    return code;
                }
                out.sums[row] = 0;
            }
        }
    }
}

int multiplyMatrices(const Matrix* A, const Matrix* B, Matrix*& result,
                     ConfirmLargeResult confirm)
{
    if (A == nullptr || B == nullptr)
    {
        return INVALID_MATRIX;
    }
    if (A->rows < 1 || A->rows > 100000 || A->cols < 1 || A->cols > 100000 ||
        B->rows < 1 || B->rows > 100000 || B->cols < 1 || B->cols > 100000)
    {
        return INVALID_SIZE;
    }
    if (A->cols != B->rows)
    {
        return SIZE_MISMATCH;
    }
    if (result != nullptr)
    {
        return INVALID_ARGUMENT;
    }
    if (!canContinue(A) || !canContinue(B))
    {
        return TOO_DENSE;
    }

    Clock::time_point deadline = Clock::now() + std::chrono::seconds(operationSeconds);
    Matrix* temp = nullptr;
    int code = createMatrix(A->rows, B->cols, temp);
    if (code != OK)
    {
        return code;
    }
    if (A->nonZeroCount == 0 || B->nonZeroCount == 0)
    {
        return completeOperation(temp, result, OK, deadline);
    }

    int width = 1;
    long long columnBytes = A->rows * sizeof(double);
    long long budget = std::min(256LL * 1024 * 1024, workspaceBytes() / 2);
    if (budget < columnBytes)
    {
        deleteMatrix(temp);
        return RESOURCES_ERROR;
    }
    if (A->file != nullptr)
    {
        width = std::min(B->cols, static_cast<int>(budget / columnBytes));
    }

    long long products = 0;
    code = estimateProduct(A, B, products, deadline);
    if (code == OK && products > 0)
    {
        long long cells = static_cast<long long>(A->rows) * B->cols;
        code = prepareStorage(temp, std::min(cells, products), false, width * columnBytes);
        if (code == OK)
        {
            temp->checkResultSize = true;
            temp->confirm = confirm;
            code = buildProduct(A, B, temp, width, deadline);
        }
    }
    return completeOperation(temp, result, code, deadline);
}

// При n ненулевых элементах обратимая матрица имеет ровно один узел в каждой строке и столбце.
static int invertSingleEntries(const Matrix* A, Matrix*& result, Clock::time_point deadline)
{
    int n = A->rows;
    std::unique_ptr<int[]> columns(new (std::nothrow) int[n]());
    std::unique_ptr<double[]> values(new (std::nothrow) double[n]());
    if (!columns || !values)
    {
        return MEMORY_ERROR;
    }

    MatrixReader reader(A);
    for (int j = 0; j < n; j++)
    {
        if (Clock::now() >= deadline)
        {
            return TIME_LIMIT;
        }
        int code = reader.nextPart();
        if (code != OK)
        {
            return code;
        }
        if (reader.column == nullptr || reader.column->col != j)
        {
            return DEGENERATE_MATRIX;
        }
        Node* node = getFirstNode(*reader.data, reader.column);
        if (node == nullptr || node->next != INVALID_NODE || values[node->row] != 0)
        {
            return DEGENERATE_MATRIX;
        }
        columns[node->row] = j;
        values[node->row] = 1.0 / node->value;
        reader.column = reader.column->next;
    }

    Matrix* temp = nullptr;
    int code = createMatrix(n, n, temp);
    if (code == OK)
    {
        code = prepareStorage(temp, n);
    }
    Colhead* lastCol = nullptr;
    Node* lastNode = nullptr;
    for (int j = 0; j < n && code == OK; j++)
    {
        if (Clock::now() >= deadline)
        {
            code = TIME_LIMIT;
            break;
        }
        code = appendResult(temp, columns[j], j, values[j], lastCol, lastNode);
    }
    return completeOperation(temp, result, code, deadline);
}

static int readForLU(const Matrix* A, double* lu, double& scale, Clock::time_point deadline)
{
    MatrixReader reader(A);
    while (true)
    {
        if (Clock::now() >= deadline)
        {
            return TIME_LIMIT;
        }
        int code = reader.nextPart();
        if (code != OK || reader.column == nullptr)
        {
            return code;
        }

        Node* node = getFirstNode(*reader.data, reader.column);
        while (node != nullptr)
        {
            double value = node->value;
            lu[node->row * A->cols + reader.column->col] = value;
            scale = std::max(scale, std::fabs(value));
            node = getNextNode(*reader.data, node);
        }
        reader.column = reader.column->next;
    }
}

// Вычитаем вклад уже рассчитанных строк в текущую строку.
static void updateRow(double* row, const double* factors, const double* source,
                      int stride, int count, int width)
{
    for (int k = 0; k < count; k++)
    {
        double factor = factors[k];
        if (factor != 0)
        {
            const double* other = source + k * stride;
            for (int j = 0; j < width; j++)
            {
                row[j] -= factor * other[j];
            }
        }
    }
}

static int decomposeLU(double* lu, int* order, int n, double scale, Clock::time_point deadline)
{
    for (int i = 0; i < n; i++)
    {
        order[i] = i;
    }

    double tolerance = scale * n * std::numeric_limits<double>::epsilon();
    for (int start = 0; start < n; start += blockSize)
    {
        int end = std::min(start + blockSize, n);
        // Сначала разбираем только текущую группу столбцов.
        for (int k = start; k < end; k++)
        {
            if (Clock::now() >= deadline)
            {
                return TIME_LIMIT;
            }
            int pivot = k;
            for (int i = k + 1; i < n; i++)
            {
                if (std::fabs(lu[i * n + k]) > std::fabs(lu[pivot * n + k]))
                {
                    pivot = i;
                }
            }

            double value = lu[pivot * n + k];
            if (value == 0)
            {
                return DEGENERATE_MATRIX;
            }
            if (!std::isfinite(value) || std::fabs(value) <= tolerance)
            {
                return NUMERIC_ERROR;
            }
            if (pivot != k)
            {
                for (int j = 0; j < n; j++)
                {
                    std::swap(lu[k * n + j], lu[pivot * n + j]);
                }
                std::swap(order[k], order[pivot]);
            }

            for (int i = k + 1; i < n; i++)
            {
                double* row = lu + i * n;
                row[k] /= value;
                if (row[k] == 0)
                {
                    continue;
                }
                for (int j = k + 1; j < end; j++)
                {
                    row[j] -= row[k] * lu[k * n + j];
                }
            }
        }

        // Обновляем оставшуюся часть матрицы небольшими участками.
        for (int col = end; col < n; col += inverseWidth)
        {
            int width = std::min(inverseWidth, n - col);
            for (int i = start; i < n; i++)
            {
                if (i % 256 == 0 && Clock::now() >= deadline)
                {
                    return TIME_LIMIT;
                }
                int count = std::min(i, end) - start;
                updateRow(lu + i * n + col, lu + i * n + start,
                          lu + start * n + col, n, count, width);
            }
        }
    }
    return OK;
}

static int inverseColumns(const double* lu, const int* order, Matrix* temp, Clock::time_point deadline)
{
    int n = temp->rows;
    std::unique_ptr<double[]> x(new (std::nothrow) double[n * inverseWidth]);
    if (!x)
    {
        return MEMORY_ERROR;
    }

    Colhead* lastCol = nullptr;
    Node* lastNode = nullptr;
    for (int col = 0; col < n; col += inverseWidth)
    {
        int width = std::min(inverseWidth, n - col);
        std::fill_n(x.get(), n * width, 0.0);
        for (int i = 0; i < n; i++)
        {
            int j = order[i] - col;
            if (j >= 0 && j < width)
            {
                x[i * width + j] = 1;
            }
        }

        // Прямой ход для нескольких столбцов единичной матрицы.
        for (int start = 0; start < n; start += blockSize)
        {
            int end = std::min(start + blockSize, n);
            for (int i = start + 1; i < n; i++)
            {
                if (i % 256 == 0 && Clock::now() >= deadline)
                {
                    return TIME_LIMIT;
                }
                int count = std::min(i, end) - start;
                updateRow(x.get() + i * width, lu + i * n + start,
                          x.get() + start * width, width, count, width);
            }
        }

        // Обратный ход. Внутри группы начинаем с последней строки.
        for (int end = n; end > 0; end -= blockSize)
        {
            int start = std::max(0, end - blockSize);
            for (int i = end - 1; i >= 0; i--)
            {
                if (i % 256 == 0 && Clock::now() >= deadline)
                {
                    return TIME_LIMIT;
                }
                double* row = x.get() + i * width;
                int first = std::max(start, i + 1);
                if (first < end)
                {
                    updateRow(row, lu + i * n + first, x.get() + first * width,
                              width, end - first, width);
                }
                if (i >= start)
                {
                    for (int j = 0; j < width; j++)
                    {
                        row[j] /= lu[i * n + i];
                    }
                }
            }
        }

        for (int j = 0; j < width; j++)
        {
            if (Clock::now() >= deadline)
            {
                return TIME_LIMIT;
            }
            for (int i = 0; i < n; i++)
            {
                int code = appendResult(temp, i, col + j, x[i * width + j], lastCol, lastNode);
                if (code != OK)
                {
                    return code;
                }
            }
        }
    }
    return OK;
}

int invertMatrix(const Matrix* A, Matrix*& result, ConfirmLargeResult confirm)
{
    if (A == nullptr)
    {
        return INVALID_MATRIX;
    }
    if (result != nullptr)
    {
        return INVALID_ARGUMENT;
    }
    if (A->rows != A->cols)
    {
        return NOT_SQUARE;
    }
    if (!canContinue(A))
    {
        return TOO_DENSE;
    }

    Clock::time_point deadline = Clock::now() + std::chrono::seconds(operationSeconds);
    int n = A->rows;
    if (n < 1 || n > 100000)
    {
        return INVALID_SIZE;
    }
    if (A->nonZeroCount == n)
    {
        return invertSingleEntries(A, result, deadline);
    }
    if (A->nonZeroCount < n)
    {
        return DEGENERATE_MATRIX;
    }
    long long cells = static_cast<long long>(n) * n;
    long long columnBytes = static_cast<long long>(n) * inverseWidth * sizeof(double);
    long long bytes = cells * sizeof(double) + n * sizeof(int) + columnBytes;
    if (n > inverseLimit || bytes > workspaceBytes())
    {
        return RESOURCES_ERROR;
    }

    std::unique_ptr<double[]> lu(new (std::nothrow) double[cells]());
    std::unique_ptr<int[]> order(new (std::nothrow) int[n]);
    if (!lu || !order)
    {
        return MEMORY_ERROR;
    }

    double scale = 0;
    int code = readForLU(A, lu.get(), scale, deadline);
    if (code == OK)
    {
        code = decomposeLU(lu.get(), order.get(), n, scale, deadline);
    }
    if (code != OK)
    {
        return code;
    }

    Matrix* temp = nullptr;
    code = createMatrix(n, n, temp);
    if (code == OK)
    {
        temp->checkResultSize = true;
        temp->confirm = confirm;
        code = prepareStorage(temp, cells, false, columnBytes);
    }
    if (code == OK)
    {
        code = inverseColumns(lu.get(), order.get(), temp, deadline);
    }
    return completeOperation(temp, result, code, deadline);
}
