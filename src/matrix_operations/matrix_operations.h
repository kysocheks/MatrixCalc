#pragma once

#include "../main_control(1)/matrix.h"

// result должен быть nullptr. При ошибке исходные матрицы и result не меняются.
int addMatrices(const Matrix* A, const Matrix* B, Matrix*& result);

int subtractMatrices(const Matrix* A, const Matrix* B, Matrix*& result);

int multiplyMatrices(const Matrix* A, const Matrix* B, Matrix*& result);
