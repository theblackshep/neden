#include "backend.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QUrl>

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>

namespace {

// A search through every file stops here; nobody reads further.
constexpr int mostResults = 1000;

QString bytes(qint64 size) {
    return QLocale().formattedDataSize(size, 1, QLocale::DataSizeTraditionalFormat);
}

QString day(const QDateTime &when) {
    return QLocale().toString(when.date(), QLocale::LongFormat);
}

// The path itself, not what it links to.
bool isThere(const QString &path) {
    struct stat info;
    return lstat(QFile::encodeName(path).constData(), &info) == 0;
}

// The folders that hold a package's files, those with the most in them first.
// /usr/share/app and /usr/lib/app say more than /usr/share and /usr/lib do.
QString places(const Scan &scan, const QVector<int> &files) {
    QHash<QString, qint64> sizes;
    for (int file : files) {
        QStringList parts = scan.path(file).split('/', Qt::SkipEmptyParts);
        parts.removeLast();
        const bool deep = parts.value(0) == "usr" && (parts.value(1) == "share" || parts.value(1) == "lib");
        sizes['/' + parts.mid(0, deep ? 3 : 2).join('/')] += scan.nodes[file].size;
    }
    QStringList folders = sizes.keys();
    std::sort(folders.begin(), folders.end(), [&](const QString &a, const QString &b) {
        return sizes[a] != sizes[b] ? sizes[a] > sizes[b] : a < b;
    });
    return folders.mid(0, 6).join('\n');
}

} // namespace

Backend::~Backend() {
    m_cancelled = true;
    if (m_worker) {
        m_worker->wait();
        delete m_worker;
    }
}

QString Backend::error() const {
    return m_scan && !m_scan->db.missing.isEmpty() ? tr("No pacman packages found in %1").arg(m_scan->db.missing)
                                                   : QString();
}

void Backend::rescan() {
    if (m_worker)
        return;
    m_scanned = 0;
    m_worker = QThread::create([this, root = m_root] {
        auto scan = scanSystem(root, m_cancelled, [this](int files) {
            QMetaObject::invokeMethod(this, [this, files] {
                m_scanned = files;
                emit scanningChanged();
            }, Qt::QueuedConnection);
        });
        if (!scan)
            return;
        QMetaObject::invokeMethod(this, [this, scan] {
            m_worker->wait();
            m_worker->deleteLater();
            m_worker = nullptr;
            // The new scan numbers its files afresh, so find the open folder
            // and the selected row again by name.
            const QString open = folder();
            const bool packages = listsPackages();
            const QString listed = package();
            const QString selected = m_detail.value("id").toString();
            m_scan = scan;
            m_folder = qMax(0, nodeAt(open));
            m_package = listed.isEmpty() ? -1 : m_scan->db.byName.value(listed, -1);
            fill(packages ? m_scan->db.byName.value(selected, -1) : nodeAt(selected));
            emit scanningChanged();
        }, Qt::QueuedConnection);
    });
    m_worker->start();
    emit scanningChanged();
}

int Backend::nodeAt(const QString &path) const {
    if (!m_scan || m_scan->nodes.empty())
        return -1;
    int at = 0;
    for (const QString &name : path.split('/', Qt::SkipEmptyParts)) {
        int child = m_scan->nodes[at].child;
        while (child >= 0 && m_scan->name(child) != name)
            child = m_scan->nodes[child].next;
        if (child < 0)
            return -1;
        at = child;
    }
    return at;
}

QString Backend::folder() const {
    return m_scan && !m_scan->nodes.empty() ? m_scan->path(m_folder) : QString("/");
}

void Backend::setMode(int mode) {
    if (mode == m_mode && m_package < 0)
        return;
    m_mode = mode;
    m_package = -1;
    m_query.clear();
    fill();
}

void Backend::setQuery(const QString &query) {
    if (query == m_query)
        return;
    m_query = query;
    fill();
}

void Backend::setCurrent(int current) {
    if (current == m_current || current >= m_rows.count())
        return;
    m_current = current;
    describe();
    emit currentChanged();
}

