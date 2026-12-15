#include "SettingsController.h"

#include "RuleModel.h"
#include "core/RuleStore.h"
#include "core/TargetRegistry.h"

#include <KLocalizedString>

#include <algorithm>

#include <QCoreApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>

namespace Lob
{

SettingsController::SettingsController(RuleStore *store, QObject *parent)
    : QObject(parent)
    , m_store(store)
    , m_rules(new RuleModel(store, RuleModel::Written, this))
    , m_memories(new RuleModel(store, RuleModel::Remembered, this))
{
    connect(m_store, &RuleStore::changed, this, [this] {
        // A successful write clears whatever the last refusal was: the state
        // on screen is now the state on disk, so an error still sitting beside
        // a field would be describing something that no longer exists.
        setError(QString());
        Q_EMIT settingsChanged();

        // The picker's list is settings too: its order, what is hidden, what
        // is enabled. An application added by hand is the one change that
        // needs the system asked again, since it is found by its id; the rest
        // only re-reads what was already discovered. Nothing is looked up
        // before the window first asks, which is what m_targets being empty
        // means.
        if (m_targets.isEmpty()) {
            return;
        }
        if (m_store->addedApplications() != m_addedAtDiscovery) {
            refreshTargets();
        } else {
            Q_EMIT targetsChanged();
        }
    });
    connect(m_store, &RuleStore::errorOccurred, this, [this](const QString &error) { setError(error); });
}

QObject *SettingsController::rulesModel() const { return m_rules; }
QObject *SettingsController::memoriesModel() const { return m_memories; }

int SettingsController::holdMs() const { return m_store->holdMs(); }
bool SettingsController::stripTracking() const { return m_store->stripTracking(); }
QString SettingsController::fallbackTargetId() const { return m_store->fallbackTargetId(); }
QString SettingsController::lastError() const { return m_error; }
QString SettingsController::configPath() const { return RuleStore::filePath(); }

void SettingsController::setHoldMs(int ms)
{
    if (ms != m_store->holdMs()) {
        m_store->setHoldMs(ms);
    }
}

void SettingsController::setStripTracking(bool strip)
{
    if (strip != m_store->stripTracking()) {
        m_store->setStripTracking(strip);
    }
}

void SettingsController::setFallbackTargetId(const QString &id)
{
    if (id != m_store->fallbackTargetId()) {
        m_store->setFallbackTargetId(id);
    }
}

QList<Target> SettingsController::entryRows() const
{
    // Redundant rows are left out exactly as the picker leaves them out: a
    // tick box for "Firefox" beside one for the profile it opens would be two
    // switches for one row. Unlike the picker, hidden and not-yet-enabled rows
    // stay, because here is where they are switched back on.
    return TargetRegistry::inOrder(TargetRegistry::withoutRedundantProfiles(m_targets), m_store->targetOrder());
}

QVariantList SettingsController::pickerEntries() const
{
    const QStringList enabled = m_store->enabledOtherHandlers();
    const QStringList hidden = m_store->hiddenTargets();
    const QStringList added = m_store->addedApplications();

    const QMap<QString, QString> labels = m_store->targetLabels();

    QVariantList out;
    const QList<Target> rows = entryRows();
    for (const Target &target : rows) {
        const bool browser = target.kind == TargetKind::Browser;
        const QString custom = labels.value(target.id);
        out.append(QVariantMap{
            {QStringLiteral("id"), target.id},
            {QStringLiteral("storageId"), target.storageId},
            {QStringLiteral("label"), custom.isEmpty() ? target.label : custom},
            // Kept beside the user's name so a row called "Work" still says
            // which browser and profile it is.
            {QStringLiteral("defaultLabel"), target.label},
            {QStringLiteral("renamed"), !custom.isEmpty()},
            {QStringLiteral("iconName"), target.iconName},
            {QStringLiteral("browser"), browser},
            {QStringLiteral("shown"), browser ? !hidden.contains(target.id) : enabled.contains(target.id)},
            {QStringLiteral("added"), added.contains(target.storageId)},
        });
    }
    return out;
}

void SettingsController::setEntryShown(const QString &id, bool shown)
{
    const QList<Target> rows = entryRows();
    const auto row = std::find_if(rows.cbegin(), rows.cend(), [&id](const Target &target) { return target.id == id; });
    if (row == rows.cend()) {
        return;
    }

    if (!shown) {
        // An empty picker has nothing to offer for a link no rule decides, and
        // nothing on it to say why. Hiding the last row is refused here rather
        // than discovered at the next click.
        const QVariantList entries = pickerEntries();
        const auto stillShown = std::count_if(entries.cbegin(), entries.cend(), [&id](const QVariant &entry) {
            const QVariantMap map = entry.toMap();
            return map.value(QStringLiteral("shown")).toBool() && map.value(QStringLiteral("id")).toString() != id;
        });
        if (stillShown == 0) {
            setError(i18n("The picker needs at least one entry to offer."));
            // The tick box already flipped; this puts it back.
            Q_EMIT targetsChanged();
            return;
        }
    }

    const bool written = row->kind == TargetKind::Browser ? m_store->setTargetHidden(id, !shown)
                                                          : m_store->setOtherHandlerEnabled(id, shown);
    if (!written) {
        // A write the store took comes back as its changed signal, which
        // rebuilds the rows. A refused one does not, and would leave the tick
        // box claiming something rules.json does not say.
        Q_EMIT targetsChanged();
    }
}

void SettingsController::setEntryLabel(const QString &id, const QString &label)
{
    const QList<Target> rows = entryRows();
    const auto row = std::find_if(rows.cbegin(), rows.cend(), [&id](const Target &target) { return target.id == id; });
    if (row == rows.cend()) {
        return;
    }
    // Typing the discovered name back in is asking for the discovered name,
    // not for a copy of it that would stay behind when Firefox renames the
    // profile.
    const QString wanted = label.trimmed() == row->label ? QString() : label.trimmed();
    if (wanted != m_store->targetLabels().value(id)) {
        m_store->setTargetLabel(id, wanted);
    }
}

void SettingsController::moveEntry(const QString &id, int delta)
{
    QStringList ids;
    const QList<Target> rows = entryRows();
    for (const Target &target : rows) {
        ids.append(target.id);
    }
    const int from = ids.indexOf(id);
    const int to = from + delta;
    if (from < 0 || to < 0 || to >= ids.size()) {
        return;
    }
    // The whole order is written, not just the two that swapped: with only
    // some rows named, the rest would sort behind them and one click on an
    // arrow would move a row much further than one place.
    ids.swapItemsAt(from, to);
    m_store->setTargetOrder(ids);
}

QVariantList SettingsController::addableApplications() const
{
    QVariantList out;
    const KService::List applications =
        TargetRegistry::addableApplications(QStringLiteral(LOB_APP_ID) + QStringLiteral(".desktop"), m_targets);
    for (const KService::Ptr &service : applications) {
        out.append(QVariantMap{
            {QStringLiteral("id"), service->storageId()},
            {QStringLiteral("label"), service->name()},
            {QStringLiteral("iconName"), service->icon()},
            {QStringLiteral("comment"), service->genericName().isEmpty() ? service->comment() : service->genericName()},
        });
    }
    return out;
}

void SettingsController::addApplication(const QString &storageId)
{
    m_store->setApplicationAdded(storageId, true);
}

void SettingsController::removeApplication(const QString &storageId)
{
    m_store->setApplicationAdded(storageId, false);
}

void SettingsController::setError(const QString &error)
{
    if (m_error == error) {
        return;
    }
    m_error = error;
    Q_EMIT errorChanged();
}

void SettingsController::refreshTargets()
{
    m_addedAtDiscovery = m_store->addedApplications();
    m_targets = TargetRegistry::discover(QStringLiteral(LOB_APP_ID) + QStringLiteral(".desktop"), m_addedAtDiscovery);
    Q_EMIT targetsChanged();
}

QVariantList SettingsController::targets() const
{
    QVariantList out;
    // Every discovered target, not the picker's shortened list: a rule can
    // name a profile the picker leaves out as redundant, and --list shows
    // those too.
    const QList<Target> labelled = TargetRegistry::withLabels(m_targets, m_store->targetLabels());
    for (const Target &target : labelled) {
        if (target.kind != TargetKind::Browser && !m_store->enabledOtherHandlers().contains(target.id)) {
            continue;
        }
        out.append(QVariantMap{
            {QStringLiteral("id"), target.id},
            {QStringLiteral("label"), target.label},
            {QStringLiteral("profileName"), target.profileName},
            {QStringLiteral("iconName"), target.iconName},
        });
    }
    return out;
}

bool SettingsController::show(QQmlApplicationEngine *engine)
{
    if (m_window) {
        // One window. Asking for settings twice is asking to see the settings,
        // not to get a second copy that can disagree with the first.
        m_window->show();
        m_window->raise();
        m_window->requestActivate();
        return true;
    }

    refreshTargets();
    engine->rootContext()->setContextProperty(QStringLiteral("settings"), this);

    const int before = engine->rootObjects().size();
    engine->loadFromModule(QStringLiteral(LOB_APP_ID), QStringLiteral("Settings"));
    if (engine->rootObjects().size() <= before) {
        return false;
    }

    m_window = qobject_cast<QQuickWindow *>(engine->rootObjects().constLast());
    if (!m_window) {
        return false;
    }

    // Closing the window is the end of a one-shot run, and nothing at all for
    // the daemon -- which is why the signal is reported rather than acted on
    // here.
    connect(m_window, &QWindow::visibleChanged, this, [this](bool visible) {
        if (!visible) {
            Q_EMIT closed();
        }
    });

    m_window->show();
    m_window->raise();
    m_window->requestActivate();
    return true;
}

bool SettingsController::isVisible() const
{
    return m_window && m_window->isVisible();
}

} // namespace Lob
