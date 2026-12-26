#include "scanner.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

namespace {

struct Rule {
    const char *path;
    Why why;
    const char *who;
};

// What nobody owns but every system has. A rule covers the path and all below
// it that no package owns; the longest match wins. One that names a package
// counts only while that package is installed.
const Rule rules[] = {
    {"boot", Why::Boot, nullptr},
    {"efi", Why::Boot, nullptr},
    {"tmp", Why::Temporary, nullptr},
    {"var/tmp", Why::Temporary, nullptr},
    {"var/log", Why::Log, nullptr},
    {"var/lib/pacman", Why::Records, nullptr},
    {"var/cache/pacman", Why::Downloads, nullptr},
    {"usr/share/mime", Why::Runtime, "shared-mime-info"},
    {"usr/share/applications/mimeinfo.cache", Why::Runtime, "desktop-file-utils"},
    {"usr/share/glib-2.0/schemas/gschemas.compiled", Why::Runtime, "glib2"},
    {"usr/share/info/dir", Why::Runtime, "texinfo"},
    {"usr/lib/gio/modules/giomodule.cache", Why::Runtime, "glib2"},
    {"usr/lib/locale/locale-archive", Why::Runtime, "glibc"},
    {"usr/lib/udev/hwdb.bin", Why::Runtime, "systemd"},
    {"usr/lib/modules", Why::Runtime, "kmod"},
    {"usr/local", Why::ByHand, nullptr},
    {"etc/ld.so.cache", Why::Runtime, "glibc"},
    {"etc/ca-certificates", Why::Runtime, "ca-certificates-utils"},
    {"etc/ssl/certs", Why::Runtime, "ca-certificates-utils"},
    {"etc/pacman.d", Why::Runtime, "pacman"},
    {"etc/systemd", Why::Setup, nullptr},
    {"etc/cmdline.d", Why::Setup, nullptr},
    {"etc/mkinitcpio.conf.d", Why::Setup, nullptr},
    {"etc/modprobe.d", Why::Setup, nullptr},
    {"etc/modules-load.d", Why::Setup, nullptr},
    {"etc/pam.d", Why::Setup, nullptr},
    {"etc/sysctl.d", Why::Setup, nullptr},
    {"etc/udev", Why::Setup, nullptr},
    {"etc/os-release", Why::Setup, nullptr},
    {"etc/audisp", Why::Runtime, "audit"},
    {"etc/chromium", Why::Prepared, "omarchy"},
    {"usr/lib/chromium", Why::Prepared, "omarchy"},
    {"usr/share/chromium", Why::Prepared, "omarchy"},
    {"usr/share/microsoft-edge", Why::Prepared, "omarchy"},
    {"usr/lib/clock-epoch", Why::Runtime, "systemd"},
    {"usr/lib/gtk-3.0/3.0.0/immodules.cache", Why::Runtime, "gtk3"},
    {"usr/share/applications/intent.cache", Why::Runtime, "desktop-file-utils"},
    {"var/lib/bluetooth", Why::Runtime, "bluez"},
    {"var/lib/lastlog", Why::Runtime, "util-linux"},
    {"var/lib/libuuid", Why::Runtime, "util-linux"},
    {"etc/NetworkManager", Why::Runtime, "networkmanager"},
    {"etc/cups", Why::Runtime, "cups"},
    {"etc/ssh", Why::Runtime, "openssh"},
    {"etc/.updated", Why::Runtime, "systemd"},
    {"var/.updated", Why::Runtime, "systemd"},
    {"etc/.pwd.lock", Why::Setup, nullptr},
    {"etc/adjtime", Why::Setup, nullptr},
    {"etc/crypttab.initramfs", Why::Setup, nullptr},
    {"etc/default", Why::Setup, nullptr},
    {"etc/group-", Why::Setup, nullptr},
    {"etc/gshadow-", Why::Setup, nullptr},
    {"etc/hostname", Why::Setup, nullptr},
    {"etc/locale.conf", Why::Setup, nullptr},
    {"etc/localtime", Why::Setup, nullptr},
    {"etc/machine-id", Why::Setup, nullptr},
    {"etc/mkinitcpio.d", Why::Setup, nullptr},
    {"etc/passwd-", Why::Setup, nullptr},
    {"etc/shadow-", Why::Setup, nullptr},
    {"etc/subgid", Why::Setup, nullptr},
    {"etc/subgid-", Why::Setup, nullptr},
    {"etc/subuid", Why::Setup, nullptr},
    {"etc/subuid-", Why::Setup, nullptr},
    {"etc/sudoers.d", Why::Setup, nullptr},
    {"etc/vconsole.conf", Why::Setup, nullptr},
    {"etc/X11", Why::Setup, nullptr},
    {"swap", Why::Setup, nullptr},
    {"swapfile", Why::Setup, nullptr},
    {"var/lib/dbus", Why::Runtime, "dbus"},
    {"var/lib/systemd", Why::Runtime, "systemd"},
    {"var/lib/private", Why::Runtime, "systemd"},
    {"var/lib/portables", Why::Runtime, "systemd"},
    {"var/lib/machines", Why::Runtime, "systemd"},
    {"var/cache/private", Why::Runtime, "systemd"},
    {"var/cache/ldconfig", Why::Runtime, "glibc"},
    {"var/cache/fontconfig", Why::Runtime, "fontconfig"},
};

// Folders and files a program keeps under another name than its own. The
// first installed package of the list explains them.
const QHash<QString, QStringList> &aliases() {
    static const QHash<QString, QStringList> map{
        {"agents", {"claude-code", "openai-codex"}},
        {"bravesoftware", {"brave"}},
        {"cargo", {"rustup", "rust", "mise"}},
        {"claude", {"claude-code"}},
        {"claude-cli-nodejs", {"claude-code"}},
        {"codex", {"openai-codex"}},
        {"dbus-1", {"dbus"}},
        {"dotnet", {"dotnet-runtime", "dotnet-sdk"}},
        {"event-sound-cache", {"libcanberra"}},
        {"fcitx", {"fcitx5"}},
        {"flatpak", {"flatpak", "xdg-desktop-portal"}},
        {"fonts", {"fontconfig"}},
        {"gemini", {"gemini-cli"}},
        {"glycin", {"glycin"}},
        {"gnupg", {"gnupg"}},
        {"gtk-2.0", {"gtk2"}},
        {"gtk-3.0", {"gtk3"}},
        {"gtk-4.0", {"gtk4"}},
        {"gtkrc", {"gtk2", "gtk3"}},
        {"gvfs-metadata", {"gvfs"}},
        {"ibus", {"ibus", "fcitx5"}},
        {"java", {"jre-openjdk", "jdk-openjdk"}},
        {"keyrings", {"gnome-keyring"}},
        {"mesa_shader_cache", {"mesa"}},
        {"mesa_shader_cache_db", {"mesa"}},
        {"mimeapps.list", {"xdg-utils"}},
        {"mozilla", {"firefox"}},
        {"nautilus-python", {"python-nautilus", "nautilus"}},
        {"nmcli-history", {"networkmanager"}},
        {"npm", {"npm", "nodejs"}},
        {"nv", {"nvidia-utils"}},
        {"nvidia", {"nvidia-utils"}},
        {"pi", {"pi-coding-agent"}},
        {"pki", {"nss"}},
        {"procps", {"procps-ng"}},
        {"profile", {"bash"}},
        {"pulse", {"libpulse"}},
        {"python_history", {"python"}},
        {"qt_compose_cache", {"qt6-base"}},
        {"radv_builtin_shaders", {"vulkan-radeon"}},
        {"recently-used.xbel", {"gtk3", "gtk4"}},
        {"rustup", {"rustup", "mise"}},
        {"ssh", {"openssh"}},
        {"thumbnails", {"ffmpegthumbnailer", "gdk-pixbuf2"}},
        {"trash", {"gvfs", "glib2"}},
        {"user-dirs.dirs", {"xdg-user-dirs"}},
        {"user-dirs.locale", {"xdg-user-dirs"}},
        {"vscode", {"visual-studio-code-bin", "code"}},
        {"xauthority", {"xorg-xauth"}},
        {"xcompose", {"libx11"}},
        {"xdg-desktop-portal", {"xdg-desktop-portal"}},
    };
    return map;
}

// Folders Omarchy and Claude Code make for programs that may never come: the
// browsers their extensions work in, and other agents' skills.
const QHash<QString, QString> &prepared() {
    static const QHash<QString, QString> map{
        {"agents", "omarchy"},        {"agents.md", "omarchy"},          {"bravesoftware", "omarchy"},
        {"chromium", "omarchy"},      {"codex", "omarchy"},              {"gemini", "omarchy"},
        {"hermes", "omarchy"},        {"microsoft-edge", "omarchy"},     {"microsoft-edge-beta", "omarchy"},
        {"microsoft-edge-dev", "omarchy"}, {"opera", "claude-code"},     {"vivaldi", "claude-code"},
    };
    return map;
}

// Mount points that aren't files on this computer's disks, or that show the
// same ones again.
QSet<QByteArray> skippedMounts() {
    static const QSet<QByteArray> real{"btrfs", "ext2", "ext3",  "ext4",  "xfs",   "f2fs",
                                       "vfat",  "exfat", "ntfs3", "bcachefs", "zfs", "tmpfs"};
    QSet<QByteArray> skipped;
    QFile mounts("/proc/self/mountinfo");
    if (!mounts.open(QIODevice::ReadOnly))
        return skipped;
    for (const QByteArray &line : mounts.readAll().split('\n')) {
        const QList<QByteArray> parts = line.split(' ');
        const qsizetype dash = parts.indexOf("-");
        if (dash > 4 && dash + 1 < parts.size() && !real.contains(parts[dash + 1])) {
            QByteArray path = parts[4].mid(1);
            path.replace("\\040", " ");
            skipped << path;
        }
    }
    return skipped;
}

class Walker {
public:
    Walker(Scan &scan, const std::atomic_bool &cancelled, const std::function<void(int)> &progress)
        : m_scan(scan), m_cancelled(cancelled), m_progress(progress) {
        if (scan.root.isEmpty())
            m_skipped = skippedMounts();
        for (const char *path : {"proc", "sys", "dev", "run"})
            m_skipped << path;
        // Pacman holds its lock while it downloads.
        m_pacmanBusy = QFile::exists(scan.root + "/var/lib/pacman/db.lck");
        for (const Rule &rule : rules)
            if (!rule.who || scan.db.byName.contains(rule.who))
                m_rules.insert(rule.path, {rule.why, rule.who ? person(rule.who) : -1});
        // Programs installed without pacman, such as rustup, have folders too.
        const QDir homes(scan.root + "/home");
        for (const QString &user : homes.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            for (const char *bin : {"/.local/bin", "/.cargo/bin", "/.local/share/mise/shims"})
                for (const QString &command : QDir(homes.filePath(user) + bin).entryList(QDir::Files | QDir::System))
                    m_ownPrograms.insert(PackageDb::simplified(command), command);
    }

    bool walk() {
        Node top;
        top.folder = true;
        top.reason.why = Why::Standard;
        m_scan.nodes.push_back(top);
        const int fd = ::open(m_scan.root.isEmpty() ? "/" : QFile::encodeName(m_scan.root).constData(),
                              O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd >= 0)
            folder(fd, 0, {}, {});
        return !m_cancelled;
    }

private:
    int person(const QString &name) {
        auto it = m_people.constFind(name);
        if (it != m_people.constEnd())
            return *it;
        m_scan.people << name;
        m_people.insert(name, m_scan.people.size() - 1);
        return m_scan.people.size() - 1;
    }
    int packageName(int package) { return person(m_scan.db.packages[package].name); }

    // Takes over the descriptor. `inherited` is what explains the files in
    // here that nothing else does.
    void folder(int fd, int parent, const QByteArray &path, const Reason &inherited) {
        DIR *dir = fdopendir(fd);
        if (!dir) {
            ::close(fd);
            return;
        }
        while (const dirent *entry = readdir(dir)) {
            const QByteArray name(entry->d_name);
            if (name == "." || name == "..")
                continue;
            if (m_cancelled)
                break;
            const QByteArray at = path.isEmpty() ? name : path + '/' + name;
            struct stat info;
            if (m_skipped.contains(at) || fstatat(fd, entry->d_name, &info, AT_SYMLINK_NOFOLLOW) != 0)
                continue;

            Node node;
            node.name = m_scan.names.size();
            node.nameLength = name.size();
            m_scan.names += name;
            node.parent = parent;
            node.folder = S_ISDIR(info.st_mode);
            // A file with several names takes its space once.
            const bool again = !node.folder && info.st_nlink > 1 && !firstSight(info);
            node.size = again ? 0 : qint64(info.st_blocks) * 512;
            node.files = node.folder ? 0 : 1;
            Reason below;
            node.reason = explain(fd, at, name, info, inherited, &below);
            node.next = m_scan.nodes[parent].child;
            const int index = int(m_scan.nodes.size());
            m_scan.nodes.push_back(node);
            m_scan.nodes[parent].child = index;
            if (index % 20000 == 0)
                m_progress(index);

            if (node.folder && node.reason.why != Why::Snapshots) {
                const int next = openat(fd, entry->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
                if (next >= 0) {
                    folder(next, index, at, below);
                } else {
                    m_scan.nodes[index].denied = true;
                    ++m_scan.denied;
                }
            }
            m_scan.nodes[parent].size += m_scan.nodes[index].size;
            m_scan.nodes[parent].files += m_scan.nodes[index].files;
        }
        closedir(dir);
    }

    bool firstSight(const struct stat &info) {
        const QPair<quint64, quint64> id(info.st_dev, info.st_ino);
        if (m_seen.contains(id))
            return false;
        m_seen.insert(id);
        return true;
    }

    // The reason for one file or folder, and in `below` the reason for what a
    // folder holds that nothing else explains.
    Reason explain(int fd, const QByteArray &path, const QByteArray &name, const struct stat &info,
                   const Reason &inherited, Reason *below) {
        const auto &owners = m_scan.db.owners;
        const bool isFolder = S_ISDIR(info.st_mode);
        const auto rule = m_rules.constFind(path);
        if (rule != m_rules.constEnd())
            *below = *rule;
        if (const auto owner = owners.constFind(path); owner != owners.constEnd()) {
            const QString by = m_scan.db.packages[owner->package].name;
            if (isFolder && owner->count > 1) {
                if (rule == m_rules.constEnd() && inherited.why != Why::Unknown && !inherited.leftover())
                    *below = inherited;
                return {Why::Shared, -1};
            }
            // The base folders say nothing about what is put in them.
            if (isFolder && by == "filesystem")
                return {Why::Standard, -1};
            if (rule == m_rules.constEnd())
                *below = {Why::Runtime, person(by)};
            return {Why::Package, person(by)};
        }
        const Reason found = rule != m_rules.constEnd() ? *rule
                             : path.startsWith("home/") ? explainHome(fd, path, name, isFolder, inherited, below)
                                                        : explainSystem(fd, path, name, info, inherited);
        if (below->why == Why::Unknown && found.why != Why::Standard)
            *below = found;
        return found;
    }

    Reason explainSystem(int fd, const QByteArray &path, const QByteArray &name, const struct stat &info,
                         const Reason &inherited) {
        if (name == ".snapshots")
            return {Why::Snapshots, -1};
        if (path.startsWith("var/cache/pacman/pkg/download-") && path.count('/') == 4 && !m_pacmanBusy)
            return {Why::Unfinished, -1};
        for (const char *suffix : {".pacsave", ".pacorig", ".pacnew"}) {
            if (!name.endsWith(suffix))
                continue;
            const auto owner = m_scan.db.owners.constFind(path.left(path.size() - qstrlen(suffix)));
            const int who = owner == m_scan.db.owners.constEnd() ? -1 : packageName(owner->package);
            return {qstrcmp(suffix, ".pacnew") == 0 ? Why::PacNew : Why::PacSave, who};
        }
        // An enabled service is a link to the unit its package installed.
        if (S_ISLNK(info.st_mode)) {
            char buffer[4096];
            const ssize_t length = readlinkat(fd, name.constData(), buffer, sizeof buffer);
            if (length > 0) {
                const QString target = QFile::decodeName(QByteArray(buffer, length));
                const QString folder = '/' + QFile::decodeName(path.left(qMax<qsizetype>(0, path.lastIndexOf('/'))));
                const QByteArray full = QFile::encodeName(QDir::cleanPath(QDir(folder).absoluteFilePath(target))).mid(1);
                const auto owner = m_scan.db.owners.constFind(full);
                if (owner != m_scan.db.owners.constEnd())
                    return {Why::Link, packageName(owner->package)};
            }
        }
        if (name.endsWith(".cache") && path.startsWith("usr/share/icons/"))
            return {Why::Runtime, person("gtk-update-icon-cache")};
        if (name == "__pycache__")
            return {Why::Runtime, person("python")};
        if (inherited.why != Why::Unknown)
            return inherited;
        // /etc/docker or /var/lib/docker, without a package owning it.
        static const QRegularExpression named("^(etc|opt|srv|usr/lib|usr/share|var/lib|var/cache|var/spool)/[^/]+$");
        if (named.match(QFile::decodeName(path)).hasMatch())
            if (const Reason program = byName(name, Why::Runtime); program.why != Why::NoProgram)
                return program;
        return {};
    }

    Reason explainHome(int fd, const QByteArray &path, const QByteArray &name, bool isFolder,
                       const Reason &inherited, Reason *below) {
        const QByteArray inside = path.mid(path.indexOf('/', 5) + 1); // past home/<user>/
        if (path.count('/') == 1)
            return {Why::Standard, -1};
        static const QSet<QByteArray> standard{".config", ".cache", ".local", ".local/share", ".local/state"};
        if (standard.contains(inside))
            return {Why::Standard, -1};
        if (inside == ".local/bin" || inside == ".local/lib" || inside == ".local/share/fonts" || inside == ".fonts")
            return {Why::ByHand, -1};
        if (inside == ".local/share/applications" || inside == ".local/share/icons" || inside == ".config/autostart")
            return {Why::Launcher, -1};

        const QByteArray in = inside.left(qMax<qsizetype>(0, inside.lastIndexOf('/')));
        Reason program;
        if (in == ".config")
            program = byName(name, Why::Settings);
        else if (in == ".cache")
            program = byName(name, Why::Cache);
        else if (in == ".local/share" || in == ".local/state")
            program = byName(name, Why::Data);
        else if (in.isEmpty() && name.startsWith('.'))
            program = byName(name, Why::Settings);
        else if (in == ".local")
            return {};
        if (program.why == Why::NoProgram) {
            const auto skeleton = m_scan.db.owners.constFind("etc/skel/" + inside);
            if (skeleton != m_scan.db.owners.constEnd())
                return {Why::Skeleton, packageName(skeleton->package)};
        }
        if (program.why != Why::Unknown)
            return program;

        const bool personal = in.isEmpty() || inherited.why == Why::Personal || inherited.why == Why::Project;
        if (!personal)
            return inherited;
        if (isFolder) {
            static const QSet<QByteArray> fetched{"node_modules", ".venv", "venv", "__pycache__", ".gradle", ".tox"};
            if (name == ".git")
                return {Why::GitHistory, -1};
            if (fetched.contains(name))
                return {Why::Downloaded, -1};
            if (faccessat(fd, (name + "/.git").constData(), F_OK, 0) == 0)
                return *below = {Why::Project, person(QFile::decodeName(name))};
        }
        return in.isEmpty() ? Reason{Why::Personal, -1} : inherited;
    }

    // The program a folder like ~/.config/google-chrome-beta belongs to: by its
    // whole name first, then by ever shorter beginnings of it.
    Reason byName(const QByteArray &raw, Why why) {
        const PackageDb &db = m_scan.db;
        QString name = QFile::decodeName(raw).toLower();
        while (name.startsWith('.'))
            name.remove(0, 1);
        for (const QString &package : aliases().value(name))
            if (db.byName.contains(package))
                return {why, person(package)};
        // What Omarchy sets up ahead explains a folder only when neither the
        // program itself is here nor pacman remembers removing it.
        const QString whole = PackageDb::simplified(name);
        if (!db.programs.contains(whole) && !m_ownPrograms.contains(whole) && !db.removedPrograms.contains(whole)) {
            if (const QString by = prepared().value(name); db.byName.contains(by))
                return {Why::Prepared, person(by)};
            const auto config = db.owners.constFind("usr/share/omarchy/config/" + raw);
            if (config != db.owners.constEnd())
                return {Why::Prepared, packageName(config->package)};
        }
        static const QRegularExpression lastPart("[-_. ][^-_. ]*$");
        for (QString key = PackageDb::simplified(name); key.size() > 1;) {
            if (const auto it = db.programs.constFind(key); it != db.programs.constEnd())
                return {why, packageName(*it)};
            if (const auto it = m_ownPrograms.constFind(key); it != m_ownPrograms.constEnd())
                return {why, person(*it)};
            if (const auto it = db.removedPrograms.constFind(key); it != db.removedPrograms.constEnd())
                return {Why::Removed, person(*it)};
            const QString shorter = QString(key).remove(lastPart);
            if (shorter == key)
                break;
            key = shorter;
        }
        return {Why::NoProgram, person(QFile::decodeName(raw))};
    }

    Scan &m_scan;
    const std::atomic_bool &m_cancelled;
    const std::function<void(int)> &m_progress;
    QSet<QByteArray> m_skipped;
    bool m_pacmanBusy = false;
    QHash<QByteArray, Reason> m_rules;
    QHash<QString, int> m_people;
    QHash<QString, QString> m_ownPrograms;
    QSet<QPair<quint64, quint64>> m_seen;
};

} // namespace

QString Scan::name(int node) const {
    return QFile::decodeName(names.mid(nodes[node].name, nodes[node].nameLength));
}

QString Scan::path(int node) const {
    QStringList parts;
    for (; node > 0; node = nodes[node].parent)
        parts.prepend(name(node));
    return '/' + parts.join('/');
}

QVector<int> Scan::children(int node) const {
    QVector<int> found;
    for (int i = nodes[node].child; i >= 0; i = nodes[i].next)
        found << i;
    std::sort(found.begin(), found.end(), [this](int a, int b) { return nodes[a].size > nodes[b].size; });
    return found;
}

QVector<int> Scan::installedBy(int package) const {
    QVector<int> found;
    const int who = people.indexOf(db.packages[package].name);
    for (int i = 1; who >= 0 && i < int(nodes.size()); ++i)
        if (nodes[i].reason.why == Why::Package && nodes[i].reason.who == who && !nodes[i].folder)
            found << i;
    std::sort(found.begin(), found.end(), [this](int a, int b) { return nodes[a].size > nodes[b].size; });
    return found;
}

QVector<int> Scan::leftovers() const {
    QVector<int> found;
    for (int i = 1; i < int(nodes.size()); ++i)
        if (nodes[i].reason.leftover() && !nodes[nodes[i].parent].reason.leftover())
            found << i;
    std::sort(found.begin(), found.end(), [this](int a, int b) { return nodes[a].size > nodes[b].size; });
    return found;
}

std::shared_ptr<const Scan> scanSystem(const QString &root, const std::atomic_bool &cancelled,
                                       const std::function<void(int)> &progress) {
    auto scan = std::make_shared<Scan>();
    scan->root = root == "/" ? QString() : root;
    scan->db = PackageDb::load(scan->root);
    // Without the packages every file would look like a leftover.
    if (!scan->db.missing.isEmpty())
        return scan;
    if (!Walker(*scan, cancelled, progress).walk())
        return nullptr;
    return scan;
}