void Backend::enter() {
    const Rows::Row *row = m_rows.at(m_current);
    if (!row)
        return;
    if (listsPackages()) {
        m_package = row->id;
        m_packageQuery = m_query;
        m_query.clear();
        fill();
        return;
    }
    if (!row->folder)
        return;
    m_package = -1;
    m_folder = row->id;
    m_mode = Files;
    m_query.clear();
    fill();
}

void Backend::toggleAll() {
    if (!listsPackages())
        return;
    const Rows::Row *row = m_rows.at(m_current);
    m_all = !m_all;
    m_query.clear();
    fill(row ? row->id : -1);
}

void Backend::up() {
    if (ready() && m_package >= 0) {
        const int from = m_package;
        m_package = -1;
        m_query = m_packageQuery;
        fill(from);
        return;
    }
    if (!ready() || m_mode != Files || m_folder == 0)
        return;
    const int from = m_folder;
    m_folder = m_scan->nodes[from].parent;
    m_query.clear();
    fill(from);
}

bool Backend::copyCommand() {
    const QString command = m_detail.value("command").toString();
    if (command.isEmpty())
        return false;
    QGuiApplication::clipboard()->setText(command);
    return true;
}

void Backend::showInFileManager() {
    const Rows::Row *row = m_rows.at(m_current);
    if (!row || listsPackages())
        return;
    const QString path = (m_scan->root + m_scan->path(row->id));
    QDesktopServices::openUrl(QUrl::fromLocalFile(row->folder ? path : QFileInfo(path).path()));
}

// Only a leftover in a home folder, and only one of the user's own.
bool Backend::isRemovable(int node) const {
    const QString path = m_scan->path(node);
    struct stat info;
    return m_mode == Leftovers && m_scan->nodes[node].reason.leftover() && path.startsWith("/home/")
           && lstat(QFile::encodeName(m_scan->root + path).constData(), &info) == 0 && info.st_uid == geteuid()
           && QFileInfo(QFileInfo(m_scan->root + path).path()).isWritable();
}

// For what takes root to remove. A file nobody can explain gets no command:
// it may well be one the system needs.
QString Backend::removeCommand(int node) const {
    const Why why = m_scan->nodes[node].reason.why;
    if (m_mode != Leftovers || isRemovable(node)
        || (why != Why::PacSave && why != Why::Unfinished && why != Why::Removed))
        return {};
    QString path = m_scan->root + m_scan->path(node);
    path.replace("'", "'\\''");
    return QString(m_scan->nodes[node].folder ? "sudo rm -r '%1'" : "sudo rm '%1'").arg(path);
}

QString Backend::moveToTrash(const QString &path) {
    const int node = nodeAt(path);
    if (m_mode != Leftovers || node < 0 || !isRemovable(node))
        return tr("%1 isn't a leftover that can be moved to the trash.").arg(path);
    // A program installed since the scan may be using it again.
    if (PackageDb::lastChange(m_scan->root) != m_scan->db.changed) {
        rescan();
        return tr("Packages have changed since the scan, so nothing was moved. Scanning again.");
    }
    if (!QFile::moveToTrash(m_scan->root + path))
        return tr("%1 could not be moved to the trash.").arg(path);
    // The next one takes its place; the scan then brings the sizes up to date.
    const int row = m_current;
    fill();
    setCurrent(qMin(row, m_rows.count() - 1));
    rescan();
    return {};
}

void Backend::retranslate() {
    const Rows::Row *row = m_rows.at(m_current);
    fill(row ? row->id : -1);
}

