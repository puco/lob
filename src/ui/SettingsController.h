#pragma once

#include "core/Target.h"

#include <QObject>
#include <QVariantList>

class QQmlApplicationEngine;
class QQuickWindow;

namespace Lob
{

class RuleModel;
class RuleStore;

/**
 * Backs the settings window: the two rule sections, the handful of plain
 * settings, and the list of what the picker offers -- which rows, in what
 * order, including the handlers that are not browsers and stay off until
 * ticked.
 *
 * It holds no copy of anything. Every read comes from the live RuleStore and
 * every write goes back through it, so a file edited outside the window, a
 * choice remembered by the picker in this same process and an undo from the
 * CLI all arrive as one thing: the store changed, and the view follows. That
 * is why there is no conflict model here -- there is only ever one copy to
 * conflict with, and the genuinely concurrent write is caught by the store.
 */
class SettingsController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QObject *rules READ rulesModel CONSTANT)
    Q_PROPERTY(QObject *memories READ memoriesModel CONSTANT)

    Q_PROPERTY(int holdMs READ holdMs WRITE setHoldMs NOTIFY settingsChanged)
    Q_PROPERTY(bool stripTracking READ stripTracking WRITE setStripTracking NOTIFY settingsChanged)
    Q_PROPERTY(QString fallbackTargetId READ fallbackTargetId WRITE setFallbackTargetId NOTIFY settingsChanged)

    /// Every target a rule can name, for the chooser: {id, label, profileName}.
    Q_PROPERTY(QVariantList targets READ targets NOTIFY targetsChanged)

    /// Every row the picker could show, in the picker's order, shown or not:
    /// {id, storageId, label, defaultLabel, renamed, iconName, browser, shown,
    /// added}. The same rows
    /// the picker builds its list from, so what is ticked here is what is
    /// there, and the position here is the digit there.
    Q_PROPERTY(QVariantList pickerEntries READ pickerEntries NOTIFY targetsChanged)

    /// Whatever the store last refused, for showing beside the edit that
    /// caused it. Empty when the last write succeeded.
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)

public:
    explicit SettingsController(RuleStore *store, QObject *parent = nullptr);

    QObject *rulesModel() const;
    QObject *memoriesModel() const;

    int holdMs() const;
    void setHoldMs(int ms);
    bool stripTracking() const;
    void setStripTracking(bool strip);
    QString fallbackTargetId() const;
    void setFallbackTargetId(const QString &id);

    QVariantList targets() const;
    QVariantList pickerEntries() const;
    QString lastError() const;

    /// Shows or hides one row of the picker. What that writes depends on the
    /// row: a browser is listed unless hidden, anything else is unlisted
    /// unless enabled, and rules.json keeps those as the two lists they are.
    Q_INVOKABLE void setEntryShown(const QString &id, bool shown);

    /// Gives a row the user's own name, in the picker and everywhere else the
    /// target is shown. Empty, or the name it already had, puts the discovered
    /// one back.
    Q_INVOKABLE void setEntryLabel(const QString &id, const QString &label);

    /// Moves a row one place up (-1) or down (+1) and records the whole order
    /// as it then stands.
    Q_INVOKABLE void moveEntry(const QString &id, int delta);

    /// Installed applications that could be added by hand, for the chooser:
    /// {id, label, iconName, comment}. A function rather than a property: it
    /// walks every installed application, which is only worth doing when the
    /// chooser is actually opened.
    Q_INVOKABLE QVariantList addableApplications() const;
    Q_INVOKABLE void addApplication(const QString &storageId);
    Q_INVOKABLE void removeApplication(const QString &storageId);

    /// Re-reads what is installed. The window is long-lived compared with the
    /// picker, so a browser installed while it is open has to be reachable
    /// without reopening it.
    Q_INVOKABLE void refreshTargets();

    /// Where rules.json lives, for the window to say so. People who edit it by
    /// hand should not have to guess that the window and the file are the same
    /// thing.
    Q_INVOKABLE QString configPath() const;

    /// Builds the window on first use and shows it. Later calls raise the one
    /// that already exists rather than opening a second.
    bool show(QQmlApplicationEngine *engine);

    /// Whether the window is on screen. A one-shot `lob --settings` has no
    /// link to route and would otherwise exit the moment it had opened it.
    bool isVisible() const;

Q_SIGNALS:
    void closed();
    void settingsChanged();
    void targetsChanged();
    void errorChanged();

private:
    void setError(const QString &error);
    QList<Target> entryRows() const;

    RuleStore *m_store;
    RuleModel *m_rules;
    RuleModel *m_memories;
    QList<Target> m_targets;
    QStringList m_addedAtDiscovery;
    QQuickWindow *m_window = nullptr;
    QString m_error;
};

} // namespace Lob
