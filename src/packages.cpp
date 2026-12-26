#include "packages.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QQueue>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace {

QByteArray contents(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// "glibc>=2.40" and "make: for the generator" both name a package first.
QString bareName(const QString &dependency) {
    static const QRegularExpression end("[<>=:\\s]");
    return dependency.section(end, 0, 0);
}

QHash<QString, QStringList> sections(const QByteArray &text) {
    QHash<QString, QStringList> found;
    QString key;
    for (const QByteArray &line : text.split('\n')) {
        if (line.size() > 2 && line.startsWith('%') && line.endsWith('%'))
            key = QString::fromLatin1(line.mid(1, line.size() - 2));
        else if (!line.isEmpty())
            found[key] << QString::fromUtf8(line);
    }
    return found;
}

// The system itself, which an installer names explicitly and nothing depends
// on. It must never look like something to clean up.
bool isSystem(const QString &name) {
    static const QRegularExpression system("^(base|omarchy(-.+)?|linux(-.+)?|(amd|intel)-ucode)$");
    return system.match(name).hasMatch();
}

} // namespace

QString PackageDb::simplified(QString name) {
    name = name.toLower();
    static const QRegularExpression edition("-(bin|git|fresh|still|stable|desktop|cli)$");
    name.remove(edition);
    return name;
}

QDateTime PackageDb::lastChange(const QString &root) {
    return QFileInfo(root + "/var/lib/pacman/local").lastModified();
}

PackageDb PackageDb::load(const QString &root) {
    PackageDb db;
    db.changed = lastChange(root);
    const QDir local(root + "/var/lib/pacman/local");
    for (const QString &folder : local.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto desc = sections(contents(local.filePath(folder + "/desc")));
        Package package;
        package.name = desc.value("NAME").value(0);
        if (package.name.isEmpty())
            continue;
        package.version = desc.value("VERSION").value(0);
        package.description = desc.value("DESC").value(0);
        package.size = desc.value("SIZE").value(0).toLongLong();
        package.installed = desc.value("INSTALLDATE").value(0).toLongLong();
        package.onPurpose = desc.value("REASON").value(0) != "1";
        for (const QString &name : desc.value("DEPENDS"))
            package.depends << bareName(name);
        for (const QString &name : desc.value("OPTDEPENDS"))
            package.optional << bareName(name);
        for (const QString &name : desc.value("PROVIDES"))
            package.provides << bareName(name);

        const int index = db.packages.size();
        db.byName.insert(package.name, index);
        bool files = false;
        for (QByteArray line : contents(local.filePath(folder + "/files")).split('\n')) {
            if (line.startsWith('%')) {
                files = line == "%FILES%";
                continue;
            }
            if (!files || line.isEmpty())
                continue;
            if (line.endsWith('/')) {
                line.chop(1);
            } else if (line.startsWith("usr/bin/")) {
                const QString command = simplified(QString::fromUtf8(line.mid(8)));
                if (!db.programs.contains(command))
                    db.programs.insert(command, index);
            } else if (line.startsWith("usr/share/applications/") && line.endsWith(".desktop")) {
                // org.gnome.Papers.desktop keeps its folders as "papers", or
                // under its whole name.
                const QString id = QString::fromUtf8(line.mid(23, line.size() - 31));
                for (const QString &name : {simplified(id), simplified(id.section('.', -1))})
                    if (!db.programs.contains(name))
                        db.programs.insert(name, index);
            }
            Owner &owner = db.owners[line];
            if (owner.count++ == 0)
                owner.package = index;
        }
        db.packages << package;
    }
    if (db.packages.isEmpty()) {
        db.missing = local.path();
        return db;
    }
    for (int i = 0; i < db.packages.size(); ++i)
        for (const QString &name : db.packages[i].provides)
            if (!db.programs.contains(simplified(name)))
                db.programs.insert(simplified(name), i);
    // A package's own name beats a command another one happens to ship.
    for (int i = 0; i < db.packages.size(); ++i)
        db.programs.insert(simplified(db.packages[i].name), i);

    static const QRegularExpression removal("^\\[([^\\]]+)\\] \\[ALPM\\] removed (\\S+)");
    for (const QByteArray &line : contents(root + "/var/log/pacman.log").split('\n')) {
        if (!line.contains("] removed "))
            continue;
        const auto match = removal.match(QString::fromUtf8(line));
        if (!match.hasMatch() || db.byName.contains(match.captured(2)))
            continue;
        db.removed.insert(match.captured(2), QDateTime::fromString(match.captured(1), "yyyy-MM-ddTHH:mm:sst"));
        db.removedPrograms.insert(simplified(match.captured(2)), match.captured(2));
    }

    QSet<QString> omarchy;
    const QDir lists(root + "/usr/share/omarchy/install");
    for (const QString &list : lists.entryList({"*.packages"}, QDir::Files))
        for (const QByteArray &line : contents(lists.filePath(list)).split('\n'))
            if (const QString name = QString::fromUtf8(line).section('#', 0, 0).trimmed(); !name.isEmpty())
                omarchy << name;
    db.sortIntoGroups(omarchy);
    return db;
}