void Backend::fill(int select) {
    QVector<Rows::Row> rows;
    if (ready() && listsPackages()) {
        const auto &packages = m_scan->db.packages;
        QVector<int> shown;
        for (int i = 0; i < packages.size(); ++i)
            if (m_query.isEmpty() ? m_all || packages[i].group <= Group::Chosen
                                  : packages[i].name.contains(m_query, Qt::CaseInsensitive))
                shown << i;
        std::sort(shown.begin(), shown.end(), [&](int a, int b) {
            return packages[a].group != packages[b].group ? packages[a].group < packages[b].group
                                                          : packages[a].size > packages[b].size;
        });
        for (int i : shown)
            rows << Rows::Row{packages[i].name, groupName(packages[i].group), bytes(packages[i].size), false,
                              packages[i].group == Group::Unneeded, i};
    } else if (ready()) {
        const bool wholePaths = m_mode != Files || !m_query.isEmpty();
        QVector<int> shown;
        if (m_mode != Files) {
            for (int i : m_package >= 0 ? m_scan->installedBy(m_package) : m_scan->leftovers())
                // What went to the trash is gone before the next scan knows.
                if ((m_package >= 0 || isThere(m_scan->root + m_scan->path(i)))
                    && (m_query.isEmpty() || m_scan->path(i).contains(m_query, Qt::CaseInsensitive)))
                    shown << i;
        } else if (m_query.isEmpty()) {
            shown = m_scan->children(m_folder);
        } else {
            for (int i = 1; i < int(m_scan->nodes.size()) && shown.size() < mostResults; ++i)
                if (m_scan->name(i).contains(m_query, Qt::CaseInsensitive))
                    shown << i;
            std::sort(shown.begin(), shown.end(),
                      [this](int a, int b) { return m_scan->nodes[a].size > m_scan->nodes[b].size; });
        }
        for (int i : shown) {
            const Node &node = m_scan->nodes[i];
            rows << Rows::Row{wholePaths ? m_scan->path(i) : m_scan->name(i), label(node.reason),
                              node.denied ? QString("—") : bytes(node.size),
                              node.folder, node.reason.leftover(), i};
        }
    }
    m_rows.replace(std::move(rows));
    m_current = m_rows.count() ? qMax(0, select < 0 ? 0 : m_rows.find(select)) : -1;
    describe();
    emit changed();
    emit currentChanged();
}

QString Backend::package() const {
    return m_scan && m_package >= 0 ? m_scan->db.packages[m_package].name : QString();
}

QString Backend::heading() const {
    if (!ready() || m_mode == Leftovers)
        return {};
    if (m_package >= 0)
        return tr("Files of %1").arg(package());
    if (m_mode == Files)
        return m_query.isEmpty() ? folder() : QString();
    if (!m_query.isEmpty())
        return tr("%Ln packages found", "", m_rows.count());
    const int all = m_scan->db.packages.size();
    return m_all ? tr("All %Ln packages. Press A for possible leftovers only.", "", all)
                 : tr("Possible leftovers: %1 of %Ln packages. Press A for all.", "", all)
                       .arg(QLocale().toString(m_rows.count()));
}

QString Backend::summary() const {
    if (!ready())
        return {};
    const Node &top = m_scan->nodes[0];
    // The size is isolated, or its Arabic unit reorders the numbers around it.
    return tr("%Ln files", "", int(top.files)) + "  ·  " + QChar(0x2068) + bytes(top.size) + QChar(0x2069) + "  ·  "
           + tr("%Ln packages", "", m_scan->db.packages.size());
}

QString Backend::groupName(Group group) const {
    switch (group) {
    case Group::Unneeded: return tr("Not needed any more");
    case Group::Optional: return tr("Only optional");
    case Group::Chosen: return tr("Added on purpose");
    case Group::Omarchy: return tr("Part of Omarchy");
    case Group::Needed: return tr("Needed");
    }
    return {};
}

void Backend::describe() {
    m_detail.clear();
    const Rows::Row *row = m_rows.at(m_current);
    if (!row)
        return;
    if (listsPackages())
        describePackage(row->id);
    else
        describeNode(row->id);
}

