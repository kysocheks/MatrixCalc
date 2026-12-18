#include "../src/main_control(1)/error_codes.h"
#include "../src/main_control(1)/matrix_controller.h"
#include "../src/matrix_operations/matrix_operations.h"
#include "../src/memory_control(4)/memory_control.h"

#include <chrono>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <random>
#include <vector>

static_assert(sizeof(Node) == 12);

// Проверки должны выполняться и в Release.
#define CHECK(expr) do { if (!(expr)) { \
    std::cerr << "Line " << __LINE__ << " failed: " #expr << '\n'; \
    std::exit(EXIT_FAILURE); \
} } while (false)

static Matrix* timedSum(const Matrix* a, const Matrix* b)
{
    Matrix* result = nullptr;
    const auto start = std::chrono::steady_clock::now();
    int code = addMatrices(a, b, result);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    CHECK(code == OK && result != nullptr && result != a && result != b);
    CHECK(result->rows == a->rows && result->cols == a->cols);
    std::cerr << "addMatrices " << std::chrono::duration<double, std::milli>(elapsed).count()
              << " ms, nnz = " << result->nonZeroCount << '\n';
    return result;
}

static void testEdgeCases()
{
    Matrix* a = nullptr;
    Matrix* b = nullptr;
    Matrix* result = nullptr;
    CHECK(createMatrix(10, 12, a) == OK);
    CHECK(createMatrix(10, 12, b) == OK);
    CHECK(addMatrices(a, b, result) == OK);
    CHECK(result->first_col == nullptr && result->nonZeroCount == 0);
    deleteMatrix(result);

    CHECK(insertElement(a, 1, 2, 3) == OK);
    CHECK(insertElement(b, 1, 2, -3) == OK);
    CHECK(addMatrices(a, b, result) == OK);
    CHECK(result->first_col == nullptr && result->nonZeroCount == 0);
    deleteMatrix(result);

    // Весь столбец 2 исчезает, а в столбце 5 обнуляется только первая строка.
    CHECK(insertElement(a, 0, 0, 1.5) == OK);
    CHECK(insertElement(a, 0, 5, 2) == OK);
    CHECK(insertElement(b, 0, 5, -2) == OK);
    CHECK(insertElement(b, 9, 5, -4) == OK);
    CHECK(insertElement(b, 3, 11, 6) == OK);
    CHECK(addMatrices(a, b, result) == OK);
    CHECK(result->rows == 10 && result->cols == 12 && result->nonZeroCount == 3);
    const Colhead* col = result->first_col;
    for (Entry expected : {Entry{0, 0, 1.5}, Entry{9, 5, -4}, Entry{3, 11, 6}})
    {
        CHECK(col && col->col == expected.col);
        const Node* first = getFirstNode(*result, col);
        CHECK(first && first->row == expected.row && first->value == expected.value);
        CHECK(first->next == INVALID_NODE);
        col = col->next;
    }
    CHECK(col == nullptr);
    deleteMatrix(result);

    // Переполнение после уже записанных столбцов не должно оставить частичный результат.
    CHECK(insertElement(a, 9, 11, std::numeric_limits<float>::max()) == OK);
    CHECK(addMatrices(a, a, result) == NUMERIC_ERROR && result == nullptr);
    CHECK(addMatrices(nullptr, b, result) == INVALID_MATRIX && result == nullptr);
    Matrix* occupied = a;
    CHECK(addMatrices(a, b, occupied) == INVALID_ARGUMENT && occupied == a);
    deleteMatrix(b);
    CHECK(createMatrix(10, 11, b) == OK);
    CHECK(addMatrices(a, b, result) == SIZE_MISMATCH && result == nullptr);
    deleteMatrix(a);
    deleteMatrix(b);
}

static void testOperations()
{
    Matrix* a = nullptr;
    Matrix* b = nullptr;
    Matrix* result = nullptr;
    CHECK(createMatrix(4, 4, a) == OK);
    CHECK(createMatrix(4, 4, b) == OK);
    CHECK(insertElement(a, 0, 1, 2) == OK);
    CHECK(insertElement(a, 3, 1, 5) == OK);
    CHECK(insertElement(a, 1, 1, 3) == OK);
    CHECK(insertElement(a, 1, 1, 9) == DUPLICATE_ELEMENT);
    CHECK(insertElement(b, 1, 1, 3) == OK);
    CHECK(insertElement(b, 1, 2, -2) == OK);

    CHECK(subtractMatrices(a, b, result) == OK);
    CHECK(result->nonZeroCount == 3);
    const Colhead* col = result->first_col;
    CHECK(col && col->col == 1);
    const Node* node = getFirstNode(*result, col);
    CHECK(node && node->row == 0 && node->value == 2);
    node = getNextNode(*result, node);
    CHECK(node && node->row == 3 && node->value == 5);
    col = col->next;
    CHECK(col && col->col == 2);
    node = getFirstNode(*result, col);
    CHECK(node && node->row == 1 && node->value == 2);
    deleteMatrix(result);

    CHECK(multiplyMatrices(a, b, result) == OK);
    CHECK(result->nonZeroCount == 6);
    col = result->first_col;
    for (int factor : {3, -2})
    {
        node = getFirstNode(*result, col);
        CHECK(node && node->row == 0 && node->value == 2 * factor);
        node = getNextNode(*result, node);
        CHECK(node && node->row == 1 && node->value == 3 * factor);
        node = getNextNode(*result, node);
        CHECK(node && node->row == 3 && node->value == 5 * factor);
        col = col->next;
    }
    deleteMatrix(result);
    deleteMatrix(a);
    deleteMatrix(b);
}

