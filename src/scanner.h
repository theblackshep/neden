#pragma once

#include "packages.h"

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

// Why a file is where it is. `who` in a Reason names the package or program.
enum class Why : quint8 {
    Package,      // who installed it
    Shared,       // a folder several packages put files in
    Standard,     // a folder every system or account has
    Runtime,      // who made it while running
    Link,         // a link to something who installed
    Settings,     // who's settings, cache or data in a home folder
    Cache,
    Data,
    Launcher,     // app launcher entries and icons
    Prepared,     // put there ahead by who, for a program that may come
    Skeleton,     // copied from /etc/skel with the account, from who
    Personal,     // the user's own
    Project,      // part of the git project who
    GitHistory,
    Downloaded,   // libraries a developer tool fetched or built
    ByHand,       // installed without pacman
    Records,      // pacman's database
    Downloads,    // pacman's package cache
    Log,
    Temporary,
    Boot,
    Setup,        // written when the system was installed or set up
    Snapshots,
    PacNew,       // a package's newer settings, waiting to be merged
    // From here on, nothing installed explains the file.
    PacSave,      // settings pacman kept from a removed or replaced package
    Unfinished,   // a download pacman never finished
    Removed,      // who was removed and left it
    NoProgram,    // named after who, which isn't installed
    Unknown,
};

struct Reason {
    Why why = Why::Unknown;
    int who = -1;
    bool leftover() const { return why >= Why::PacSave; }
};

struct Node {
    quint32 name = 0;
    quint16 nameLength = 0;
    Reason reason;
    bool folder = false;
    bool denied = false;
    int parent = -1;
    int child = -1;
    int next = -1;
    quint32 files = 0;
    qint64 size = 0;
};

struct Scan {
    QString root;
    PackageDb db;
    std::vector<Node> nodes;
    QByteArray names;
    QStringList people; // what Reason::who indexes
    int denied = 0;

    QString name(int node) const;
    QString path(int node) const;
    QString who(const Reason &reason) const { return people.value(reason.who); }
    QVector<int> children(int node) const;
    // The files a package installed, largest first.
    QVector<int> installedBy(int package) const;
    // The topmost files and folders nothing installed explains.
    QVector<int> leftovers() const;
};

// Reads the packages, then walks every file under root and explains each.
// Returns null when cancelled.
std::shared_ptr<const Scan> scanSystem(const QString &root, const std::atomic_bool &cancelled,
                                       const std::function<void(int)> &progress);