void Backend::describePackage(int index) {
    const PackageDb &db = m_scan->db;
    const Package &package = db.packages[index];
    const QDateTime installed = QDateTime::fromSecsSinceEpoch(package.installed);
    auto names = [&](const QVector<int> &packages) {
        QStringList list;
        for (int i : packages)
            list << db.packages[i].name;
        list.sort();
        return list.join(", ");
    };
    QString why;
    switch (package.group) {
    case Group::Unneeded:
        why = package.requiredBy.isEmpty()
                  ? tr("It came along as a dependency of something else, and nothing needs it any more.")
                  : tr("Only packages that are leftovers themselves need it.");
        break;
    case Group::Optional:
        why = tr("Nothing depends on it. It came along as a dependency, and now only adds optional features to "
                 "other packages.");
        break;
    case Group::Chosen:
        why = tr("You, or a script you ran, installed it by name. It isn't on Omarchy's package lists and nothing "
                 "else needs it, so it is there only for you.");
        break;
    case Group::Omarchy: why = tr("It is part of the system or the Omarchy desktop."); break;
    case Group::Needed: why = tr("Other packages can't work without it."); break;
    }
    QVariantList facts;
    auto fact = [&](const QString &name, const QString &value) {
        if (!value.isEmpty())
            facts << QVariantMap{{"name", name}, {"value", value}};
    };
    fact(tr("What it is"), package.description);
    if (const QStringList chain = db.chain(index); chain.size() > 1)
        fact(tr("Brought in by"), chain.join(" → "));
    fact(tr("Needed by"), names(package.requiredBy));
    fact(tr("Optional for"), names(package.optionalFor));
    const QVector<int> files = m_scan->installedBy(index);
    QStringList commands;
    for (int file : files)
        if (const QString path = m_scan->path(file); path.startsWith("/usr/bin/"))
            commands << path.mid(9);
    commands.sort();
    fact(tr("Main folders"), places(*m_scan, files));
    fact(tr("Commands"), commands.join(", "));
    fact(tr("Version"), package.version);
    fact(tr("Size"), bytes(package.size));
    fact(tr("Installed on"), day(installed));
    m_detail = {{"id", package.name},
                {"title", package.name},
                {"label", groupName(package.group)},
                {"leftover", package.group == Group::Unneeded},
                {"why", why},
                {"facts", facts},
                {"files", int(files.size())},
                {"command", db.removeCommand(index)}};
}

QString Backend::label(const Reason &reason) const {
    const QString who = m_scan->who(reason);
    switch (reason.why) {
    case Why::Package: return who;
    case Why::Shared: return tr("Shared folder");
    case Why::Standard: return tr("Standard folder");
    case Why::Runtime: return tr("Made by %1").arg(who);
    case Why::Link: return tr("Link to %1").arg(who);
    case Why::Settings: return tr("Settings of %1").arg(who);
    case Why::Cache: return tr("Cache of %1").arg(who);
    case Why::Data: return tr("Data of %1").arg(who);
    case Why::Launcher: return tr("App launcher");
    case Why::Prepared: return tr("Set up ahead by %1").arg(who);
    case Why::Skeleton: return tr("Came with your account");
    case Why::Personal: return tr("Yours");
    case Why::Project: return tr("Project %1").arg(who);
    case Why::GitHistory: return tr("Git history");
    case Why::Downloaded: return tr("Fetched libraries");
    case Why::ByHand: return tr("Installed without pacman");
    case Why::Records: return tr("Pacman's records");
    case Why::Downloads: return tr("Package downloads");
    case Why::Log: return tr("Log");
    case Why::Temporary: return tr("Temporary");
    case Why::Boot: return tr("Startup files");
    case Why::Setup: return tr("System setup");
    case Why::Snapshots: return tr("Snapshots");
    case Why::PacNew: return tr("New settings to merge");
    case Why::PacSave: return tr("Old settings kept by pacman");
    case Why::Unfinished: return tr("Unfinished download");
    case Why::Removed: return tr("Left by %1").arg(who);
    case Why::NoProgram: return tr("No such program");
    case Why::Unknown: return tr("Unexplained");
    }
    return {};
}

