#pragma once

#include "tasks.h"
#include "memory_control(4)/memory_control.h"
#include <QAbstractTableModel>
#include <vector>

class MatrixModel : public QAbstractTableModel
{
public:
    using QAbstractTableModel::QAbstractTableModel;

    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    QVariant data(const QModelIndex& index, int role) const override;

    void set_matrix(MatrixPtr matrix);
    int load(int index);
    bool has_next() const;
    void set_mode(QWidget* parent, bool asList, bool compressed);

    MatrixPtr source;
    int page = 0;
    int precision = 5;
    bool list = false;
    bool compact = false;

private:
    // Для соседних строк продолжаем поиск с последнего просмотренного узла.
    struct Column
    {
        const Colhead* head;
        int first;
        mutable const Node* cursor = nullptr;
        mutable int position = 0;
    };

    // С какого места в файле читать следующую часть матрицы.
    struct Bookmark
    {
        long long loaded;
        std::fpos_t position;
        int nextColumn;
    };

    int list_offset() const;
    void build_index();
    int find_column(int number) const;
    const Node* find_node(const Column& col, int row) const;

    std::unique_ptr<MatrixReader> reader;
    std::vector<Bookmark> pages;
    std::vector<Column> columns;
    std::vector<int> rows;
    int firstCol = 0;
    int lastCol = 0;
    bool indexed = false;
};
