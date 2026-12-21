#pragma once

#include "main_control(1)/matrix.h"
#include <QString>
#include <functional>
#include <memory>

class QWidget;

using MatrixPtr = std::shared_ptr<const Matrix>;
using MatrixJob = std::function<int(Matrix*&)>;

QString matrix_directory();
QString error_text(int code);
int run_task(QWidget* parent, const QString& title, std::function<int()> task);
MatrixPtr run_matrix_job(QWidget* parent, const QString& title, MatrixJob job);
void export_matrix(QWidget* parent, MatrixPtr matrix);
bool confirm_large_result(long long bytes);