void PackageDb::sortIntoGroups(const QSet<QString> &omarchy) {
    QHash<QString, QVector<int>> providers;
    for (int i = 0; i < packages.size(); ++i) {
        providers[packages[i].name] << i;
        for (const QString &name : packages[i].provides)
            if (name != packages[i].name)
                providers[name] << i;
    }
    for (int i = 0; i < packages.size(); ++i) {
        for (const QString &name : packages[i].depends)
            for (int needed : providers.value(name))
                if (needed != i && !packages[needed].requiredBy.contains(i))
                    packages[needed].requiredBy << i;
        for (const QString &name : packages[i].optional)
            for (int used : providers.value(name))
                if (used != i && !packages[used].optionalFor.contains(i))
                    packages[used].optionalFor << i;
    }

    // Walk from everything installed on purpose, along dependencies first and
    // then along optional ones. Unlike `pacman -Qdt`, this also finds the
    // leftovers that only other leftovers need, and ones that need each other.
    QVector<bool> reached(packages.size(), false);
    auto walk = [&](QQueue<int> queue, bool optional, Group group) {
        while (!queue.isEmpty()) {
            const int at = queue.dequeue();
            QStringList next = packages[at].depends;
            if (optional)
                next += packages[at].optional;
            for (const QString &name : next) {
                for (int i : providers.value(name)) {
                    if (reached[i])
                        continue;
                    reached[i] = true;
                    packages[i].group = group;
                    packages[i].broughtBy = at;
                    queue.enqueue(i);
                }
            }
        }
    };
    QQueue<int> all;
    for (int i = 0; i < packages.size(); ++i) {
        Package &package = packages[i];
        if (!package.onPurpose)
            continue;
        reached[i] = true;
        package.group = omarchy.contains(package.name) || isSystem(package.name) ? Group::Omarchy
                        : package.requiredBy.isEmpty()                            ? Group::Chosen
                                                                                  : Group::Needed;
        all.enqueue(i);
    }
    walk(all, false, Group::Needed);
    all.clear();
    for (int i = 0; i < packages.size(); ++i)
        if (reached[i])
            all.enqueue(i);
    walk(all, true, Group::Optional);
    for (int i = 0; i < packages.size(); ++i)
        if (!reached[i])
            packages[i].group = Group::Unneeded;
}

QStringList PackageDb::chain(int package) const {
    QStringList names;
    for (; package >= 0; package = packages[package].broughtBy)
        names.prepend(packages[package].name);
    return names;
}

QString PackageDb::removeCommand(int package) const {
    if (packages[package].group == Group::Needed || packages[package].group == Group::Omarchy)
        return {};
    // pacman refuses to remove a package another one needs, so those that
    // need it go too. They are leftovers themselves, or it would be needed.
    QVector<int> together{package};
    for (int i = 0; i < together.size(); ++i)
        for (int other : packages[together[i]].requiredBy)
            if (!together.contains(other))
                together << other;
    QStringList names;
    for (int i : together)
        names << packages[i].name;
    return "sudo pacman -Rns " + names.join(' ');
}
