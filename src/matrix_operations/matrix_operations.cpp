#include "matrix_operations.h"
#include "../main_control(1)/error_codes.h"
#include "../main_control(1)/progress.h"
#include "../memory_control(4)/memory_control.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <memory>
#include <new>

// -------------------- Общие правила вычислений --------------------

using Clock = std::chrono::steady_clock;
constexpr auto operationTime = std::chrono::seconds(300);

bool canContinue(const Matrix* matrix)
{
    return matrix != nullptr && matrix->nonZeroCount <= inputLimit(matrix->rows, matrix->cols);
}

// Суммируем в double и округляем только при записи. Если слагаемые
// взаимно уничтожились, узел для нуля создавать не нужно.
static int appendResult(MatrixWriter& writer, int row, int col, double value)
{
    if (!fitsFloat(value))
    {
        return NUMERIC_ERROR;
    }

    const float number = static_cast<float>(value);
    if (number == 0.0f)
    {
        return OK;
    }
    return writer.append(row, col, number);
}

// Умножение и обращение ограничены по времени. В него входит и запись
// последней порции на диск, поэтому проверяем срок до и после записи.
static int finishOperation(MatrixWriter& writer, Matrix*& result, Clock::time_point deadline)
{
    if (Clock::now() >= deadline)
    {
        return TIME_LIMIT;
    }
    Matrix* ready = nullptr;
    int code = writer.finish(ready);
    if (code != OK)
    {
        return code;
    }
    if (Clock::now() >= deadline)
    {
        deleteMatrix(ready);
        return TIME_LIMIT;
    }
    result = ready;
    return OK;
}

// -------------------- Сложение и вычитание --------------------

// Если в матрице пропущен столбец col, все его значения равны нулю.
// Следующий непустой столбец оставляем до его очереди.
static const Node* takeColumn(MatrixReader& reader, int col)
{
    if (reader.column == nullptr || reader.column->col != col)
    {
        return nullptr;
    }
    const Node* first = getFirstNode(*reader.data, reader.column);
    reader.column = reader.column->next;
    return first;
}

// Сливаем два отсортированных списка строк за один проход.
// Знак второго слагаемого определяет операцию A + B или A - B.
static int combineColumn(MatrixReader& left, MatrixReader& right, int col, int sign,
                         MatrixWriter& writer, long long& processed)
{
    const Node* nodeA = takeColumn(left, col);
    const Node* nodeB = takeColumn(right, col);
    while (nodeA != nullptr || nodeB != nullptr)
    {
        int row;
        double value;
        if (nodeB == nullptr || (nodeA != nullptr && nodeA->row < nodeB->row))
        {
            // В этой строке заполнена только ячейка A.
            row = nodeA->row;
            value = nodeA->value;
            nodeA = getNextNode(*left.data, nodeA);
            ++processed;
        }
        else if (nodeA == nullptr || nodeB->row < nodeA->row)
        {
            // При вычитании одиночный элемент B меняет знак.
            row = nodeB->row;
            value = sign * static_cast<double>(nodeB->value);
            nodeB = getNextNode(*right.data, nodeB);
            ++processed;
        }
        else
        {
            // Координаты совпали. Оба узла обработаны, даже если сумма равна нулю.
            row = nodeA->row;
            value = nodeA->value + sign * static_cast<double>(nodeB->value);
            nodeA = getNextNode(*left.data, nodeA);
            nodeB = getNextNode(*right.data, nodeB);
            processed += 2;
        }

        int code = appendResult(writer, row, col, value);
        if (code != OK)
        {
            return code;
        }
    }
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

    // В худшем случае все ненулевые ячейки A и B находятся на разных местах.
    const long long total = A->nonZeroCount + B->nonZeroCount;
    const bool useFile = A->file != nullptr || B->file != nullptr;
    MatrixWriter writer;
    int code = writer.start(A->rows, A->cols, total, useFile);
    if (code != OK)
    {
        return code;
    }

    MatrixReader left(A);
    MatrixReader right(B);
    long long processed = 0;
    long long nextProgress = progressStep;
    const char* operation = sign > 0 ? "[Сложение]" : "[Вычитание]";

    while (code == OK)
    {
        code = left.nextPart();
        if (code == OK)
        {
            code = right.nextPart();
        }
        if (code != OK || (left.column == nullptr && right.column == nullptr))
        {
            break;
        }

        // Первым обрабатываем меньший номер столбца. При совпадении берём оба.
        int col;
        if (right.column == nullptr || (left.column != nullptr && left.column->col < right.column->col))
        {
            col = left.column->col;
        }
        else
        {
            col = right.column->col;
        }
        code = combineColumn(left, right, col, sign, writer, processed);
        if (code == OK && total >= progressStep && (processed >= nextProgress || processed == total))
        {
            printProgress(operation, processed, total);
            nextProgress = processed + progressStep;
        }
    }

    if (code != OK)
    {
        return code;
    }
    return writer.finish(result);
}

