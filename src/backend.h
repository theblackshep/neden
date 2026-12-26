#pragma once

#include "rows.h"
#include "scanner.h"

#include <QObject>
#include <QThread>
#include <QVariantMap>

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(int scanned READ scanned NOTIFY scanningChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int mode READ mode WRITE setMode NOTIFY changed)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY changed)
    Q_PROPERTY(QString folder READ folder NOTIFY changed)
    // The line above the list: which packages it shows, or where it is.
    Q_PROPERTY(QString heading READ heading NOTIFY changed)
    // The package whose files are listed, or empty.
    Q_PROPERTY(QString package READ package NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(int denied READ denied NOTIFY changed)
    Q_PROPERTY(QObject *rows READ rows CONSTANT)
    Q_PROPERTY(int current READ current WRITE setCurrent NOTIFY currentChanged)
    Q_PROPERTY(QVariantMap detail READ detail NOTIFY currentChanged)

public:
    enum Mode { Packages, Leftovers, Files };

    explicit Backend(const QString &root = "/", QObject *parent = nullptr) : QObject(parent), m_root(root) {}
    ~Backend() override;

    bool scanning() const { return m_worker; }
    int scanned() const { return m_scanned; }
    bool ready() const { return m_scan && m_scan->db.missing.isEmpty(); }
    QString error() const;
    int mode() const { return m_mode; }
    void setMode(int mode);
    QString query() const { return m_query; }
    void setQuery(const QString &query);
    QString folder() const;
    QString heading() const;
    QString package() const;
    QString summary() const;
    int denied() const { return m_scan ? m_scan->denied : 0; }
    Rows *rows() { return &m_rows; }
    int current() const { return m_current; }
    void setCurrent(int current);
    QVariantMap detail() const { return m_detail; }

    // Reads the packages and every file again, on a worker thread.
    Q_INVOKABLE void rescan();
    // Lists every package, or again only those that may be left behind.
    Q_INVOKABLE void toggleAll();
    // Lists the selected package's files, or goes into the selected folder,
    // from the leftovers or a search too.
    Q_INVOKABLE void enter();
    Q_INVOKABLE void up();
    Q_INVOKABLE bool copyCommand();
    Q_INVOKABLE void showInFileManager();
    // Moves a leftover of the user's own to the trash. Returns what went
    // wrong, or nothing. It takes the path the user agreed to, since a scan
    // that ends meanwhile may select something else.
    Q_INVOKABLE QString moveToTrash(const QString &path);
    // Builds every text again, in the language picked now.
    Q_INVOKABLE void retranslate();

signals:
    void scanningChanged();
    void changed();
    void currentChanged();

private:
    // Whether the rows are packages rather than files.
    bool listsPackages() const { return m_mode == Packages && m_package < 0; }
    void fill(int select = -1);
    void describe();
    void describePackage(int package);
    void describeNode(int node);
    QString groupName(Group group) const;
    QString label(const Reason &reason) const;
    QString explanation(int node) const;
    bool isRemovable(int node) const;
    QString removeCommand(int node) const;
    int nodeAt(const QString &path) const;

    QString m_root;
    QThread *m_worker = nullptr;
    std::atomic_bool m_cancelled = false;
    int m_scanned = 0;
    std::shared_ptr<const Scan> m_scan;
    int m_mode = Packages;
    QString m_query;
    bool m_all = false;
    int m_package = -1;
    QString m_packageQuery; // the search to come back to from its files
    int m_folder = 0;
    Rows m_rows;
    int m_current = -1;
    QVariantMap m_detail;
};
