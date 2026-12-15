// Сборка из корня проекта в Developer PowerShell для VS (x64)
// cl /std:c++20 /utf-8 /EHsc /O2 tests/add_matrices.cpp (Get-ChildItem src/*/*.cpp).FullName /Fe:add_test.exe
// .\add_test.exe                    проверка A + B
// .\add_test.exe files/export_10k.txt   дополнительно замер A + A из файла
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

    Colhead* lastColA = nullptr;
    Node* lastNodeA = nullptr;
    Colhead* lastColB = nullptr;
    Node* lastNodeB = nullptr;
    CHECK(insertElement(a, 1, 2, 3, lastColA, lastNodeA) == OK);
    CHECK(insertElement(b, 1, 2, -3, lastColB, lastNodeB) == OK);
    CHECK(addMatrices(a, b, result) == OK);
    CHECK(result->first_col == nullptr && result->nonZeroCount == 0);
    deleteMatrix(result);

    // Весь столбец 2 исчезает, а в столбце 5 обнуляется только первая строка.
    CHECK(insertElement(a, 0, 0, 1.5, lastColA, lastNodeA) == OK);
    CHECK(insertElement(a, 0, 5, 2, lastColA, lastNodeA) == OK);
    CHECK(insertElement(b, 0, 5, -2, lastColB, lastNodeB) == OK);
    CHECK(insertElement(b, 9, 5, -4, lastColB, lastNodeB) == OK);
    CHECK(insertElement(b, 3, 11, 6, lastColB, lastNodeB) == OK);
    CHECK(addMatrices(a, b, result) == OK);
    CHECK(result->rows == 10 && result->cols == 12 && result->nonZeroCount == 3);
    const Colhead* col = result->first_col;
    for (Entry expected : {Entry{0, 0, 1.5}, Entry{9, 5, -4}, Entry{3, 11, 6}})
    {
        CHECK(col && col->col == expected.col && col->first_el);
        CHECK(col->first_el->row == expected.row && col->first_el->value == expected.value);
        CHECK(col->first_el->next == nullptr);
        col = col->next;
    }
    CHECK(col == nullptr);
    deleteMatrix(result);

    // Переполнение после уже записанных столбцов не должно оставить частичный результат.
    CHECK(insertElement(a, 9, 11, std::numeric_limits<float>::max(), lastColA, lastNodeA) == OK);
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

static void testDifferentMatrices()
{
    constexpr int size = 1000;
    Matrix* a = nullptr;
    Matrix* b = nullptr;
    CHECK(createMatrix(size, size, a) == OK);
    CHECK(createMatrix(size, size, b) == OK);
    Colhead* lastColA = nullptr;
    Node* lastNodeA = nullptr;
    Colhead* lastColB = nullptr;
    Node* lastNodeB = nullptr;
    std::vector<float> expected(size * size);
    std::mt19937 rng(42);
    // По 100 000 элементов. Обратный порядок ускоряет подготовку через insertElement.
    for (int col = size - 1; col >= 0; --col)
    {
        for (int base = size - 10; base >= 0; base -= 10)
        {
            int rowA = base + static_cast<int>(rng() % 10);
            int rowB = base + static_cast<int>(rng() % 10);
            float valueB = col % 2 == 0 ? -1.5f : 2.0f;
            CHECK(insertElement(a, rowA, col, 1.5f, lastColA, lastNodeA) == OK);
            CHECK(insertElement(b, rowB, col, valueB, lastColB, lastNodeB) == OK);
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
        CHECK(column && column->col == col && column->first_el);
        const Node* node = column->first_el;
        for (int row = 0; row < size; ++row)
        {
            float value = expected[col * size + row];
            if (value != 0.0f)
            {
                CHECK(node && node->row == row && node->value == value);
                node = node->next;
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
        const Node* node = col->first_el;
        for (const Node* item = src->first_el; item; item = item->next)
        {
            CHECK(node && node != item && node->row == item->row && node->value == 2 * item->value);
            node = node->next;
        }
        CHECK(node == nullptr);
        col = col->next;
    }
    CHECK(col == nullptr);
    deleteMatrix(a);
    deleteMatrix(result);
}

int main(int argc, char** argv)
{
    testEdgeCases();
    testDifferentMatrices();
    if (argc == 2)
    {
        testFile(argv[1]);
    }
    std::cerr << "OK\n";
}
