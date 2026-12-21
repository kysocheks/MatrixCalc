#include "matrix_model.h"
#include "main_control(1)/error_codes.h"

#include <QStringList>
#include <algorithm>

// Qt 5 выделяет память для заголовка каждой строки. Длинный список делим на страницы.
static constexpr int listPageSize = 500000;

static QString display_number(float value, int precision)
{
    if (!value)
        return {};

    QString text = QString::number(value, 'f', precision);
    if (text.contains('.'))
    {
        while (text.endsWith('0'))
            text.chop(1);
        if (text.endsWith('.'))
            text.chop(1);
    }

    if (text == "-0")
        return "0";
    return text;
}

void MatrixModel::set_matrix(MatrixPtr matrix)
{
    beginResetModel();
    reader.reset();
    columns.clear();
    rows.clear();
    pages.clear();

    source = std::move(matrix);
    page = 0;
    list = false;
    compact = false;
    indexed = false;
    endResetModel();
}

int MatrixModel::load(int index)
{
    // Если вся матрица в памяти, меняется только номер страницы списка.
    if (reader && !source->file)
    {
        beginResetModel();
        page = index;
        endResetModel();
        return OK;
    }

    auto part = std::make_unique<MatrixReader>(source.get());
    if (index > 0)
    {
        // Конец предыдущей порции служит закладкой. Можно вернуться на страницу,
        // не перечитывая файл с начала.
        const Bookmark& start = pages[index - 1];
        part->position = start.position;
        part->loaded = start.loaded;
    }

    int code = part->nextPart();
    if (code != OK)
        return code;

    beginResetModel();
    page = index;
    reader = std::move(part);

    columns.clear();
    rows.clear();
    for (const Colhead* col = reader->column; col; col = col->next)
        columns.push_back({col, 0});

    firstCol = page == 0 ? 0 : pages[page - 1].nextColumn;
    lastCol = source->cols;
    if (has_next())
        lastCol = columns.back().head->col + 1;
    if (int(pages.size()) == page)
        pages.push_back({reader->loaded, reader->position, lastCol});

    indexed = false;
    if (list || compact)
        build_index();
    endResetModel();
    return OK;
}

bool MatrixModel::has_next() const
{
    if (!reader)
        return false;
    if (source->file)
        return reader->loaded < source->nonZeroCount;
    return list && (page + 1LL) * listPageSize < source->nonZeroCount;
}

int MatrixModel::list_offset() const
{
    if (source->file)
        return 0;
    return page * listPageSize;
}

void MatrixModel::set_mode(QWidget* parent, bool asList, bool compressed)
{
    if (!reader)
        return;

    bool needIndex = (asList || compressed) && !indexed;
    if (needIndex && reader->data->nonZeroCount > 1000000)
    {
        int code = run_task(parent, "Подготовка представления…", [this]
        {
            build_index();
            return OK;
        });
        if (code != OK)
            return;
    }
    else if (needIndex)
        build_index();

    beginResetModel();
    if (!asList && !source->file)
        page = 0;

    list = asList;
    compact = compressed;
    endResetModel();
}

int MatrixModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid() || !reader)
        return 0;
    if (list)
        return int(std::min<long long>(listPageSize, reader->data->nonZeroCount - list_offset()));
    if (compact)
        return int(rows.size());
    return source->rows;
}

int MatrixModel::columnCount(const QModelIndex& parent) const
{
    if (parent.isValid() || !reader)
        return 0;
    if (list)
        return 4;
    if (compact)
        return int(columns.size());
    return lastCol - firstCol;
}

QVariant MatrixModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
        return {};

    if (orientation == Qt::Vertical)
    {
        if (list)
            return section + list_offset() + 1;
        if (compact)
            return rows[section] + 1;
        return section + 1;
    }

    if (list)
    {
        static const QStringList names{"Адрес узла", "Строка", "Столбец", "Значение"};
        return names[section];
    }
    if (compact)
        return columns[section].head->col + 1;
    return section + firstCol + 1;
}

QVariant MatrixModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid())
        return {};
    if (role == Qt::TextAlignmentRole)
        return int(Qt::AlignCenter);
    if (role != Qt::DisplayRole && role != Qt::ToolTipRole)
        return {};

    int row = index.row();
    int col = index.column();
    int k = col;

    // В списке номер строки задаёт позицию узла. В компактной таблице
    // восстанавливаем исходную координату по списку непустых строк.
    if (list)
    {
        row += list_offset();
        k = find_column(row);
    }
    else if (compact)
        row = rows[row];
    else
        k = find_column(firstCol + col);

    if (k < 0)
        return {};
    if (list)
        row -= columns[k].first;

    const Node* node = find_node(columns[k], row);
    if (!node)
        return {};

    if (list)
    {
        if (col == 0)
            return QString("0x%1").arg(quintptr(node), 0, 16);
        if (col == 1)
            return node->row + 1;
        if (col == 2)
            return columns[k].head->col + 1;
    }
    return display_number(node->value, precision);
}

// В таблице ищем номер столбца, в списке узлов — начало группы строк.
int MatrixModel::find_column(int number) const
{
    int left = 0, right = int(columns.size()) - 1;
    while (left <= right)
    {
        int k = (left + right) / 2;
        int first = list ? columns[k].first : columns[k].head->col;
        if (first <= number)
            left = k + 1;
        else
            right = k - 1;
    }

    // В обычной таблице между непустыми столбцами могут быть пустые.
    if (!list && right >= 0 && columns[right].head->col != number)
        return -1;
    return right;
}

const Node* MatrixModel::find_node(const Column& col, int row) const
{
    // В таблице ищем номер строки, в списке узлов — позицию в столбце.
    const Node* node = col.cursor;
    int i = col.position;
    if (!node || (list ? i : node->row) > row)
    {
        node = getFirstNode(*reader->data, col.head);
        i = 0;
    }

    while (node && (list ? i : node->row) < row)
    {
        node = getNextNode(*reader->data, node);
        i++;
    }

    col.cursor = node;
    col.position = i;
    if (node && !list && node->row != row)
        return nullptr;
    return node;
}

// За один проход запоминаем начало каждого столбца в списке узлов
// и отмечаем строки, которые нужно оставить в компактной таблице.
void MatrixModel::build_index()
{
    rows.reserve(source->rows);
    std::vector<bool> used(source->rows);
    int count = 0;
    int n = int(columns.size());

    for (int i = 0; i < n; i++)
    {
        columns[i].first = count;
        const Node* node = getFirstNode(*reader->data, columns[i].head);
        while (node)
        {
            used[node->row] = true;
            count++;
            node = getNextNode(*reader->data, node);
        }
    }

    for (int i = 0; i < source->rows; i++)
        if (used[i])
            rows.push_back(i);
    indexed = true;
}