int addMatrices(const Matrix* A, const Matrix* B, Matrix*& result)
{
    return combineMatrices(A, B, result, 1);
}

int subtractMatrices(const Matrix* A, const Matrix* B, Matrix*& result)
{
    return combineMatrices(A, B, result, -1);
}

// -------------------- Умножение --------------------

// Каждый ненулевой B[k,j] умножается на все элементы столбца k матрицы A.
// Число таких произведений даёт верхнюю оценку числа узлов результата.
static int estimateProduct(const Matrix* A, const Matrix* B, long long& products,
                           Clock::time_point deadline)
{
    std::unique_ptr<int[]> counts(new (std::nothrow) int[A->cols]());
    if (!counts)
    {
        return MEMORY_ERROR;
    }

    MatrixReader left(A);
    int code = left.nextPart();
    while (code == OK && left.column != nullptr)
    {
        if (Clock::now() >= deadline)
        {
            return TIME_LIMIT;
        }
        const int col = left.column->col;
        if (col < 0 || col >= A->cols)
        {
            return INVALID_ARGUMENT;
        }
        const Node* node = getFirstNode(*left.data, left.column);
        while (node != nullptr)
        {
            if (node->row < 0 || node->row >= A->rows)
            {
                return INVALID_ARGUMENT;
            }
            ++counts[col];
            node = getNextNode(*left.data, node);
        }
        left.column = left.column->next;
        code = left.nextPart();
    }
    if (code != OK)
    {
        return code;
    }

    products = 0;
    MatrixReader right(B);
    code = right.nextPart();
    while (code == OK && right.column != nullptr)
    {
        if (Clock::now() >= deadline)
        {
            return TIME_LIMIT;
        }
        const Node* node = getFirstNode(*right.data, right.column);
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
        code = right.nextPart();
    }
    return code;
}

struct ProductColumn
{
    int col;              // номер столбца B и результата
    int first;            // первая затронутая строка
    int last;             // последняя затронутая строка
    const Node* current;  // следующий множитель из B
    double* sums;         // накопленные значения по строкам
};

// Для B[k,j] прибавляем к j-му столбцу результата столбец A с номером k,
// умноженный на B[k,j]. Нулевые строки A не требуют вычислений.
static void accumulateColumn(const Matrix& left, const Colhead* col, double factor, ProductColumn& out)
{
    const Node* node = getFirstNode(left, col);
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

        // В памяти доступен весь индекс A. Для файла заполняем его
        // только для столбцов, которые попали в текущую порцию.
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

        // Если нужный столбец A ещё не прочитан, запоминаем первый
        // необработанный узел B и вернёмся к нему со следующей порцией A.
        for (int j = 0; j < count; j++)
        {
            ProductColumn& out = group[j];
            const Node* node = out.current;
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
        // При следующем чтении старые столбцы будут освобождены.
        for (Colhead* col = left.part.first_col; col != nullptr; col = col->next)
        {
            index[col->col] = nullptr;
        }
    }
}

