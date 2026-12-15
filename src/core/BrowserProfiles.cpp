#include "BrowserProfiles.h"

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTextStream>
#include <QVariant>

namespace Lob
{

namespace
{

using IniFile = QMap<QString, QMap<QString, QString>>;

// Hand-rolled rather than QSettings: profiles.ini is trivial, and this keeps
// section order and exact key casing predictable for the unit tests.
IniFile parseIni(const QString &path)
{
    IniFile ini;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return ini;
    }

    QTextStream stream(&file);
    QString section;
    while (!stream.atEnd()) {
        const QString line = stream.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char(';'))) {
            continue;
        }
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            section = line.mid(1, line.size() - 2);
            ini.insert(section, {});
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0 || section.isEmpty()) {
            continue;
        }
        ini[section].insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
    }
    return ini;
}

QString homeDir()
{
    return QDir::homePath();
}

// Firefox's profile switcher (the avatar menu, "selectable profiles") does not
// add a [ProfileN] section per profile. A whole group of profiles shares one
// section, which carries a StoreID and whose Path follows whichever profile of
// the group was made current last; the list itself lives in
// <dataDir>/Profile Groups/<StoreID>.sqlite, table Profiles. Reading only the
// ini therefore shows one profile however many the switcher has, under the
// ini's stale name ("default-release") rather than the one Firefox displays.
//
// Paths in that table are relative to the data dir, like the ini's, or absolute
// when the profile lives elsewhere. Returns empty on any failure -- no such
// store, no SQLite driver, a schema that has moved on -- and the caller then
// falls back to what the ini said, which is exactly the pre-switcher behaviour.
QList<ProfileInfo> scanGeckoProfileGroup(const QString &dataDir, const QString &storeId)
{
    // The id becomes part of a file name. Firefox writes eight hex digits;
    // anything that could walk out of the directory is not an id.
    static const QRegularExpression plainId(QStringLiteral("^[0-9A-Za-z]+$"));
    if (!plainId.match(storeId).hasMatch()) {
        return {};
    }
    const QString dbPath = dataDir + QLatin1String("/Profile Groups/") + storeId + QLatin1String(".sqlite");
    // Checked first because opening a missing file read-only fails anyway, and
    // this way it fails without the driver logging a warning about it.
    if (!QFileInfo::exists(dbPath)) {
        return {};
    }

    // Connections are process-global and named. The address of a local makes
    // the name unique to this call without any shared counter, and the
    // QSqlDatabase and QSqlQuery handles have to be gone before
    // removeDatabase(), hence the inner scope.
    QList<ProfileInfo> profiles;
    const QString connection = QStringLiteral("lob-gecko-profile-group-%1").arg(quintptr(&profiles), 0, 16);
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(dbPath);
        // Read-only: this is Firefox's file, and it is usually open in a
        // running Firefox while we look. It is a WAL database, so the newest
        // rows -- the profile the user created a minute ago -- may exist only
        // in the -wal file; that rules out copying the .sqlite aside or
        // opening it immutable, either of which would read a stale list.
        // Readers do not block on a WAL writer, so the timeout only bounds the
        // odd case of a store in rollback-journal mode mid-commit.
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=250"));
        if (db.open()) {
            QSqlQuery query(db);
            query.setForwardOnly(true);
            if (query.exec(QStringLiteral("SELECT path, name FROM Profiles ORDER BY id"))) {
                while (query.next()) {
                    const QString path = query.value(0).toString();
                    if (path.isEmpty()) {
                        continue;
                    }
                    ProfileInfo info;
                    info.key = QDir::cleanPath(QDir(dataDir).absoluteFilePath(path));
                    info.name = query.value(1).toString();
                    if (info.name.isEmpty()) {
                        info.name = QFileInfo(info.key).fileName();
                    }
                    profiles.append(info);
                }
            }
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return profiles;
}

} // namespace

