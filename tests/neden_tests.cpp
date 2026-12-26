#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "scanner.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

// A file with some contents, and the folders it needs.
void put(const QString &path, const QByteArray &contents = "x") {
    QDir().mkpath(QFileInfo(path).path());
    QVERIFY2(write(path, contents), qPrintable(path));
}

void package(const QString &root, const QByteArray &name, bool onPurpose, const QByteArray &more,
             const QByteArray &files = {}) {
    const QString folder = root + "/var/lib/pacman/local/" + name + "-1-1/";
    put(folder + "desc", "%NAME%\n" + name + "\n\n%VERSION%\n1-1\n\n%SIZE%\n1000\n\n" + more
                             + (onPurpose ? "" : "\n%REASON%\n1\n"));
    put(folder + "files", "%FILES%\n" + files + "\n%BACKUP%\netc/not-a-file\tabc\n");
}

// A small system with one of everything the app tells apart.
void fakeSystem(const QString &root) {
    package(root, "app", true, "%DEPENDS%\nlibthing>=2\n\n%OPTDEPENDS%\nextra: for more\n",
            "etc/\nusr/\nusr/bin/\nusr/bin/app\nusr/lib/\nusr/lib/on.service\nvar/\nvar/lib/\nvar/lib/app/\netc/app.conf\n");
    package(root, "lib", false, "%PROVIDES%\nlibthing=2\n", "usr/\nusr/lib/\nusr/lib/lib.so\n");
    package(root, "extra", false, "", "usr/\nusr/bin/\nusr/bin/extra\n");
    package(root, "listed", true, "", "etc/\nusr/\nusr/share/\nusr/share/omarchy/\nvar/\nvar/lib/\n");
    package(root, "base", true, "");
    package(root, "old-a", false, "%DEPENDS%\nold-b\n");
    package(root, "old-b", false, "%DEPENDS%\nold-a\n");
    package(root, "filesystem", false, "", "etc/\nhome/\nusr/\nusr/share/\nvar/\nvar/cache/\nvar/log/\n");
    package(root, "wants-filesystem", true, "%DEPENDS%\nfilesystem\n");
    put(root + "/usr/share/omarchy/install/omarchy-base.packages", "# The desktop\nlisted\n");
    put(root + "/var/log/pacman.log", "[2026-05-01T10:00:00+0300] [ALPM] removed gone-bin (1-1)\n"
                                      "[2026-05-01T10:00:00+0300] [ALPM] removed app (1-1)\n");
    for (const char *path : {"/usr/bin/app", "/usr/lib/on.service", "/var/lib/app/state", "/etc/app.conf",
                             "/etc/app.conf.pacnew", "/etc/old.conf.pacsave", "/etc/mystery", "/var/log/app.log",
                             "/var/cache/pacman/pkg/download-abc/part", "/var/cache/pacman/pkg/app.pkg.tar.zst",
                             "/home/me/.config/app/settings", "/home/me/.config/app-nightly/deep/file",
                             "/home/me/.cache/app/file", "/home/me/.config/gone/file", "/home/me/.config/nobody/file",
                             "/home/me/.handmade/file", "/home/me/.local/bin/handmade", "/home/me/Pictures/cat.png",
                             "/home/me/Work/site/index.html", "/home/me/Work/site/.git/HEAD",
                             "/home/me/Work/site/node_modules/x/y.js"})
        put(root + path);
    QDir().mkpath(root + "/etc/systemd");
    QVERIFY(QFile::link("/usr/lib/on.service", root + "/etc/systemd/on.service"));
}

} // namespace

class NedenTests : public QObject {
    Q_OBJECT

