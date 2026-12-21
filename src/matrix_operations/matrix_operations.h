#pragma once

#include "../main_control(1)/matrix.h"

// Все операции сохраняют исходные матрицы. Перед вызовом result должен
// быть равен nullptr. При ошибке частичный результат освобождается.

// Для сложения и вычитания размеры обеих матриц должны совпадать.
int addMatrices(const Matrix* A, const Matrix* B, Matrix*& result);
int subtractMatrices(const Matrix* A, const Matrix* B, Matrix*& result);

// Для произведения число столбцов A должно совпадать с числом строк B.
// При умножении и обращении confirm разрешает запись результата от 20 ГБ.
int multiplyMatrices(const Matrix* A, const Matrix* B, Matrix*& result,
                     ConfirmLargeResult confirm = nullptr);

// Обратная матрица существует только для невырожденной квадратной матрицы.
int invertMatrix(const Matrix* A, Matrix*& result, ConfirmLargeResult confirm = nullptr);

// Доступность следующего вычисления зависит от заполненности матрицы.
bool canContinue(const Matrix* matrix);
