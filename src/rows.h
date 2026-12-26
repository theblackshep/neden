#pragma once

#include <QAbstractListModel>

// The list on the left, whatever it is showing.
class Rows : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    struct Row {
        QString title, note, size;
        bool folder = false;
        bool leftover = false;
        int id = -1; // a package or a node, as the mode has it
    };
    enum Role { Title = Qt::UserRole, Note, Size, Folder, Leftover };

    using QAbstractListModel::QAbstractListModel;

    int count() const { return m_rows.size(); }
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_rows.size(); }
    QHash<int, QByteArray> roleNames() const override {
        return {{Title, "title"}, {Note, "note"}, {Size, "size"}, {Folder, "folder"}, {Leftover, "leftover"}};
    }
    QVariant data(const QModelIndex &index, int role) const override {
        if (index.row() < 0 || index.row() >= m_rows.size())
            return {};
        const Row &row = m_rows[index.row()];
        switch (role) {
        case Title: return row.title;
        case Note: return row.note;
        case Size: return row.size;
        case Folder: return row.folder;
        case Leftover: return row.leftover;
        }
        return {};
    }
    const Row *at(int index) const { return index >= 0 && index < m_rows.size() ? &m_rows[index] : nullptr; }
    int find(int id) const {
        for (int i = 0; i < m_rows.size(); ++i)
            if (m_rows[i].id == id)
                return i;
        return -1;
    }
    void replace(QVector<Row> rows) {
        beginResetModel();
        m_rows = std::move(rows);
        endResetModel();
        emit countChanged();
    }

signals:
    void countChanged();

private:
    QVector<Row> m_rows;
};