QString Backend::explanation(int index) const {
    const Reason &reason = m_scan->nodes[index].reason;
    const QString who = m_scan->who(reason);
    switch (reason.why) {
    case Why::Package: return tr("The package %1 installed it.").arg(who);
    case Why::Shared: {
        const auto owner = m_scan->db.owners.value(m_scan->path(index).mid(1).toUtf8());
        return tr("%Ln packages keep files in this folder.", "", owner.count);
    }
    case Why::Standard: return tr("Every system has this folder. Open it to see what is inside.");
    case Why::Runtime: return tr("No package contains it. %1 made it on this computer, while being set up or running.").arg(who);
    case Why::Link: return tr("It is a link that turns on or points to something from the package %1.").arg(who);
    case Why::Settings: return tr("%1 keeps your settings here.").arg(who);
    case Why::Cache: return tr("%1 keeps copies here to be faster. It makes them again when they are gone.").arg(who);
    case Why::Data: return tr("%1 keeps its data here.").arg(who);
    case Why::Launcher: return tr("It puts an app in the launcher, gives it an icon, or starts it when you log in.");
    case Why::Prepared: return tr("%1 made it in advance, for a program you may install later.").arg(who);
    case Why::Skeleton: return tr("It was copied into your home folder when your account was made. The package %1 supplies the original.").arg(who);
    case Why::Personal: return tr("It is in your own folders, so you made, saved, or downloaded it.");
    case Why::Project: return tr("It is part of %1, a project of yours tracked with Git.").arg(who);
    case Why::GitHistory: return tr("Git keeps the project's whole history here. Deleting it loses every earlier version.");
    case Why::Downloaded: return tr("A developer tool downloaded or built it for the project, and can do so again.");
    case Why::ByHand: return tr("It was put here by you or an installer, without pacman, so pacman never updates or removes it.");
    case Why::Records: return tr("Pacman keeps track of the installed packages here. Never delete it.");
    case Why::Downloads: return tr("Pacman keeps the packages it downloaded, so that you can go back to an earlier version.");
    case Why::Log: return tr("Programs write down here what they did and what went wrong.");
    case Why::Temporary: return tr("A program put it here for a short while. The system cleans this folder up by itself.");
    case Why::Boot: return tr("The computer needs it to start.");
    case Why::Setup: return tr("It holds a choice made when this computer was installed or set up.");
    case Why::Snapshots: return tr("Earlier states of the system, to go back to. They share their space with the current files, so they aren't counted.");
    case Why::PacNew: return tr("An update brought new default settings, and pacman kept yours. Compare the two, then delete this one.");
    case Why::PacSave: return tr("Pacman kept these settings when their package was removed or replaced.");
    case Why::Unfinished: return tr("Pacman was downloading packages into this folder and was interrupted. Nothing uses it any more.");
    case Why::Removed: return tr("It belonged to %1, which was removed on %2. Pacman leaves such files behind.")
                           .arg(who, day(m_scan->db.removed.value(who)));
    case Why::NoProgram: return tr("Nothing installed is called %1. It may come from a program you removed or ran without installing.").arg(who);
    case Why::Unknown: return tr("No package contains it, and nothing about its place says who made it.");
    }
    return {};
}

void Backend::describeNode(int index) {
    const Node &node = m_scan->nodes[index];
    const QString path = m_scan->path(index);
    QVariantList facts;
    auto fact = [&](const QString &name, const QString &value) {
        if (!value.isEmpty())
            facts << QVariantMap{{"name", name}, {"value", value}};
    };
    fact(tr("Where"), path);
    const QFileInfo info(m_scan->root + path);
    if (info.isSymLink())
        fact(tr("Points to"), info.symLinkTarget());
    if (const int package = m_scan->db.byName.value(m_scan->who(node.reason), -1); package >= 0) {
        fact(tr("About %1").arg(m_scan->db.packages[package].name), m_scan->db.packages[package].description);
        fact(tr("Brought in by"), m_scan->db.chain(package).join(" → "));
    }
    // The size of what can't be read isn't known, which isn't the same as none.
    if (!node.denied)
        fact(tr("Size"), bytes(node.size));
    if (node.folder)
        fact(tr("Holds"), node.denied ? tr("Only root can look inside") : tr("%Ln files", "", int(node.files)));
    if (info.exists())
        fact(tr("Last changed"), day(info.lastModified()));
    m_detail = {{"id", path},
                {"title", m_scan->name(index)},
                {"label", label(node.reason)},
                {"leftover", node.reason.leftover()},
                {"why", explanation(index)},
                {"facts", facts},
                {"size", node.denied ? QString("—") : bytes(node.size)},
                {"removable", isRemovable(index)},
                {"command", removeCommand(index)}};
}