QList<ProfileInfo> scanGeckoProfiles(const QString &dataDir)
{
    const QString iniPath = dataDir + QLatin1String("/profiles.ini");
    const IniFile ini = parseIni(iniPath);
    if (ini.isEmpty()) {
        return {};
    }

    // Modern Firefox binds a profile to each installation directory via an
    // [InstallXXXX] section, and that is what actually launches -- the legacy
    // [ProfileN] Default=1 flag only records "last selected". We cannot compute
    // which [Install...] belongs to a given binary (the hash derivation is not
    // documented), so we only trust it when there is exactly one.
    QString installDefaultPath;
    int installSections = 0;
    for (auto it = ini.constBegin(); it != ini.constEnd(); ++it) {
        if (!it.key().startsWith(QLatin1String("Install"))) {
            continue;
        }
        ++installSections;
        installDefaultPath = it.value().value(QStringLiteral("Default"));
    }
    if (installSections != 1) {
        installDefaultPath.clear();
    }

    static const QRegularExpression profileSection(QStringLiteral("^Profile\\d+$"));

    QList<ProfileInfo> profiles;
    QString legacyDefaultPath;

    // One profile can be reachable twice -- a group's ini section names a
    // member of that group -- and must become one target, not two with the
    // same id.
    const auto append = [&profiles](const ProfileInfo &info) {
        const bool known = std::any_of(profiles.cbegin(), profiles.cend(), [&info](const ProfileInfo &other) {
            return other.key == info.key;
        });
        if (!known) {
            profiles.append(info);
        }
    };

    for (auto it = ini.constBegin(); it != ini.constEnd(); ++it) {
        if (!profileSection.match(it.key()).hasMatch()) {
            continue;
        }
        const QMap<QString, QString> &entry = it.value();
        const QString rawPath = entry.value(QStringLiteral("Path"));
        if (rawPath.isEmpty()) {
            continue;
        }

        const bool relative = entry.value(QStringLiteral("IsRelative"), QStringLiteral("1")) != QLatin1String("0");
        const QString absolute = relative ? QDir(dataDir).absoluteFilePath(rawPath) : rawPath;

        // A section with a StoreID stands for a group of profiles. The group's
        // own list goes first so that its names win: they are the ones the
        // user typed into Firefox, where the section's Name is whatever the
        // profile was called before it joined a group.
        const QString storeId = entry.value(QStringLiteral("StoreID"));
        if (!storeId.isEmpty()) {
            const QList<ProfileInfo> group = scanGeckoProfileGroup(dataDir, storeId);
            for (const ProfileInfo &member : group) {
                append(member);
            }
        }

        // Still added after the group: an unreadable store leaves the section
        // as the only word on this profile, and a readable one normally lists
        // it already, which append() then drops.
        ProfileInfo info;
        info.key = QDir::cleanPath(absolute);
        info.name = entry.value(QStringLiteral("Name"), QFileInfo(absolute).fileName());
        append(info);

        if (entry.value(QStringLiteral("Default")) == QLatin1String("1")) {
            legacyDefaultPath = rawPath;
        }
    }

    const QString wanted = installDefaultPath.isEmpty() ? legacyDefaultPath : installDefaultPath;
    if (!wanted.isEmpty()) {
        const QString wantedAbs = QDir::cleanPath(QDir(dataDir).absoluteFilePath(wanted));
        for (ProfileInfo &info : profiles) {
            if (info.key == wantedAbs) {
                info.isDefault = true;
                break;
            }
        }
    }

    return profiles;
}

QList<ProfileInfo> scanChromiumProfiles(const QString &dataDir)
{
    QFile file(dataDir + QLatin1String("/Local State"));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) {
        return {};
    }

    const QJsonObject cache = doc.object()
                                  .value(QStringLiteral("profile"))
                                  .toObject()
                                  .value(QStringLiteral("info_cache"))
                                  .toObject();
    if (cache.isEmpty()) {
        return {};
    }

    const QString lastUsed = doc.object()
                                 .value(QStringLiteral("profile"))
                                 .toObject()
                                 .value(QStringLiteral("last_used"))
                                 .toString();

    QList<ProfileInfo> profiles;
    for (auto it = cache.constBegin(); it != cache.constEnd(); ++it) {
        const QJsonObject entry = it.value().toObject();

        ProfileInfo info;
        info.key = it.key();

        // Precedence: the user's own label, then the signed-in account name,
        // then the account address, then the bare directory key.
        for (const auto &field : {"name", "gaia_name", "user_name"}) {
            const QString value = entry.value(QLatin1String(field)).toString();
            if (!value.isEmpty()) {
                info.name = value;
                break;
            }
        }
        if (info.name.isEmpty()) {
            info.name = it.key();
        }

        info.isDefault = !lastUsed.isEmpty() ? (it.key() == lastUsed) : (it.key() == QLatin1String("Default"));
        profiles.append(info);
    }

    return profiles;
}

bool isGeckoDataDir(const QString &dataDir)
{
    return !dataDir.isEmpty() && QFileInfo::exists(dataDir + QLatin1String("/profiles.ini"));
}

bool isChromiumDataDir(const QString &dataDir)
{
    return !dataDir.isEmpty() && QFileInfo::exists(dataDir + QLatin1String("/Local State"));
}

