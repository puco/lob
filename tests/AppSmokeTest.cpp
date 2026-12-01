#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

class AppSmokeTest : public QObject
{
    Q_OBJECT
    QTemporaryDir home;
    QProcessEnvironment environment() const
    {
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("HOME"), home.path());
        env.insert(QStringLiteral("XDG_CONFIG_HOME"), home.filePath(QStringLiteral("config")));
        env.insert(QStringLiteral("XDG_CACHE_HOME"), home.filePath(QStringLiteral("cache")));
        env.insert(QStringLiteral("XDG_DATA_HOME"), home.filePath(QStringLiteral("data")));
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        env.insert(QStringLiteral("QT_QPA_PLATFORMTHEME"), QStringLiteral("generic"));
        env.insert(QStringLiteral("QT_NO_ACCESSIBILITY"), QStringLiteral("1"));
        env.insert(QStringLiteral("QT_QUICK_BACKEND"), QStringLiteral("software"));
        env.insert(QStringLiteral("LOB_NO_LAYERSHELL"), QStringLiteral("1"));
        env.insert(QStringLiteral("QT_LOGGING_TO_CONSOLE"), QStringLiteral("1"));
        env.insert(QStringLiteral("QT_FORCE_STDERR_LOGGING"), QStringLiteral("1"));
        env.insert(QStringLiteral("QT_LOGGING_RULES"), QStringLiteral("lob.*=true"));
        return env;
    }
