#pragma once

#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

// Why a package is still installed.
enum class Group {
    Unneeded, // came as a dependency, and nothing needs it any more
    Optional, // came as a dependency, and only optional features use it
    Chosen,   // installed on purpose, not part of Omarchy, needed by nothing
    Omarchy,  // on one of Omarchy's own package lists
    Needed,   // something installed on purpose depends on it
};

struct Package {
    QString name, version, description;
    QStringList depends, optional, provides;
    qint64 size = 0;
    qint64 installed = 0;
    bool onPurpose = true;
    Group group = Group::Needed;
    // The package that brings this one in, on the shortest way from one that
    // was installed on purpose; -1 at the start of that way.
    int broughtBy = -1;
    QVector<int> requiredBy, optionalFor;
};

// What pacman knows, read straight from its database and log. Nothing here
// runs pacman or needs root, and nothing is ever written.
struct PackageDb {
    struct Owner {
        int package = -1;
        int count = 0;
    };

    QVector<Package> packages;
    QHash<QString, int> byName;
    // Every path a package installed, relative to the root, without a slash at
    // either end.
    QHash<QByteArray, Owner> owners;
    // Names a program's folders may go by (package, command, .desktop file),
    // simplified, to its package.
    QHash<QString, int> programs;
    // Packages that were removed and are not installed now, to when.
    QHash<QString, QDateTime> removed;
    QHash<QString, QString> removedPrograms;
    // Where the database should have been, when there is none.
    QString missing;

    // When a package was last installed or removed, as of reading them.
    QDateTime changed;
    static QDateTime lastChange(const QString &root);

    static PackageDb load(const QString &root);
    static QString simplified(QString name);

    // The packages from one installed on purpose down to this one.
    QStringList chain(int package) const;
    // The command that removes a package, with the leftovers that need it.
    QString removeCommand(int package) const;

private:
    void sortIntoGroups(const QSet<QString> &omarchy);
};
