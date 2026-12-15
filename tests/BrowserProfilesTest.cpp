#include "core/BrowserProfiles.h"

#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>

using namespace Lob;

namespace
{

QString writeFile(const QTemporaryDir &dir, const QString &name, const QByteArray &content)
{
    const QString path = dir.filePath(name);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size()) {
        qFatal("Could not write browser profile fixture");
    }
    file.close();
    return path;
}

/// Writes a profile-group store the way Firefox does: same table, same
/// columns, WAL journal. Each pair is {path, name}.
void writeProfileGroup(const QTemporaryDir &dir, const QString &storeId, const QList<QPair<QString, QString>> &rows)
{
    QDir().mkpath(dir.filePath(QStringLiteral("Profile Groups")));
    const QString connection = QStringLiteral("fixture-") + storeId;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(dir.filePath(QStringLiteral("Profile Groups/") + storeId + QStringLiteral(".sqlite")));
        if (!db.open()) {
            qFatal("Could not create profile group fixture");
        }
        QSqlQuery query(db);
        bool ok = query.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
        ok = ok && query.exec(QStringLiteral(R"(CREATE TABLE "Profiles" (
              id      INTEGER NOT NULL,
              path    TEXT NOT NULL UNIQUE,
              name    TEXT NOT NULL,
              avatar  TEXT NOT NULL,
              themeId TEXT NOT NULL,
              themeFg TEXT NOT NULL,
              themeBg TEXT NOT NULL,
              PRIMARY KEY(id)
            ))"));
        for (const auto &row : rows) {
            ok = ok && query.prepare(QStringLiteral("INSERT INTO Profiles (path, name, avatar, themeId, themeFg, themeBg) "
                                                    "VALUES (?, ?, 'book', 'default-theme@mozilla.org', '#000', '#fff')"));
            query.addBindValue(row.first);
            query.addBindValue(row.second);
            ok = ok && query.exec();
        }
        if (!ok) {
            qFatal("Could not fill profile group fixture");
        }
    }
    QSqlDatabase::removeDatabase(connection);
}

/// What Firefox 162 leaves in profiles.ini once the profile switcher is in
/// use: one section for the whole group, named after the profile it started
/// from and pointing at the one made current last.
QByteArray groupedProfilesIni(const QByteArray &storeId)
{
    return QByteArray(R"([General]
StartWithLastProfile=1
Version=2

[Profile0]
Name=default-release
IsRelative=1
Path=jt4IW6EQ.Profile 1
StoreID=)") + storeId + R"(
ShowSelector=1

[Install4F96D1932A9F858E]
Default=jt4IW6EQ.Profile 1
Locked=1
)";
}

} // namespace

class BrowserProfilesTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void geckoPrefersTheInstallSectionOverTheLegacyDefaultFlag()
    {
        // Taken from a real profiles.ini: Profile1 carries Default=1, which
        // only records "last selected", while the [Install...] section names
        // what modern Firefox actually launches.
        QTemporaryDir dir;
        writeFile(dir, QStringLiteral("profiles.ini"), R"([General]
StartWithLastProfile=1
Version=2

[Profile0]
Name=default-release
IsRelative=1
Path=b2of27ls.default-release

[Install4F96D1932A9F858E]
Default=b2of27ls.default-release
Locked=1

[Profile1]
Name=default
IsRelative=1
Path=oka48whq.default
Default=1
)");

        const auto profiles = scanGeckoProfiles(dir.path());
        QCOMPARE(profiles.size(), 2);

        const auto isDefault = [&profiles](const QString &name) {
            for (const auto &p : profiles) {
                if (p.name == name) {
                    return p.isDefault;
                }
            }
            return false;
        };
        QVERIFY(isDefault(QStringLiteral("default-release")));
        QVERIFY(!isDefault(QStringLiteral("default")));
    }

    void geckoResolvesRelativeAndAbsolutePaths()
    {
        QTemporaryDir dir;
        writeFile(dir, QStringLiteral("profiles.ini"), R"([Profile0]
Name=relative
IsRelative=1
Path=abc.relative

[Profile1]
Name=absolute
IsRelative=0
Path=/data/ff/absolute
)");

        const auto profiles = scanGeckoProfiles(dir.path());
        QCOMPARE(profiles.size(), 2);
        QCOMPARE(profiles.at(0).key, QDir::cleanPath(dir.path() + QStringLiteral("/abc.relative")));
        QCOMPARE(profiles.at(1).key, QStringLiteral("/data/ff/absolute"));
    }

    void geckoListsEveryProfileOfAProfileGroup()
    {
        // The profile switcher keeps its profiles in an SQLite store and
        // leaves a single ini section for all of them. Before the store was
        // read, a second profile made there simply never appeared.
        QTemporaryDir dir;
        writeFile(dir, QStringLiteral("profiles.ini"), groupedProfilesIni("ccdd88b0"));
        writeProfileGroup(dir, QStringLiteral("ccdd88b0"),
                          {{QStringLiteral("b2of27ls.default-release"), QStringLiteral("Original profile")},
                           {QStringLiteral("jt4IW6EQ.Profile 1"), QStringLiteral("Freelance")}});

        const auto profiles = scanGeckoProfiles(dir.path());
        QCOMPARE(profiles.size(), 2);

        QCOMPARE(profiles.at(0).key, QDir::cleanPath(dir.path() + QStringLiteral("/b2of27ls.default-release")));
        QCOMPARE(profiles.at(0).name, QStringLiteral("Original profile"));
        QVERIFY(!profiles.at(0).isDefault);

        // The ini section names this one too. It is listed once, under the
        // name Firefox shows rather than the section's "default-release", and
        // it is the one the [Install...] section says a bare launch opens.
        QCOMPARE(profiles.at(1).key, QDir::cleanPath(dir.path() + QStringLiteral("/jt4IW6EQ.Profile 1")));
        QCOMPARE(profiles.at(1).name, QStringLiteral("Freelance"));
        QVERIFY(profiles.at(1).isDefault);
    }

    void geckoKeepsAGroupMemberOutsideTheDataDirAbsolute()
    {
        QTemporaryDir dir;
        writeFile(dir, QStringLiteral("profiles.ini"), groupedProfilesIni("ccdd88b0"));
        writeProfileGroup(dir, QStringLiteral("ccdd88b0"),
                          {{QStringLiteral("jt4IW6EQ.Profile 1"), QStringLiteral("Freelance")},
                           {QStringLiteral("/data/ff/elsewhere"), QStringLiteral("Elsewhere")}});

        const auto profiles = scanGeckoProfiles(dir.path());
        QCOMPARE(profiles.size(), 2);
        QCOMPARE(profiles.at(1).key, QStringLiteral("/data/ff/elsewhere"));
    }

    void geckoFallsBackToTheIniSectionWithoutAUsableGroupStore_data()
    {
        QTest::addColumn<QString>("store");
        QTest::newRow("no store file") << QString();
        QTest::newRow("not a database") << QStringLiteral("garbage");
        // Seen on a real machine: a store whose Profiles table has no rows.
        QTest::newRow("no profiles in it") << QStringLiteral("empty");
        QTest::newRow("another schema") << QStringLiteral("schema");
    }

    void geckoFallsBackToTheIniSectionWithoutAUsableGroupStore()
    {
        // Whatever is wrong with the store, the profile the ini names must
        // stay routable: it is what Lob showed before it read stores at all.
        QFETCH(QString, store);

        QTemporaryDir dir;
        writeFile(dir, QStringLiteral("profiles.ini"), groupedProfilesIni("ccdd88b0"));
        if (store == QLatin1String("garbage")) {
            writeFile(dir, QStringLiteral("Profile Groups/ccdd88b0.sqlite"), "not an sqlite file at all");
        } else if (store == QLatin1String("empty")) {
            writeProfileGroup(dir, QStringLiteral("ccdd88b0"), {});
        } else if (store == QLatin1String("schema")) {
            writeProfileGroup(dir, QStringLiteral("ccdd88b0"), {});
            const QString connection = QStringLiteral("fixture-schema");
            {
                QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
                db.setDatabaseName(dir.filePath(QStringLiteral("Profile Groups/ccdd88b0.sqlite")));
                QVERIFY(db.open());
                QSqlQuery query(db);
                QVERIFY(query.exec(QStringLiteral("DROP TABLE Profiles")));
                QVERIFY(query.exec(QStringLiteral("CREATE TABLE Profiles (id INTEGER PRIMARY KEY, location TEXT)")));
                QVERIFY(query.exec(QStringLiteral("INSERT INTO Profiles (location) VALUES ('somewhere')")));
            }
            QSqlDatabase::removeDatabase(connection);
        }

        const auto profiles = scanGeckoProfiles(dir.path());
        QCOMPARE(profiles.size(), 1);
        QCOMPARE(profiles.first().key, QDir::cleanPath(dir.path() + QStringLiteral("/jt4IW6EQ.Profile 1")));
        QCOMPARE(profiles.first().name, QStringLiteral("default-release"));
        QVERIFY(profiles.first().isDefault);
    }

    void geckoDoesNotFollowAStoreIdOutOfTheGroupsDirectory()
    {
        // The id is spliced into a file name, so one with a path in it must
        // not open a database somewhere else.
        QTemporaryDir dir;
        writeFile(dir, QStringLiteral("profiles.ini"), groupedProfilesIni("../Elsewhere/planted"));
        writeProfileGroup(dir, QStringLiteral("planted"), {{QStringLiteral("abc.planted"), QStringLiteral("Planted")}});
        QDir().mkpath(dir.filePath(QStringLiteral("Elsewhere")));
        QVERIFY(QFile::rename(dir.filePath(QStringLiteral("Profile Groups/planted.sqlite")),
                              dir.filePath(QStringLiteral("Elsewhere/planted.sqlite"))));

        const auto profiles = scanGeckoProfiles(dir.path());
        QCOMPARE(profiles.size(), 1);
        QCOMPARE(profiles.first().name, QStringLiteral("default-release"));
    }

    void geckoIgnoresANonExistentDirectory()
    {
        QVERIFY(scanGeckoProfiles(QStringLiteral("/nonexistent/path")).isEmpty());
        QVERIFY(!isGeckoDataDir(QStringLiteral("/nonexistent/path")));
    }

    void chromiumReadsProfileNamesInPrecedenceOrder()
    {
        QTemporaryDir dir;
        writeFile(dir, QStringLiteral("Local State"), R"({
  "profile": {
    "last_used": "Profile 1",
    "info_cache": {
      "Default":   { "gaia_name": "Gaia Only", "user_name": "a@example.com" },
      "Profile 1": { "name": "Personal", "user_name": "b@example.com" },
      "Profile 2": { "user_name": "c@example.com" }
    }
  }
})");

        auto profiles = scanChromiumProfiles(dir.path());
        QCOMPARE(profiles.size(), 3);

        std::sort(profiles.begin(), profiles.end(), [](const auto &a, const auto &b) {
            return a.key < b.key;
        });
        QCOMPARE(profiles.at(0).name, QStringLiteral("Gaia Only"));   // name absent -> gaia_name
        QCOMPARE(profiles.at(1).name, QStringLiteral("Personal"));    // name wins
        QCOMPARE(profiles.at(2).name, QStringLiteral("c@example.com")); // falls through to user_name

        QVERIFY(profiles.at(1).isDefault); // last_used, not the "Default" key
    }

    void chromiumKeysWithSpacesSurviveIntact()
    {
        // "Profile 1" is the common case and a space here is what trips the
        // Chromium --profile-directory truncation bug.
        QTemporaryDir dir;
        writeFile(dir, QStringLiteral("Local State"),
                  R"({"profile":{"info_cache":{"Profile 1":{"name":"Work"}}}})");

        const auto profiles = scanChromiumProfiles(dir.path());
        QCOMPARE(profiles.size(), 1);
        QCOMPARE(profiles.first().key, QStringLiteral("Profile 1"));
    }

    void malformedLocalStateYieldsNothing()
    {
        QTemporaryDir dir;
        writeFile(dir, QStringLiteral("Local State"), "not json at all");
        QVERIFY(scanChromiumProfiles(dir.path()).isEmpty());
    }
};

QTEST_GUILESS_MAIN(BrowserProfilesTest)
#include "BrowserProfilesTest.moc"