QStringList geckoDataDirCandidates(const QString &execBasename, const QString &storageId)
{
    static const QMap<QString, QString> known = {
        {QStringLiteral("firefox"), QStringLiteral(".mozilla/firefox")},
        {QStringLiteral("firefox-developer-edition"), QStringLiteral(".mozilla/firefox")},
        {QStringLiteral("firefox-nightly"), QStringLiteral(".mozilla/firefox")},
        {QStringLiteral("librewolf"), QStringLiteral(".librewolf")},
        {QStringLiteral("zen"), QStringLiteral(".zen")},
        {QStringLiteral("zen-browser"), QStringLiteral(".zen")},
        {QStringLiteral("floorp"), QStringLiteral(".floorp")},
        {QStringLiteral("waterfox"), QStringLiteral(".waterfox")},
        {QStringLiteral("mullvad-browser"), QStringLiteral(".mullvad-browser")},
        {QStringLiteral("icecat"), QStringLiteral(".mozilla/icecat")},
    };

    QStringList candidates;
    const QString relative = known.value(execBasename);
    if (relative.isEmpty()) {
        return candidates;
    }

    // Current Firefox on Arch follows the XDG base directory spec and keeps
    // profiles under $XDG_CONFIG_HOME, not ~/. Both layouts are in the wild --
    // the same machine can have a stale ~/.mozilla from an older build -- so
    // the XDG location is checked first and the dot-directory second.
    const QString xdgConfig = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    QString xdgRelative = relative;
    if (xdgRelative.startsWith(QLatin1Char('.'))) {
        xdgRelative.remove(0, 1);
    }
    candidates << xdgConfig + QLatin1Char('/') + xdgRelative;
    candidates << homeDir() + QLatin1Char('/') + relative;

    // Flatpak relocates the whole home dir under ~/.var/app/<app-id>/.
    const QString appId = QString(storageId).remove(QLatin1String(".desktop"));
    if (appId.contains(QLatin1Char('.'))) {
        candidates << homeDir() + QLatin1String("/.var/app/") + appId + QLatin1String("/config/") + xdgRelative;
        candidates << homeDir() + QLatin1String("/.var/app/") + appId + QLatin1Char('/') + relative;
    }
    // Snap uses its own layout.
    if (execBasename == QLatin1String("firefox")) {
        candidates << homeDir() + QLatin1String("/snap/firefox/common/.mozilla/firefox");
    }

    return candidates;
}

QStringList chromiumDataDirCandidates(const QString &execBasename, const QString &storageId)
{
    static const QMap<QString, QString> known = {
        {QStringLiteral("google-chrome"), QStringLiteral("google-chrome")},
        {QStringLiteral("google-chrome-stable"), QStringLiteral("google-chrome")},
        {QStringLiteral("google-chrome-beta"), QStringLiteral("google-chrome-beta")},
        {QStringLiteral("google-chrome-unstable"), QStringLiteral("google-chrome-unstable")},
        {QStringLiteral("chromium"), QStringLiteral("chromium")},
        {QStringLiteral("chromium-browser"), QStringLiteral("chromium")},
        {QStringLiteral("thorium-browser"), QStringLiteral("thorium")},
        {QStringLiteral("microsoft-edge"), QStringLiteral("microsoft-edge")},
        {QStringLiteral("microsoft-edge-stable"), QStringLiteral("microsoft-edge")},
        {QStringLiteral("microsoft-edge-beta"), QStringLiteral("microsoft-edge-beta")},
        {QStringLiteral("microsoft-edge-dev"), QStringLiteral("microsoft-edge-dev")},
        {QStringLiteral("vivaldi"), QStringLiteral("vivaldi")},
        {QStringLiteral("vivaldi-stable"), QStringLiteral("vivaldi")},
        {QStringLiteral("opera"), QStringLiteral("opera")},
        {QStringLiteral("opera-beta"), QStringLiteral("opera-beta")},
        // Brave nests one level deeper than everyone else.
        {QStringLiteral("brave"), QStringLiteral("BraveSoftware/Brave-Browser")},
        {QStringLiteral("brave-browser"), QStringLiteral("BraveSoftware/Brave-Browser")},
        {QStringLiteral("brave-browser-beta"), QStringLiteral("BraveSoftware/Brave-Browser-Beta")},
        {QStringLiteral("brave-browser-nightly"), QStringLiteral("BraveSoftware/Brave-Browser-Nightly")},
    };

    QStringList candidates;
    const QString relative = known.value(execBasename);
    if (!relative.isEmpty()) {
        candidates << QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QLatin1Char('/') + relative;
    }

    const QString appId = QString(storageId).remove(QLatin1String(".desktop"));
    if (appId.contains(QLatin1Char('.')) && !relative.isEmpty()) {
        candidates << homeDir() + QLatin1String("/.var/app/") + appId + QLatin1String("/config/") + relative;
    }

    return candidates;
}

} // namespace Lob
