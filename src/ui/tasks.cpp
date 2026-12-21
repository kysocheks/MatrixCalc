#include "tasks.h"
#include "theme.h"
#include "main_control(1)/error_codes.h"
#include "memory_control(4)/memory_control.h"

#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QLabel>
#include <QProgressBar>
#include <QVBoxLayout>
#include <QtConcurrentRun>

QString error_text(int code)
{
    switch (code)
    {
    case INVALID_SIZE: return "Проверьте размеры матрицы, координаты и количество элементов.";
    case DUPLICATE_ELEMENT: return "Элемент с такими координатами уже задан.";
    case SIZE_MISMATCH: return "Для сложения и вычитания размеры должны совпадать. "
                               "Для умножения число столбцов первой матрицы должно "
                               "равняться числу строк второй.";
    case NOT_SQUARE: return "Обратную матрицу можно найти только для квадратной матрицы.";
    case DEGENERATE_MATRIX: return "Матрица вырождена. Обратной матрицы нет.";
    case INVALID_FILETYPE: return "Проверьте формат файла и порядок координат. Пример есть в справке.";
    case IMPORT_ERROR: return "Не удалось прочитать файл.";
    case EXPORT_ERROR: return "Не удалось записать файл. Проверьте права доступа и свободное место.";
    case MEMORY_ERROR: return "Не хватает оперативной памяти.";
    case NUMERIC_ERROR: return "Значение выходит за допустимый диапазон.";
    case INVALID_MATRIX: return "Не удалось прочитать структуру матрицы.";
    case RESOURCES_ERROR: return "Для этой операции недостаточно ресурсов.";
    case TOO_DENSE: return "В исходной матрице больше 10% ненулевых элементов.";
    case TIME_LIMIT: return "Превышено допустимое время вычисления.";
    case RESULT_TOO_LARGE: return "Размер результата превышает 20 ГБ.";
    default: return QString("Не удалось выполнить операцию (код %1).").arg(code);
    }
}

// Ядро вызывает эту функцию из рабочего потока и ждёт решения пользователя.
bool confirm_large_result(long long bytes)
{
    bool proceed = false;

    QMetaObject::invokeMethod(qApp, [&]
    {
        proceed = show_message(QApplication::activeModalWidget(), "Большой результат",
            QString("Для записи потребуется не менее %1 ГБ. Продолжить?")
                .arg(bytes / 1e9, 0, 'f', 2),
            true);
    }, Qt::BlockingQueuedConnection);
    return proceed;
}

namespace
{
// Окно ожидания закрывается после завершения расчёта.
class BusyDialog : public QDialog
{
public:
    using QDialog::QDialog;
    void reject() override {}
};
}

static int execute_task(const std::function<int()>& task)
{
    try
    {
        return task();
    }
    catch (const std::bad_alloc&)
    {
        return MEMORY_ERROR;
    }
    catch (const std::exception&)
    {
        return RESOURCES_ERROR;
    }
}

int run_task(QWidget* parent, const QString& title, std::function<int()> task)
{
    BusyDialog dialog(parent, Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
    dialog.setWindowTitle("MatrixCalc");
    dialog.setMinimumWidth(310);

    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->addWidget(new QLabel(title));

    QProgressBar* bar = new QProgressBar;
    bar->setRange(0, 0);
    layout->addWidget(bar);

    // Расчёт идёт в рабочем потоке. Пока открыто окно ожидания, Qt продолжает
    // обрабатывать события, в том числе запрос на запись большого результата.
    QFutureWatcher<int> watcher;
    QObject::connect(&watcher, &QFutureWatcher<int>::finished, &dialog, &QDialog::accept);
    watcher.setFuture(QtConcurrent::run(execute_task, task));
    dialog.exec();

    int code = watcher.result();
    if (code != OK && code != OPERATION_CANCELLED)
        show_message(parent, "MatrixCalc", error_text(code));
    return code;
}

MatrixPtr run_matrix_job(QWidget* parent, const QString& title, MatrixJob job)
{
    Matrix* result = nullptr;
    int code = run_task(parent, title, [&] { return job(result); });

    if (code != OK)
    {
        deleteMatrix(result);
        return {};
    }
    // Панель и окно просмотра могут показывать одну матрицу. Последний
    // владелец освобождает её вместе с блоками узлов и временным файлом.
    return MatrixPtr(result, [](Matrix* value) { deleteMatrix(value); });
}

QString matrix_directory()
{
    const QDir app(QCoreApplication::applicationDirPath());
    if (QDir(app.filePath("files")).exists())
        return app.filePath("files");

    // При запуске из среды разработки ищем папку files в корне проекта.
    QDir root = app;
    while (root.cdUp())
    {
        if (root.exists("CMakeLists.txt") && root.exists("src/ui/matrix_panel.cpp"))
        {
            if (root.mkpath("files"))
                return root.filePath("files");
            break;
        }
    }

    if (app.mkpath("files"))
        return app.filePath("files");

    const QDir home = QDir::home();
    if (home.mkpath("files"))
        return home.filePath("files");
    return home.absolutePath();
}

void export_matrix(QWidget* parent, MatrixPtr matrix)
{
    QFileDialog dialog(parent, "Экспорт матрицы", matrix_directory(), "Текстовые файлы (*.txt)");
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix("txt");
    dialog.selectFile("matrix.txt");

    if (dialog.exec() != QDialog::Accepted)
        return;

    auto path = dialog.selectedFiles().first().toStdString();
    run_task(parent, "Сохранение матрицы…", [&]
    {
        return saveMatrixToFile(matrix.get(), path.c_str());
    });
}
