#pragma once

#include "Target.h"

#include <QObject>
#include <QSharedPointer>
#include <QStringList>
#include <QUrl>

#include <functional>

class QWindow;

namespace Lob
{

struct LaunchOperation {
    bool cancelled = false;
    bool dispatched = false;
    bool cancel()
    {
        if (dispatched) {
            return false;
        }
        cancelled = true;
        return true;
    }
};

/**
 * The serial a token minted from the picker window vouches for. KWin raises
 * the browser only for a serial at least as recent as the last key or button
 * press anywhere, and which serial qualifies depends on what the user did.
 */
enum class MintSerial {
    /// The window's own last press. Right after a choice in the picker, that
    /// press is the newest interaction, and it is a serial every compositor
    /// recognises as input.
    LastInput,
    /// The compositor's current serial. After a countdown nobody touched, the
    /// window's last press is from some earlier link -- or there is none --
    /// and the click that opened this link is newer than it, so a token
    /// carrying it is refused and the browser opens behind everything.
    Current,
};

struct LaunchResult {
    enum Outcome { Started, Failed, Cancelled } outcome = Started;
    QString error;
};

class Launcher : public QObject
{
    Q_OBJECT

public:
    explicit Launcher(QObject *parent = nullptr);

    /**
     * Opens @p url in @p target. If @p window is a live Wayland window, a fresh
     * activation token is minted from it first so the browser comes to the
     * front instead of being demoted by focus-stealing prevention;
     * @p mintSerial says which serial that token carries.
     *
     * Completion reports dispatch success, failure, or cancellation. It does
     * not report page-load success. Keep the window mapped until completion.
     */
    using Completion = std::function<void(LaunchResult)>;
    virtual void launch(const Target &target,
                        const QUrl &url,
                        bool privateWindow,
                        QWindow *window,
                        Completion completion = {},
                        const QString &activationToken = {},
                        QSharedPointer<LaunchOperation> operation = {},
                        MintSerial mintSerial = MintSerial::LastInput);

    /// Command line this target would run. Public for testing.
    static QStringList buildArgv(const Target &target, const QUrl &url, bool privateWindow);

    /**
     * Rejects shells and re-exec wrappers as a launch target. Walks every hop
     * of the symlink chain by basename rather than resolving it outright --
     * canonicalising first would collapse python3 -> python3.14 and launder a
     * blocked name past the check.
     */
    static bool execIsSafe(const QString &execPath);

    /// Whether a whole desktop-entry command line is safe to run, including
    /// what an `env` wrapper or `flatpak run` would end up executing.
    static bool commandIsSafe(const QStringList &command);

    /// Index of the program inside a command line, past any `env` wrapper.
    /// -1 when the wrapper cannot be read with confidence.
    static int programIndex(const QStringList &command);

Q_SIGNALS:
    void launchFailed(const QString &message);

private:
    void doLaunch(const Target &target, const QUrl &url, bool privateWindow, const QString &activationToken, Completion completion);
};

} // namespace Lob
