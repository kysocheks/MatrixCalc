#pragma once

#include "../main_control(1)/matrix.h"

// result должен быть nullptr. При ошибке исходные матрицы и result не меняются.
int addMatrices(const Matrix* A, const Matrix* B, Matrix*& result);

int subtractMatrices(const Matrix* A, const Matrix* B, Matrix*& result);

// Последний параметр оставлен для старого вызова из Qt и сейчас не используется.
int multiplyMatrices(const Matrix* A, const Matrix* B, Matrix*& result,
                     ConfirmLargeResult confirm = nullptr);

int invertMatrix(const Matrix* A, Matrix*& result, ConfirmLargeResult confirm = nullptr);

bool canContinue(const Matrix* matrix);