static void testDifferentMatrices()
{
    constexpr int size = 1000;
    Matrix* a = nullptr;
    Matrix* b = nullptr;
    CHECK(createMatrix(size, size, a) == OK);
    CHECK(createMatrix(size, size, b) == OK);
    std::vector<float> expected(size * size);
    std::mt19937 rng(42);
    // По 100 000 элементов. Обратный порядок ускоряет подготовку через insertElement.
    for (int col = size - 1; col >= 0; --col)
    {
        for (int base = size - 10; base >= 0; base -= 10)
        {
            int rowA = base + static_cast<int>(rng() % 10);
            int rowB = base + static_cast<int>(rng() % 10);
            float valueB = 2.0f;
            if (col % 2 == 0)
            {
                valueB = -1.5f;
            }
            CHECK(insertElement(a, rowA, col, 1.5f) == OK);
            CHECK(insertElement(b, rowB, col, valueB) == OK);
            expected[col * size + rowA] += 1.5f;
            expected[col * size + rowB] += valueB;
        }
    }
    Matrix* result = timedSum(a, b);
    deleteMatrix(a);
    deleteMatrix(b);

    long long count = 0;
    const Colhead* column = result->first_col;
    for (int col = 0; col < size; ++col)
    {
        CHECK(column && column->col == col);
        const Node* node = getFirstNode(*result, column);
        for (int row = 0; row < size; ++row)
        {
            float value = expected[col * size + row];
            if (value != 0.0f)
            {
                CHECK(node && node->row == row && node->value == value);
                node = getNextNode(*result, node);
                ++count;
            }
        }
        CHECK(node == nullptr);
        column = column->next;
    }
    CHECK(column == nullptr && count == result->nonZeroCount);
    deleteMatrix(result);
}

static void testFile(const char* path)
{
    MatrixController controller;
    Matrix* a = nullptr;
    CHECK(controller.loadMatrixFromFile(path, a) == OK);
    Matrix* result = timedSum(a, a);
    CHECK(result->nonZeroCount == a->nonZeroCount);
    const Colhead* col = result->first_col;
    for (const Colhead* src = a->first_col; src; src = src->next)
    {
        CHECK(col && col != src && col->col == src->col);
        const Node* node = getFirstNode(*result, col);
        for (const Node* item = getFirstNode(*a, src); item; item = getNextNode(*a, item))
        {
            CHECK(node && node != item && node->row == item->row && node->value == 2 * item->value);
            node = getNextNode(*result, node);
        }
        CHECK(node == nullptr);
        col = col->next;
    }
    CHECK(col == nullptr);
    deleteMatrix(a);
    deleteMatrix(result);
}

static void testFileStorage()
{
    MatrixController controller;
    Matrix* a = nullptr;
    Matrix* b = nullptr;
    Matrix* sum = nullptr;
    Matrix* diff = nullptr;
    Matrix* empty = nullptr;

    setMatrixMemoryLimit(0);
    Entry entries[] = {{2, 1, -4}, {0, 0, 2}, {1, 1, 3}};
    CHECK(controller.buildMatrix(10, 10, 3, entries, 3, a) == OK);
    CHECK(a->file && a->first_col == nullptr);
    CHECK(addMatrices(a, a, sum) == OK);
    CHECK(sum->file && sum->nonZeroCount == 3);
    CHECK(subtractMatrices(sum, a, diff) == OK);
    CHECK(diff->file && diff->nonZeroCount == 3);
    {
        MatrixReader reader(diff);
        CHECK(reader.nextPart() == OK);
        const Colhead* col = reader.column;
        CHECK(col && col->col == 0 && col->next && col->next->col == 1);
        const Node* node = getFirstNode(*reader.data, col);
        CHECK(node && node->row == 0 && node->value == 2);
        node = getFirstNode(*reader.data, col->next);
        CHECK(node && node->row == 1 && node->value == 3);
        node = getNextNode(*reader.data, node);
        CHECK(node && node->row == 2 && node->value == -4);
    }
    CHECK(subtractMatrices(diff, a, empty) == OK);
    CHECK(empty->nonZeroCount == 0);
    deleteMatrix(empty);
    deleteMatrix(sum);
    deleteMatrix(diff);
    CHECK(multiplyMatrices(a, a, empty) == RESOURCES_ERROR && !empty);
    CHECK(controller.generateMatrix(100000, 100000, 600000, b) == OK);
    CHECK(b->file && b->savedCount == 600000);
    CHECK(subtractMatrices(b, b, empty) == OK && empty->nonZeroCount == 0);
    deleteMatrix(empty);
    deleteMatrix(b);
    deleteMatrix(a);
    setMatrixMemoryLimit(defaultMatrixLimit);
    CHECK(controller.buildMatrix(10, 10, 3, entries, 3, a) == OK);
    CHECK(a->file == nullptr);
    setMatrixMemoryLimit(sizeof(NodeBlock));
    CHECK(addMatrices(a, a, sum) == OK);
    CHECK(sum->file && sum->nonZeroCount == 3);
    CHECK(subtractMatrices(sum, a, diff) == OK);
    CHECK(subtractMatrices(diff, a, empty) == OK && !empty->nonZeroCount);
    deleteMatrix(empty);
    deleteMatrix(diff);
    deleteMatrix(sum);
    deleteMatrix(a);
    setMatrixMemoryLimit(defaultMatrixLimit);
}

int main(int argc, char** argv)
{
    testEdgeCases();
    testOperations();
    testDifferentMatrices();
    testFileStorage();
    if (argc == 2)
    {
        testFile(argv[1]);
    }
    std::cerr << "OK\n";
}