// Обнуляем только использованную часть буфера. В следующей группе
// эти же ячейки будут накапливать значения других столбцов.
static int writeGroup(MatrixWriter& writer, ProductColumn* group, int count, Clock::time_point deadline)
{
    for (int j = 0; j < count; ++j)
    {
        if (Clock::now() >= deadline)
        {
            return TIME_LIMIT;
        }
        ProductColumn& out = group[j];
        for (int row = out.first; row <= out.last; ++row)
        {
            int code = appendResult(writer, row, out.col, out.sums[row]);
            if (code != OK)
            {
                return code;
            }
            out.sums[row] = 0;
        }
    }
    return OK;
}

static int buildProduct(const Matrix* A, const Matrix* B, MatrixWriter& writer, int width,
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

        // Группа не выходит за границу загруженной порции B. До конца
        // расчёта все ссылки на её узлы должны оставаться действительными.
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
        if (code == OK)
        {
            code = writeGroup(writer, group.get(), count, deadline);
        }
        if (code != OK)
        {
            return code;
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
    if (!validSize(A->rows, A->cols) || !validSize(B->rows, B->cols))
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

    const auto deadline = Clock::now() + operationTime;
    if (A->nonZeroCount == 0 || B->nonZeroCount == 0)
    {
        return createMatrix(A->rows, B->cols, result);
    }

    // Если A на диске, считаем несколько столбцов за один проход по файлу.
    // На суммы отводим не больше половины доступной памяти и не более 256 МиБ.
    const long long columnBytes = A->rows * sizeof(double);
    const long long budget = std::min(256LL * 1024 * 1024, workspaceBytes() / 2);
    if (budget < columnBytes)
    {
        return RESOURCES_ERROR;
    }
    int width = 1;
    if (A->file != nullptr)
    {
        width = std::min(B->cols, static_cast<int>(budget / columnBytes));
    }

    long long products = 0;
    int code = estimateProduct(A, B, products, deadline);
    if (code != OK)
    {
        return code;
    }
    if (Clock::now() >= deadline)
    {
        return TIME_LIMIT;
    }
    if (products == 0)
    {
        return createMatrix(A->rows, B->cols, result);
    }

    MatrixWriter writer;
    const long long cells = cellCount(A->rows, B->cols);
    code = writer.start(A->rows, B->cols, std::min(cells, products), false, width * columnBytes);
    if (code != OK)
    {
        return code;
    }
    writer.matrix->checkResultSize = true;
    writer.matrix->confirm = confirm;

    code = buildProduct(A, B, writer, width, deadline);
    if (code != OK)
    {
        return code;
    }
    return finishOperation(writer, result, deadline);
}

// -------------------- Обратная матрица --------------------

constexpr int inverseLimit = 10000;  // максимальный порядок для плотного разложения
constexpr int blockSize = 64;        // число столбцов, разбираемых за один шаг
constexpr int inverseWidth = 128;    // число одновременно решаемых систем

// Если у квадратной матрицы порядка n всего n ненулевых элементов,
// для обратимости в каждой строке и каждом столбце нужен ровно один узел.
// Тогда для A[i,j] = a достаточно записать в обратную матрицу [j,i] = 1/a.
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
        // Повторная строка означает, что другая строка останется пустой.
        if (node == nullptr || node->next != INVALID_NODE || values[node->row] != 0)
        {
            return DEGENERATE_MATRIX;
        }
        columns[node->row] = j;
        values[node->row] = 1.0 / node->value;
        reader.column = reader.column->next;
    }

    MatrixWriter writer;
    int code = writer.start(n, n, n);
    if (code != OK)
    {
        return code;
    }
    for (int j = 0; j < n; ++j)
    {
        if (Clock::now() >= deadline)
        {
            return TIME_LIMIT;
        }
        code = appendResult(writer, columns[j], j, values[j]);
        if (code != OK)
        {
            return code;
        }
    }
    return finishOperation(writer, result, deadline);
}

// В общем случае разложение может заполнить исходные нули. Переносим
// элементы в сплошной массив и находим наибольший модуль для оценки погрешности.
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