    QTemporaryDir m_data;
    QStringList trashed() const { return QDir(m_data.filePath("Trash/files")).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System); }

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Material");
        // The tests' trash, never the user's.
        QVERIFY(m_data.isValid());
        qputenv("XDG_DATA_HOME", m_data.path().toUtf8());
    }

    void packagesFallIntoGroups() {
        QTemporaryDir dir;
        fakeSystem(dir.path());
        const PackageDb db = PackageDb::load(dir.path());
        auto group = [&](const char *name) { return db.packages[db.byName.value(name)].group; };
        QVERIFY(db.missing.isEmpty());
        QCOMPARE(group("app"), Group::Chosen);
        QCOMPARE(group("listed"), Group::Omarchy);
        QCOMPARE(group("base"), Group::Omarchy);
        // Through a versioned dependency on a name another package provides.
        QCOMPARE(group("lib"), Group::Needed);
        QCOMPARE(group("extra"), Group::Optional);
        // Two leftovers that need each other, which pacman -Qdt misses.
        QCOMPARE(group("old-a"), Group::Unneeded);
        QCOMPARE(group("old-b"), Group::Unneeded);
        QCOMPARE(db.chain(db.byName.value("lib")), QStringList({"app", "lib"}));
        QCOMPARE(db.removeCommand(db.byName.value("old-a")), QString("sudo pacman -Rns old-a old-b"));
        // Nothing the system needs is ever offered for removal.
        for (const char *name : {"base", "listed", "lib"})
            QVERIFY(db.removeCommand(db.byName.value(name)).isEmpty());
        QCOMPARE(db.removed.keys(), QStringList{"gone-bin"});
    }

    void everyFileGetsItsReason_data() {
        QTest::addColumn<QString>("path");
        QTest::addColumn<int>("why");
        QTest::addColumn<QString>("who");
        auto row = [](const char *path, Why why, const char *who = "") {
            QTest::newRow(path) << QString(path) << int(why) << QString(who);
        };
        row("/usr/bin/app", Why::Package, "app");
        row("/usr/bin", Why::Shared);
        row("/var/lib/app/state", Why::Runtime, "app");
        row("/etc/app.conf.pacnew", Why::PacNew, "app");
        row("/etc/old.conf.pacsave", Why::PacSave);
        row("/etc/mystery", Why::Unknown);
        row("/etc/systemd/on.service", Why::Link, "app");
        row("/var/log/app.log", Why::Log);
        row("/var/cache/pacman/pkg/app.pkg.tar.zst", Why::Downloads);
        row("/var/cache/pacman/pkg/download-abc", Why::Unfinished);
        row("/home/me", Why::Standard);
        row("/home/me/.config/app", Why::Settings, "app");
        row("/home/me/.config/app-nightly/deep/file", Why::Settings, "app");
        row("/home/me/.cache/app", Why::Cache, "app");
        row("/home/me/.config/gone/file", Why::Removed, "gone-bin");
        row("/home/me/.config/nobody", Why::NoProgram, "nobody");
        row("/home/me/.handmade", Why::Settings, "handmade");
        row("/home/me/.local/bin/handmade", Why::ByHand);
        row("/home/me/Pictures/cat.png", Why::Personal);
        row("/home/me/Work/site/index.html", Why::Project, "site");
        row("/home/me/Work/site/.git/HEAD", Why::GitHistory);
        row("/home/me/Work/site/node_modules/x/y.js", Why::Downloaded);
    }

    void everyFileGetsItsReason() {
        QFETCH(QString, path);
        QFETCH(int, why);
        QFETCH(QString, who);
        QTemporaryDir dir;
        fakeSystem(dir.path());
        const std::atomic_bool cancelled = false;
        const auto scan = scanSystem(dir.path(), cancelled, [](int) {});
        QVERIFY(scan);
        for (int i = 1; i < int(scan->nodes.size()); ++i) {
            if (scan->path(i) != path)
                continue;
            QCOMPARE(int(scan->nodes[i].reason.why), why);
            QCOMPARE(scan->who(scan->nodes[i].reason), who);
            return;
        }
        QFAIL("not scanned");
    }

    void leftoversAreTheTopmostOnes() {
        QTemporaryDir dir;
        fakeSystem(dir.path());
        const std::atomic_bool cancelled = false;
        const auto scan = scanSystem(dir.path(), cancelled, [](int) {});
        QStringList paths;
        for (int i : scan->leftovers())
            paths << scan->path(i);
        paths.sort();
        QCOMPARE(paths, QStringList({"/etc/mystery", "/etc/old.conf.pacsave", "/home/me/.config/gone",
                                     "/home/me/.config/nobody", "/var/cache/pacman/pkg/download-abc"}));

        // While pacman runs, the download may still be going on.
        put(dir.path() + "/var/lib/pacman/db.lck");
        QCOMPARE(scanSystem(dir.path(), cancelled, [](int) {})->leftovers().size(), 4);
    }

    void aCancelledScanGivesNothing() {
        QTemporaryDir dir;
        fakeSystem(dir.path());
        const std::atomic_bool cancelled = true;
        QVERIFY(!scanSystem(dir.path(), cancelled, [](int) {}));
    }

    void saysWhenThereIsNoPacman() {
        QTemporaryDir dir;
        Backend backend(dir.path());
        backend.rescan();
        QTRY_VERIFY(!backend.scanning());
        QVERIFY(!backend.ready());
        QVERIFY(backend.error().contains(dir.path()));
    }

    void listsAllPackagesAndTheirFiles() {
        QTemporaryDir dir;
        fakeSystem(dir.path());
        Backend backend(dir.path());
        backend.rescan();
        QTRY_VERIFY(backend.ready());
        QCOMPARE(backend.rows()->count(), 5);
        QVERIFY(backend.heading().contains("5"));
        backend.toggleAll();
        QCOMPARE(backend.rows()->count(), 9);
        backend.toggleAll();
        QCOMPARE(backend.rows()->count(), 5);

        backend.setQuery("app");
        QCOMPARE(backend.rows()->count(), 1);
        QVariantMap facts;
        for (const QVariant &fact : backend.detail().value("facts").toList())
            facts.insert(fact.toMap().value("name").toString(), fact.toMap().value("value"));
        QCOMPARE(facts.value("Commands").toString(), QString("app"));
        QStringList folders = facts.value("Main folders").toString().split('\n');
        folders.sort();
        QCOMPARE(folders, QStringList({"/etc", "/usr/bin", "/usr/lib"}));

        // Its files, but not the ones it made while running.
        backend.enter();
        QCOMPARE(backend.package(), QString("app"));
        QStringList files;
        for (int i = 0; i < backend.rows()->count(); ++i)
            files << backend.rows()->at(i)->title;
        files.sort();
        QCOMPARE(files, QStringList({"/etc/app.conf", "/usr/bin/app", "/usr/lib/on.service"}));
        backend.rescan();
        QTRY_VERIFY(!backend.scanning());
        QCOMPARE(backend.package(), QString("app"));
        // Going back returns to the search it was opened from.
        backend.up();
        QCOMPARE(backend.query(), QString("app"));
        QCOMPARE(backend.detail().value("title").toString(), QString("app"));
    }

    void movesOnlyLeftoversToTheTrash() {
        QTemporaryDir dir;
        fakeSystem(dir.path());
        // A leftover that is a link goes itself, and what it links to stays.
        QVERIFY(QFile::link(dir.path() + "/home/me/Pictures", dir.path() + "/home/me/.config/linked"));
        Backend backend(dir.path());
        backend.rescan();
        QTRY_VERIFY(backend.ready());
        const QString gone = "/home/me/.config/gone";
        // Not from the other lists.
        backend.setMode(Backend::Files);
        QVERIFY(!backend.moveToTrash(gone).isEmpty());
        backend.setMode(Backend::Leftovers);
        QCOMPARE(backend.rows()->count(), 6);
        // Not what is in use, the user's own, inside a leftover's parent, or the system's.
        for (const char *path : {"/home/me/.config/app", "/home/me/Pictures", "/home/me/.config", "/home/me", "/",
                                 "/etc/mystery", "/etc/old.conf.pacsave", "/no/such/file"})
            QVERIFY2(!backend.moveToTrash(path).isEmpty(), path);
        QVERIFY(trashed().isEmpty());

        QCOMPARE(backend.moveToTrash(gone), QString());
        QVERIFY(!QFile::exists(dir.path() + gone));
        QVERIFY(QFile::exists(m_data.filePath("Trash/files/gone/file")));
        QCOMPARE(backend.rows()->count(), 5);
        QTRY_VERIFY(!backend.scanning());
        QCOMPARE(backend.rows()->count(), 5);

        QCOMPARE(backend.moveToTrash("/home/me/.config/linked"), QString());
        QVERIFY(trashed().contains("linked"));
        QVERIFY(QFile::exists(dir.path() + "/home/me/Pictures/cat.png"));
        QTRY_VERIFY(!backend.scanning());

        // A package installed since the scan may use it again.
        QTest::qWait(20);
        package(dir.path(), "nobody", true, "");
        QVERIFY(!backend.moveToTrash("/home/me/.config/nobody").isEmpty());
        QVERIFY(QFile::exists(dir.path() + "/home/me/.config/nobody/file"));
        QTRY_VERIFY(!backend.scanning());
        QCOMPARE(backend.rows()->count(), 3);

        // Root's leftovers come with a command, unexplained files with none.
        QStringList commands;
        for (int i = 0; i < backend.rows()->count(); ++i) {
            backend.setCurrent(i);
            QVERIFY(!backend.detail().value("removable").toBool());
            commands << backend.detail().value("command").toString();
        }
        commands.sort();
        QCOMPARE(commands, QStringList({"", "sudo rm '" + dir.path() + "/etc/old.conf.pacsave'",
                                        "sudo rm -r '" + dir.path() + "/var/cache/pacman/pkg/download-abc'"}));
    }

    void browsesFolders() {
        QTemporaryDir dir;
        fakeSystem(dir.path());
        Backend backend(dir.path());
        backend.rescan();
        QTRY_VERIFY(backend.ready());
        auto select = [&](const QString &title) {
            for (int i = 0; i < backend.rows()->count(); ++i)
                if (backend.rows()->at(i)->title == title)
                    backend.setCurrent(i);
            return backend.detail().value("title").toString();
        };
        backend.setMode(Backend::Files);
        QCOMPARE(select("home"), QString("home"));
        backend.enter();
        QCOMPARE(backend.folder(), QString("/home"));
        // A new scan stays in the folder; going up selects where it came from.
        backend.rescan();
        QTRY_VERIFY(!backend.scanning());
        QCOMPARE(backend.folder(), QString("/home"));
        backend.up();
        QCOMPARE(backend.folder(), QString("/"));
        QCOMPARE(backend.detail().value("title").toString(), QString("home"));
        backend.setQuery("CAT.png");
        QCOMPARE(backend.rows()->count(), 1);
        QCOMPARE(backend.rows()->at(0)->title, QString("/home/me/Pictures/cat.png"));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        QTemporaryDir system;
        fakeSystem(system.path());
        Backend backend(system.path());

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        backend.rescan();
        QTRY_VERIFY(backend.ready());
        auto *title = item(window->contentItem(), "detailTitle");
        QVERIFY(title);
        auto shown = [&] { return title->property("text").toString(); };
        // The leftovers come first, and Down goes on to the next.
        QVERIFY(shown().startsWith("old-"));
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(backend.current(), 1);
        QTest::keyClick(window, Qt::Key_C);
        QVERIFY(QGuiApplication::clipboard()->text().startsWith("sudo pacman -Rns old-"));

        // While searching, letters are text: the 2 doesn't change
        // the list.
        QTest::keyClick(window, '/');
        for (const char key : {'l', 'i', 'b'})
            QTest::keyClick(window, key);
        QTRY_COMPARE(backend.query(), QString("lib"));
        QTRY_COMPARE(shown(), QString("lib"));
        QTest::keyClick(window, '2');
        QCOMPARE(backend.mode(), int(Backend::Packages));
        QTest::keyClick(window, Qt::Key_Escape);
        QCOMPARE(backend.query(), QString());

        QTest::keyClick(window, '2');
        QCOMPARE(backend.mode(), int(Backend::Leftovers));
        QCOMPARE(backend.rows()->count(), 5);
        // The button finds what came since the last scan.
        put(system.path() + "/home/me/.config/newcomer/file");
        auto *rescan = item(window->contentItem(), "rescan");
        QVERIFY(rescan);
        QTRY_VERIFY(rescan->isEnabled());
        QTest::mouseClick(window, Qt::LeftButton, {}, rescan->mapToScene({rescan->width() / 2, rescan->height() / 2}).toPoint());
        QTRY_COMPARE(backend.rows()->count(), 6);
        QVERIFY(QFile::remove(system.path() + "/home/me/.config/newcomer/file"));
        QVERIFY(QDir().rmdir(system.path() + "/home/me/.config/newcomer"));
        QTRY_VERIFY(!backend.scanning());
        backend.rescan();
        QTRY_COMPARE(backend.rows()->count(), 5);
        QTRY_VERIFY(!backend.scanning());

        // Delete asks first; Escape keeps the file, and Enter moves it.
        for (int i = 0; i < backend.rows()->count(); ++i)
            if (backend.rows()->at(i)->title == "/home/me/.config/gone")
                backend.setCurrent(i);
        const QString gone = system.path() + "/home/me/.config/gone";
        auto *confirm = window->findChild<QObject *>("confirm");
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(confirm->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!confirm->property("visible").toBool());
        QVERIFY(QFile::exists(gone));
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(confirm->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!confirm->property("visible").toBool());
        QVERIFY(!QFile::exists(gone));
        QCOMPARE(backend.rows()->count(), 4);
        QTRY_VERIFY(!backend.scanning());

        auto *tab = item(window->contentItem(), "tab2");
        QVERIFY(tab);
        QTest::mouseClick(window, Qt::LeftButton, {}, tab->mapToScene({tab->width() / 2, tab->height() / 2}).toPoint());
        QCOMPARE(backend.mode(), int(Backend::Files));
        QTest::keyClick(window, Qt::Key_Space);
        QVERIFY(backend.folder() != "/");
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(backend.folder(), QString("/"));

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(NedenTests)
#include "neden_tests.moc"