private Q_SLOTS:
    void pickerLoadsAndPaints()
    {
        QVERIFY(home.isValid());
        QProcess process;
        process.setProcessEnvironment(environment());
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(QStringLiteral(LOB_TEST_BINARY), {QStringLiteral("--pick"), QStringLiteral("https://example.com/")});
        QVERIFY(process.waitForStarted());
        QByteArray output;
        QTRY_VERIFY2_WITH_TIMEOUT((output += process.readAll()).contains("painted in"), output.constData(), 10000);
        QVERIFY2(!output.contains("ReferenceError") && !output.contains("TypeError")
                 && !output.contains("failed to load component"), output.constData());
        process.terminate();
        if (!process.waitForFinished(2000)) { process.kill(); process.waitForFinished(); }
    }

    void paintsThroughLayerShellOnACompositor()
    {
        // Every other test here runs on the offscreen platform with layer-shell
        // switched off, which is the one configuration no user ever has. The
        // real path -- a layer surface on the overlay layer holding an
        // exclusive keyboard grab -- was covered by nothing until this, and it
        // is the path that breaks when LayerShellQt changes under us.
        // Gated on a compositor this suite started, not on any compositor at
        // all: a layer surface with an exclusive keyboard grab would otherwise
        // take over the screen and the keyboard of whoever ran ctest on their
        // own desktop, for as long as the test takes.
        if (qEnvironmentVariableIsEmpty("LOB_TEST_COMPOSITOR")) {
            QSKIP("needs a disposable Wayland compositor; run tests/run-under-compositor.sh");
        }

        auto env = environment();
        env.remove(QStringLiteral("LOB_NO_LAYERSHELL"));
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("wayland"));

        QProcess process;
        process.setProcessEnvironment(env);
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(QStringLiteral(LOB_TEST_BINARY), {QStringLiteral("--pick"), QStringLiteral("https://example.com/")});
        QVERIFY(process.waitForStarted());

        QByteArray output;
        QTRY_VERIFY2_WITH_TIMEOUT((output += process.readAll()).contains("painted in"), output.constData(), 20000);
        QVERIFY2(!output.contains("ReferenceError") && !output.contains("TypeError")
                 && !output.contains("failed to load component"), output.constData());

        // An exclusive keyboard grab that outlives the process is a session
        // with no keyboard, so the picker has to still be killable.
        process.terminate();
        if (!process.waitForFinished(5000)) {
            process.kill();
            process.waitForFinished();
            QFAIL("the picker ignored SIGTERM while holding an exclusive keyboard grab");
        }
    }

    void versionAndUsageAreAnswered()
    {
        // These have to work with no display, no bus and no daemon: they are
        // what someone reaches for when nothing else is working.
        const auto run = [this](const QStringList &arguments) {
            QProcess process;
            auto env = environment();
            env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("nonexistent-platform"));
            process.setProcessEnvironment(env);
            process.setProcessChannelMode(QProcess::SeparateChannels);
            process.start(QStringLiteral(LOB_TEST_BINARY), arguments);
            return process.waitForFinished(10000)
                ? QPair<int, QByteArray>{process.exitCode(), process.readAllStandardOutput()}
                : QPair<int, QByteArray>{-1, process.readAllStandardError()};
        };

        const auto version = run({QStringLiteral("--version")});
        QCOMPARE(version.first, 0);
        QCOMPARE(version.second.trimmed(), QByteArray("lob " LOB_VERSION));

        for (const auto &flag : {"--help", "-h"}) {
            const auto help = run({QString::fromLatin1(flag)});
            QCOMPARE(help.first, 0);
            QVERIFY2(help.second.contains("usage: lob") && help.second.contains("--explain"),
                     help.second.constData());
        }

        // Nothing to do is a usage error, and says so even while a daemon that
        // would otherwise have taken the call is running.
        const auto nothing = run({});
        QCOMPARE(nothing.first, 2);
        QVERIFY(nothing.second.isEmpty()); // the complaint belongs on stderr
    }

    void forgetRemovesAMemoryAndSaysSo()
    {
        // The picker's "remember for this host" has no undo in the UI, so this
        // is the whole of it: if the CLI does not work, the choice is stuck.
        const QString config = home.filePath(QStringLiteral("config/lob"));
        QVERIFY(QDir().mkpath(config));
        const auto writeRules = [&config] {
            QFile rules(config + QStringLiteral("/rules.json"));
            QVERIFY(rules.open(QIODevice::WriteOnly));
            rules.write("{\"version\":1,\"rules\":["
                        "{\"match\":\"host\",\"pattern\":\"bank.example\",\"action\":\"ask\"},"
                        "{\"match\":\"host\",\"pattern\":\"news.example\",\"action\":\"open\","
                        "\"target\":\"a.desktop\",\"remembered\":true,\"targetVersion\":2}]}");
            rules.close();
        };
        const auto run = [this](const QStringList &arguments) {
            QProcess process;
            process.setProcessEnvironment(environment());
            process.setProcessChannelMode(QProcess::SeparateChannels);
            process.start(QStringLiteral(LOB_TEST_BINARY), arguments);
            process.waitForFinished(10000);
            return QPair<int, QByteArray>{process.exitCode(), process.readAllStandardOutput()};
        };

        writeRules();

        // --explain is where someone finds out a memory is in the way, so it
        // is where the undo has to be named.
        const auto explained = run({QStringLiteral("--explain"), QStringLiteral("https://news.example/story")});
        QCOMPARE(explained.first, 0);
        QVERIFY2(explained.second.contains("lob --forget news.example"), explained.second.constData());

        // A host and a URL are both accepted: after clicking something, a URL
        // is what is to hand.
        for (const auto &argument : {"news.example", "https://news.example/story"}) {
            writeRules();
            const auto forgotten = run({QStringLiteral("--forget"), QString::fromLatin1(argument)});
            QCOMPARE(forgotten.first, 0);
            QVERIFY2(forgotten.second.contains("forgot news.example"), forgotten.second.constData());

            // Only the memory goes. A rule written by hand for another host is
            // none of this command's business.
            QFile rules(config + QStringLiteral("/rules.json"));
            QVERIFY(rules.open(QIODevice::ReadOnly));
            const auto written = rules.readAll();
            QVERIFY2(!written.contains("news.example"), written.constData());
            QVERIFY2(written.contains("bank.example"), written.constData());
        }

        // Nothing to forget is not a failure; it is the answer to the question.
        const auto absent = run({QStringLiteral("--forget"), QStringLiteral("news.example")});
        QCOMPARE(absent.first, 0);
        QVERIFY2(absent.second.contains("nothing remembered"), absent.second.constData());

        QCOMPARE(run({QStringLiteral("--forget")}).first, 2);
    }

    void rejectedCredentialsAreNotLogged()
    {
        QProcess process;
        process.setProcessEnvironment(environment());
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(QStringLiteral(LOB_TEST_BINARY), {QStringLiteral("https://user:secret-password@example.com/?token=secret-query")});
        QVERIFY(process.waitForFinished(10000));
        QCOMPARE(process.exitCode(), 2);
        const auto output = process.readAll();
        QVERIFY2(!output.contains("secret-password") && !output.contains("secret-query"), output.constData());
    }

    void zeroHoldOneShotWaitsForBothQueuedLaunches()
    {
        const QString apps = home.filePath(QStringLiteral("data/applications"));
        const QString config = home.filePath(QStringLiteral("config/lob"));
        QVERIFY(QDir().mkpath(apps));
        QVERIFY(QDir().mkpath(config));
        QFile desktop(apps + QStringLiteral("/lob-test-browser.desktop"));
        QVERIFY(desktop.open(QIODevice::WriteOnly));
        desktop.write("[Desktop Entry]\nType=Application\nName=Lob test browser\nCategories=WebBrowser;\nExec=\"");
        desktop.write((QCoreApplication::applicationDirPath() + QStringLiteral("/LaunchRecorder")).toUtf8());
        desktop.write("\" %U\nMimeType=x-scheme-handler/http;x-scheme-handler/https;\n");
        desktop.close();
        QFile rules(config + QStringLiteral("/rules.json"));
        QVERIFY(rules.open(QIODevice::WriteOnly));
        rules.write("{\"version\":1,\"holdMs\":0,\"fallbackTarget\":\"lob-test-browser.desktop\"}");
        rules.close();
        auto env = environment();
        const QString outputPath = home.filePath(QStringLiteral("launches.jsonl"));
        env.insert(QStringLiteral("LOB_TEST_OUTPUT"), outputPath);
        QProcess process;
        process.setProcessEnvironment(env);
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(QStringLiteral(LOB_TEST_BINARY), {QStringLiteral("https://first.example/"), QStringLiteral("https://second.example/")});
        const bool ended = process.waitForFinished(10000);
        const auto logs = process.readAll();
        QVERIFY2(ended, logs.constData());
        QCOMPARE(process.exitCode(), 0);
        QStringList urls;
        const auto collect = [&] {
            QFile records(outputPath);
            if (!records.open(QIODevice::ReadOnly)) { return false; }
            urls.clear();
            while (!records.atEnd()) {
                const auto record = QJsonDocument::fromJson(records.readLine()).object();
                urls << record.value(QStringLiteral("arguments")).toArray().last().toString();
            }
            return urls.size() >= 2;
        };
        QTRY_VERIFY(collect());
        QCOMPARE(urls.size(), 2);
        QVERIFY(urls.contains(QStringLiteral("https://first.example/")));
        QVERIFY(urls.contains(QStringLiteral("https://second.example/")));
    }

    void forwardedLinkKeepsItsActivationToken_data()
    {
        QTest::addColumn<bool>("visibleHold");
        QTest::newRow("immediate") << false;
        QTest::newRow("layer-shell countdown") << true;
    }

    void forwardedLinkKeepsItsActivationToken()
    {
        QFETCH(bool, visibleHold);
        if (visibleHold && qEnvironmentVariableIsEmpty("LOB_TEST_COMPOSITOR")) {
            QSKIP("needs a disposable Wayland compositor");
        }
        // With a daemon running, a click reaches it through a second process
        // started from Exec=, and the token has to survive the hop. It once
        // did not: main() took the token out of the environment before
        // KDBusService looked there to forward it, so every link but the one
        // that started the daemon opened its browser in the background.
        const QString apps = home.filePath(QStringLiteral("data/applications"));
        const QString config = home.filePath(QStringLiteral("config/lob"));
        QVERIFY(QDir().mkpath(apps));
        QVERIFY(QDir().mkpath(config));
        QFile desktop(apps + QStringLiteral("/lob-test-browser.desktop"));
        QVERIFY(desktop.open(QIODevice::WriteOnly));
        desktop.write("[Desktop Entry]\nType=Application\nName=Lob test browser\nCategories=WebBrowser;\nExec=\"");
        desktop.write((QCoreApplication::applicationDirPath() + QStringLiteral("/LaunchRecorder")).toUtf8());
        desktop.write("\" %U\nMimeType=x-scheme-handler/http;x-scheme-handler/https;\n");
        desktop.close();
        QFile rules(config + QStringLiteral("/rules.json"));
        QVERIFY(rules.open(QIODevice::WriteOnly));
        rules.write("{\"version\":1,\"holdMs\":");
        rules.write(visibleHold ? "500" : "0");
        rules.write(",\"rules\":[{\"match\":\"host\",\"pattern\":\"forwarded.example\",\"action\":\"open\","
                    "\"target\":\"lob-test-browser.desktop\",\"remembered\":true,\"targetVersion\":2}]}");
        rules.close();
        auto env = environment();
        env.insert(QStringLiteral("LOB_TEST_OUTPUT"), home.filePath(QStringLiteral("forwarded.jsonl")));

        if (visibleHold) {
            env.remove(QStringLiteral("LOB_NO_LAYERSHELL"));
            env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("wayland"));
            // Observe the outgoing activation request itself. A spent token
            // still looks perfectly good to a launcher that only sees a string.
            env.insert(QStringLiteral("WAYLAND_DEBUG"), QStringLiteral("client"));
        }

        QProcess daemon;
        daemon.setProcessEnvironment(env);
        daemon.setProcessChannelMode(QProcess::MergedChannels);
        daemon.start(QStringLiteral(LOB_TEST_BINARY), {QStringLiteral("--daemon")});
        QVERIFY(daemon.waitForStarted());
        const auto stopDaemon = qScopeGuard([&daemon] {
            daemon.terminate();
            if (!daemon.waitForFinished(2000)) { daemon.kill(); daemon.waitForFinished(); }
        });
        QTRY_VERIFY_WITH_TIMEOUT(QDBusConnection::sessionBus().interface()->isServiceRegistered(
                                     QStringLiteral("io.github.puco.lob")), 10000);

        QProcess forwarder;
        env.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), QStringLiteral("forwarded-token"));
        forwarder.setProcessEnvironment(env);
        forwarder.start(QStringLiteral(LOB_TEST_BINARY), {QStringLiteral("https://forwarded.example/")});
        QVERIFY(forwarder.waitForFinished(10000));
        QCOMPARE(forwarder.exitCode(), 0);

        // The daemon's own account of the launch. It never mints while it
        // holds a token that arrived over the bus, so this is exactly what
        // the forwarder sent.
        QByteArray output;
        QTRY_VERIFY2_WITH_TIMEOUT((output += daemon.readAll()).contains("launching"), output.constData(), 10000);
        QVERIFY2(output.contains("with the token passed in"), output.constData());
        // That string alone proves too little with a countdown on screen: the
        // overlay could have submitted the same token for itself first, and a
        // compositor may treat a token as used once it has activated something.
        if (visibleHold) {
            QVERIFY2(output.contains("get_layer_surface"), output.constData());
            QVERIFY2(output.contains("painted in"), output.constData());
            QVERIFY2(output.contains("countdown expired"), output.constData());
            QVERIFY2(!output.contains(".activate(\"forwarded-token\""), output.constData());
        }
    }
};
QTEST_GUILESS_MAIN(AppSmokeTest)
#include "AppSmokeTest.moc"