// Вычитаем из строки линейную комбинацию ранее рассчитанных строк.
// stride — расстояние между началами соседних строк в исходном массиве.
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

// Для устойчивости выбираем наибольший по модулю элемент в оставшейся
// части столбца. Перестановку строк запоминаем для правой части системы.
static int choosePivot(double* lu, int* order, int n, int k, double tolerance)
{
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
    return OK;
}

// Строим разложение P·A = L·U. Под диагональю храним множители L,
// на диагонали и выше — U. Единицы на диагонали L хранить не нужно.
static int decomposeLU(double* lu, int* order, int n, double scale, Clock::time_point deadline)
{
    for (int i = 0; i < n; i++)
    {
        order[i] = i;
    }

    // Порог зависит от масштаба исходных чисел. Деление на слишком малый
    // ведущий элемент усилило бы ошибки округления.
    const double tolerance = scale * n * std::numeric_limits<double>::epsilon();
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
            int code = choosePivot(lu, order, n, k, tolerance);
            if (code != OK)
            {
                return code;
            }

            // Обнуляем элементы под диагональю. Их места займут множители L.
            for (int i = k + 1; i < n; i++)
            {
                double* row = lu + i * n;
                row[k] /= lu[k * n + k];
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

// Прямой ход решает L·Y = P, обратный — U·X = Y.
// Обрабатываем сразу несколько правых частей, чтобы повторно использовать строки LU.
static int solveColumns(const double* lu, double* x, int n, int width, Clock::time_point deadline)
{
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
            updateRow(x + i * width, lu + i * n + start,
                      x + start * width, width, count, width);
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
            double* row = x + i * width;
            int first = std::max(start, i + 1);
            if (first < end)
            {
                updateRow(row, lu + i * n + first, x + first * width,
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
    return OK;
}

static int inverseColumns(const double* lu, const int* order, MatrixWriter& writer,
                          Clock::time_point deadline)
{
    const int n = writer.matrix->rows;
    std::unique_ptr<double[]> x(new (std::nothrow) double[n * inverseWidth]);
    if (!x)
    {
        return MEMORY_ERROR;
    }

    for (int col = 0; col < n; col += inverseWidth)
    {
        int width = std::min(inverseWidth, n - col);
        // Берём очередные столбцы единичной матрицы с учётом перестановок P.
        std::fill_n(x.get(), n * width, 0.0);
        for (int i = 0; i < n; i++)
        {
            int j = order[i] - col;
            if (j >= 0 && j < width)
            {
                x[i * width + j] = 1;
            }
        }

        int code = solveColumns(lu, x.get(), n, width, deadline);
        if (code != OK)
        {
            return code;
        }

        for (int j = 0; j < width; j++)
        {
            if (Clock::now() >= deadline)
            {
                return TIME_LIMIT;
            }
            for (int i = 0; i < n; i++)
            {
                code = appendResult(writer, i, col + j, x[i * width + j]);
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

    const auto deadline = Clock::now() + operationTime;
    int n = A->rows;
    if (!validSize(n, n))
    {
        return INVALID_SIZE;
    }
    // Меньше n узлов означает хотя бы одну пустую строку. Ровно n узлов
    // позволяют проверить обратимость без выделения массива n × n.
    if (A->nonZeroCount == n)
    {
        return invertSingleEntries(A, result, deadline);
    }
    if (A->nonZeroCount < n)
    {
        return DEGENERATE_MATRIX;
    }

    // До выделения памяти учитываем разложение, перестановки и рабочие столбцы.
    const long long cells = cellCount(n, n);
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

    MatrixWriter writer;
    code = writer.start(n, n, cells, false, columnBytes);
    if (code != OK)
    {
        return code;
    }
    writer.matrix->checkResultSize = true;
    writer.matrix->confirm = confirm;

    code = inverseColumns(lu.get(), order.get(), writer, deadline);
    if (code != OK)
    {
        return code;
    }
    return finishOperation(writer, result, deadline);
}
