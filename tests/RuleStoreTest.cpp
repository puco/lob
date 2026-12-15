#include "core/RuleStore.h"

#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QSaveFile>
#include <QLockFile>

using namespace Lob;

class RuleStoreTest : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    static void writeConfig(const QByteArray &bytes)
    {
        QDir().mkpath(QFileInfo(RuleStore::filePath()).absolutePath());
        QSaveFile file(RuleStore::filePath());
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
        QVERIFY(file.commit());
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CONFIG_HOME", m_dir.path().toUtf8());
        QStandardPaths::setTestModeEnabled(false);
    }

    void init()
    {
        QFile::remove(RuleStore::filePath());
    }

    void missingFileIsNotAnError()
    {
        RuleStore store;
        QVERIFY(store.rules().isEmpty());
        QCOMPARE(store.holdMs(), 600);
    }

    void rulesSurviveARoundTrip()
    {
        Rule r;
        r.matchKind = MatchKind::PathPrefix;
        r.pattern = QStringLiteral("github.com/anthropics");
        r.action = RuleAction::Open;
        r.targetId = QStringLiteral("firefox.desktop");
        r.privateWindow = true;

        {
            RuleStore store;
            store.setRules({r});
            store.setHoldMs(1200);
        }

        RuleStore reloaded;
        QCOMPARE(reloaded.rules().size(), 1);
        QCOMPARE(reloaded.rules().first().matchKind, MatchKind::PathPrefix);
        QCOMPARE(reloaded.rules().first().pattern, r.pattern);
        QCOMPARE(reloaded.rules().first().targetId, r.targetId);
        QVERIFY(reloaded.rules().first().privateWindow);
        QCOMPARE(reloaded.holdMs(), 1200);
    }

    void rememberingTheSameHostTwiceReplacesRatherThanAccumulates()
    {
        const QUrl url(QStringLiteral("https://example.com/a"));
        RuleStore store;
        store.remember(MemoryScope::Host, url, QStringLiteral("a.desktop"), false);
        store.remember(MemoryScope::Host, url, QStringLiteral("b.desktop"), true);

        QCOMPARE(store.rules().size(), 1);
        QCOMPARE(store.rules().first().targetId, QStringLiteral("b.desktop"));
        QVERIFY(store.rules().first().privateWindow);
        QVERIFY(store.rules().first().remembered);
        QCOMPARE(store.rules().first().targetVersion, 2);
        QVERIFY(store.memoryIndexFor(url) >= 0);
    }

    void rememberingDoesNotTouchExplicitRulesForTheSameHost()
    {
        Rule explicitRule;
        explicitRule.matchKind = MatchKind::Host;
        explicitRule.pattern = QStringLiteral("example.com");
        explicitRule.targetId = QStringLiteral("explicit.desktop");

        RuleStore store;
        store.setRules({explicitRule});
        store.remember(MemoryScope::Host, QUrl(QStringLiteral("https://example.com/")),
                       QStringLiteral("remembered.desktop"), false);

        QCOMPARE(store.rules().size(), 2);
        QVERIFY(!store.rules().first().remembered);
        QCOMPARE(store.rules().first().targetId, QStringLiteral("explicit.desktop"));
    }

    void forgettingRemovesOnlyTheMemory()
    {
        const QUrl one(QStringLiteral("https://example.com/"));
        const QUrl two(QStringLiteral("https://other.example/"));
        RuleStore store;
        store.remember(MemoryScope::Host, one, QStringLiteral("a.desktop"), false);
        store.remember(MemoryScope::Host, two, QStringLiteral("b.desktop"), false);

        QVERIFY(store.forgetAt(store.memoryIndexFor(one)));
        QCOMPARE(store.rules().size(), 1);
        QCOMPARE(store.memoryIndexFor(one), -1);
        QVERIFY(store.memoryIndexFor(two) >= 0);
    }

    void patternForNamesExactlyWhatEachScopeWouldWrite()
    {
        const QUrl url(QStringLiteral("https://docs.kde.org/plasma/config?a=1"));
        QCOMPARE(RuleStore::patternFor(MemoryScope::Host, url), QStringLiteral("docs.kde.org"));
        QCOMPARE(RuleStore::patternFor(MemoryScope::Domain, url), QStringLiteral("kde.org"));
        // The first segment, not the whole path: one memory per section, not
        // one per page.
        QCOMPARE(RuleStore::patternFor(MemoryScope::Path, url), QStringLiteral("docs.kde.org/plasma"));
    }

    void scopesWithNothingToSayAreNotOffered()
    {
        // A bare domain is already what the host scope writes.
        QCOMPARE(RuleStore::patternFor(MemoryScope::Domain, QUrl(QStringLiteral("https://kde.org/"))), QString());
        // A URL with no path has no path to remember.
        QCOMPARE(RuleStore::patternFor(MemoryScope::Path, QUrl(QStringLiteral("https://kde.org/"))), QString());
        // An IP address has no domain to widen to, and "1.1" is not one.
        QCOMPARE(RuleStore::patternFor(MemoryScope::Domain, QUrl(QStringLiteral("https://192.168.1.1/x"))), QString());
        // A single name is not a domain either.
        QCOMPARE(RuleStore::patternFor(MemoryScope::Domain, QUrl(QStringLiteral("https://localhost/x"))), QString());
    }

    void aRegistrySuffixIsNeverOfferedAsADomainToRoute()
    {
        // The failure this has to avoid: "co.uk" as a memory would swallow
        // every British site at once.
        QCOMPARE(RuleStore::patternFor(MemoryScope::Domain, QUrl(QStringLiteral("https://bbc.co.uk/news"))), QString());
        QCOMPARE(RuleStore::patternFor(MemoryScope::Domain, QUrl(QStringLiteral("https://www.bbc.co.uk/news"))),
                 QStringLiteral("bbc.co.uk"));
    }

    void aNarrowerMemoryIsWrittenAheadOfABroaderOne()
    {
        // Memories match in file order, so a domain memory written second must
        // not end up deciding links the host memory already answered.
        RuleStore store;
        store.remember(MemoryScope::Host, QUrl(QStringLiteral("https://docs.kde.org/x")),
                       QStringLiteral("host.desktop"), false);
        store.remember(MemoryScope::Domain, QUrl(QStringLiteral("https://docs.kde.org/x")),
                       QStringLiteral("domain.desktop"), false);

        QCOMPARE(store.rules().size(), 2);
        const int index = store.memoryIndexFor(QUrl(QStringLiteral("https://docs.kde.org/anything")));
        QCOMPARE(store.rules().at(index).targetId, QStringLiteral("host.desktop"));

        // The domain memory still answers a sibling the host memory misses.
        const int sibling = store.memoryIndexFor(QUrl(QStringLiteral("https://api.kde.org/thing")));
        QCOMPARE(store.rules().at(sibling).targetId, QStringLiteral("domain.desktop"));
    }

    void aPathMemoryOutranksAHostMemoryWhicheverIsWrittenFirst()
    {
        RuleStore store;
        store.remember(MemoryScope::Host, QUrl(QStringLiteral("https://github.com/anthropics/x")),
                       QStringLiteral("personal.desktop"), false);
        store.remember(MemoryScope::Path, QUrl(QStringLiteral("https://github.com/anthropics/x")),
                       QStringLiteral("work.desktop"), false);

        const int index = store.memoryIndexFor(QUrl(QStringLiteral("https://github.com/anthropics/other")));
        QCOMPARE(store.rules().at(index).targetId, QStringLiteral("work.desktop"));

        const int elsewhere = store.memoryIndexFor(QUrl(QStringLiteral("https://github.com/someone/else")));
        QCOMPARE(store.rules().at(elsewhere).targetId, QStringLiteral("personal.desktop"));
    }

    void forgetAtRefusesAnythingThatIsNotAMemory()
    {
        Rule written;
        written.matchKind = MatchKind::Host;
        written.pattern = QStringLiteral("example.com");
        written.targetId = QStringLiteral("explicit.desktop");

        RuleStore store;
        store.setRules({written});
        // A rule someone wrote is not a memory, and --forget must never be a
        // way to delete one.
        QVERIFY(!store.forgetAt(0));
        QVERIFY(!store.forgetAt(-1));
        QVERIFY(!store.forgetAt(99));
        QCOMPARE(store.rules().size(), 1);
    }

    void malformedJsonIsIgnoredRatherThanOverwritten()
    {
        // Losing a file someone was hand-editing because it is momentarily
        // invalid would be far worse than ignoring it for one run.
        const QString path = RuleStore::filePath();
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{ this is not json");
        file.close();

        RuleStore store;
        QVERIFY(store.rules().isEmpty());

        QFile check(path);
        QVERIFY(check.open(QIODevice::ReadOnly));
        QCOMPARE(check.readAll(), QByteArray("{ this is not json"));
    }

    void invalidEditCannotLoseRulesOrBeOverwritten()
    {
        RuleStore store;
        QVERIFY(store.remember(MemoryScope::Host, QUrl(QStringLiteral("https://example.com/")), QStringLiteral("a.desktop"), false));
        writeConfig("{ invalid");
        QVERIFY(!store.load());
        QCOMPARE(store.rules().size(), 1);
        QVERIFY(!store.remember(MemoryScope::Host, QUrl(QStringLiteral("https://other.com/")), QStringLiteral("b.desktop"), false));
        QCOMPARE(store.rules().size(), 1);
        QFile file(RuleStore::filePath());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("{ invalid"));
    }

    void externalChangeBeforeWatcherCannotBeOverwritten()
    {
        RuleStore store;
        writeConfig("{\"version\":1,\"holdMs\":1234,\"rules\":[]}");
        QVERIFY(!store.setHoldMs(100));
        QCOMPARE(store.holdMs(), 1234);
        QVERIFY(store.setHoldMs(200));
        QCOMPARE(store.holdMs(), 200);
    }

    void emptyTrackingAndExtensionFieldsSurviveSave()
    {
        writeConfig("{\"version\":1,\"trackingParameters\":[],\"custom\":{\"keep\":true},\"rules\":[]}");
        RuleStore store;
        QVERIFY(store.trackingParameters().isEmpty());
        QVERIFY(store.setHoldMs(100));
        RuleStore reloaded;
        QVERIFY(reloaded.trackingParameters().isEmpty());
        QFile file(RuleStore::filePath());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("custom")).toObject()
                    .value(QStringLiteral("keep")).toBool());
    }

    void thePickersArrangementSurvivesARoundTrip()
    {
        RuleStore store;
        QVERIFY(store.setTargetOrder({QStringLiteral("b.desktop"), QStringLiteral("a.desktop#Work")}));
        QVERIFY(store.setTargetHidden(QStringLiteral("a.desktop#Home"), true));
        QVERIFY(store.setTargetHidden(QStringLiteral("c.desktop"), true));
        // Hiding twice is one entry, and showing again removes it.
        QVERIFY(store.setTargetHidden(QStringLiteral("c.desktop"), true));
        QVERIFY(store.setTargetHidden(QStringLiteral("a.desktop#Home"), false));

        RuleStore reloaded;
        QCOMPARE(reloaded.targetOrder(), QStringList({QStringLiteral("b.desktop"), QStringLiteral("a.desktop#Work")}));
        QCOMPARE(reloaded.hiddenTargets(), QStringList{QStringLiteral("c.desktop")});
    }

    void addingAnApplicationEnablesItAndRemovingUndoesBoth()
    {
        // An added application is an "other handler" like any that registers
        // for https: found is one list, offered is another. Adding writes both
        // so it appears, and removing must not leave it enabled for the day
        // something else makes it discoverable again.
        RuleStore store;
        QVERIFY(store.setOtherHandlerEnabled(QStringLiteral("other.desktop"), true));
        QVERIFY(store.setApplicationAdded(QStringLiteral("chat.desktop"), true));
        QCOMPARE(store.addedApplications(), QStringList{QStringLiteral("chat.desktop")});
        QVERIFY(store.enabledOtherHandlers().contains(QStringLiteral("chat.desktop")));

        // Unticking it is not removing it: it stays in the list to tick again.
        QVERIFY(store.setOtherHandlerEnabled(QStringLiteral("chat.desktop"), false));
        QCOMPARE(RuleStore().addedApplications(), QStringList{QStringLiteral("chat.desktop")});

        QVERIFY(store.setApplicationAdded(QStringLiteral("chat.desktop"), false));
        RuleStore reloaded;
        QVERIFY(reloaded.addedApplications().isEmpty());
        QCOMPARE(reloaded.enabledOtherHandlers(), QStringList{QStringLiteral("other.desktop")});
    }

    void aTargetsOwnNameIsKeptUntilItIsCleared()
    {
        RuleStore store;
        QVERIFY(store.setTargetLabel(QStringLiteral("firefox.desktop#work"), QStringLiteral("  Work  ")));
        QVERIFY(store.setTargetLabel(QStringLiteral("chromium.desktop"), QStringLiteral("Scratch")));
        // Trimmed on the way in: a label is read by eye, and nobody means the
        // spaces around it.
        QCOMPARE(RuleStore().targetLabels().value(QStringLiteral("firefox.desktop#work")), QStringLiteral("Work"));

        // Clearing removes the entry instead of storing an empty name, which
        // the file's own validation would refuse to read back.
        QVERIFY(store.setTargetLabel(QStringLiteral("chromium.desktop"), QStringLiteral("   ")));
        RuleStore reloaded;
        QCOMPARE(reloaded.targetLabels().size(), 1);
        QVERIFY(!reloaded.targetLabels().contains(QStringLiteral("chromium.desktop")));
    }

    void anArrangementThatIsNotAListOfIdsIsRefused()
    {
        RuleStore store;
        QVERIFY(store.setHoldMs(1200));
        for (const auto &bytes : {QByteArray("{\"targetLabels\":[\"Work\"]}"),
                                  QByteArray("{\"targetLabels\":{\"firefox.desktop\":\" \"}}"),
                                  QByteArray("{\"targetOrder\":\"firefox.desktop\"}"), QByteArray("{\"hiddenTargets\":[1]}"),
                                  QByteArray("{\"addedApplications\":[\"\"]}")}) {
            writeConfig(bytes);
            QVERIFY(!store.load());
            QCOMPARE(store.holdMs(), 1200);
        }
    }

    void schemaErrorsKeepLastGoodState()
    {
        RuleStore store;
        QVERIFY(store.setHoldMs(1200));
        for (const auto &bytes : {QByteArray("{\"version\":2}"), QByteArray("{\"holdMs\":-1}"),
                                  QByteArray("{\"rules\":[{\"match\":\"oops\",\"pattern\":\"x\",\"target\":\"a\"}]}"),
                                  QByteArray("{\"rules\":[{\"match\":\"regex\",\"pattern\":\"[\",\"target\":\"a\"}]}")}) {
            writeConfig(bytes);
            QVERIFY(!store.load());
            QCOMPARE(store.holdMs(), 1200);
        }
    }

    void pathPrefixWithoutAPathIsRejectedRatherThanSilentlyDead()
    {
        RuleStore store;
        QVERIFY(store.setHoldMs(1200));

        // The engine splits a pathPrefix pattern at the first slash, so one
        // without a host or without a path matches nothing at all. Refusing it
        // is the only way the author ever finds out.
        for (const auto &pattern : {QByteArray("github.com"), QByteArray("/anthropics"), QByteArray("   ")}) {
            writeConfig("{\"rules\":[{\"match\":\"pathPrefix\",\"pattern\":\"" + pattern
                        + "\",\"target\":\"a.desktop\"}]}");
            QVERIFY2(!store.load(), pattern.constData());
            QCOMPARE(store.holdMs(), 1200);
            QVERIFY(store.lastError().contains(QLatin1String("pathPrefix"))
                    || store.lastError().contains(QLatin1String("pattern")));
        }

        // "host/" is a host rule written the long way round, not a mistake:
        // every path starts with "/", which is exactly what it asks for.
        for (const auto &pattern : {QByteArray("github.com/"), QByteArray("github.com/anthropics")}) {
            writeConfig("{\"rules\":[{\"match\":\"pathPrefix\",\"pattern\":\"" + pattern
                        + "\",\"target\":\"a.desktop\"}]}");
            QVERIFY2(store.load(), pattern.constData());
            QCOMPARE(store.rules().size(), 1);
        }
    }

    void watchesCreationReplacementAndRecreation()
    {
        QDir(QFileInfo(RuleStore::filePath()).absolutePath()).removeRecursively();
        RuleStore store;
        writeConfig("{\"holdMs\":123}");
        QTRY_COMPARE(store.holdMs(), 123);
        writeConfig("{\"holdMs\":456}");
        QTRY_COMPARE(store.holdMs(), 456);
        QVERIFY(QFile::remove(RuleStore::filePath()));
        QTRY_COMPARE(store.holdMs(), 600);
        writeConfig("{\"holdMs\":789}");
        QTRY_COMPARE(store.holdMs(), 789);
    }

    void redirectSettingsAreReadAndValidated()
    {
        RuleStore store;
        QVERIFY(store.unwrapRedirects()); // on unless it is turned off
        QVERIFY(store.redirectWrappers().isEmpty());

        writeConfig("{\"unwrapRedirects\":false,\"redirectWrappers\":{\"go.corp.example/out\":\"to\"}}");
        QTRY_VERIFY(!store.unwrapRedirects());
        QCOMPARE(store.redirectWrappers().value(QStringLiteral("go.corp.example/out")), QStringLiteral("to"));

        writeConfig("{\"redirectWrappers\":{\"go.corp.example\":true}}");
        QTRY_VERIFY(store.lastError().contains(QLatin1String("redirectWrappers")));
        // The last valid configuration is still the one in force.
        QCOMPARE(store.redirectWrappers().value(QStringLiteral("go.corp.example/out")), QStringLiteral("to"));
    }

    void deletingTheFileIsAResetRatherThanAnError()
    {
        // Removing rules.json is how someone starts over. Treating it as a
        // read failure would keep the old contents and refuse every later
        // save, so "remember this choice" would quietly stop working.
        RuleStore store;
        QVERIFY(store.remember(MemoryScope::Host, QUrl(QStringLiteral("https://a.example/")), QStringLiteral("firefox.desktop"), false));
        QVERIFY(QFile::remove(RuleStore::filePath()));

        QVERIFY(store.load());
        QVERIFY(store.lastError().isEmpty());
        QVERIFY(store.rules().isEmpty());

        QVERIFY(store.remember(MemoryScope::Host, QUrl(QStringLiteral("https://b.example/")), QStringLiteral("firefox.desktop"), false));
        QCOMPARE(store.rules().size(), 1);
    }

    void failedSaveDoesNotCreateAnInMemoryRule()
    {
        RuleStore store;
        QDir().mkpath(QFileInfo(RuleStore::filePath()).absolutePath());
        QLockFile lock(RuleStore::filePath() + QStringLiteral(".lock"));
        QVERIFY(lock.tryLock(0));
        QSignalSpy errors(&store, &RuleStore::errorOccurred);
        QVERIFY(!store.remember(MemoryScope::Host, QUrl(QStringLiteral("https://example.com/")), QStringLiteral("a.desktop"), false));
        QVERIFY(store.rules().isEmpty());
        QCOMPARE(errors.count(), 1);
        lock.unlock();
        QVERIFY(store.remember(MemoryScope::Host, QUrl(QStringLiteral("https://example.com/")), QStringLiteral("a.desktop"), false));
        QCOMPARE(store.rules().size(), 1);
    }
};

QTEST_GUILESS_MAIN(RuleStoreTest)
#include "RuleStoreTest.moc"
