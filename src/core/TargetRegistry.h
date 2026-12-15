#pragma once

#include "Target.h"

#include <QList>
#include <QMap>
#include <KService>
#include <QString>

namespace Lob
{

class TargetRegistry
{
public:
    /**
     * Discovers every application registered for x-scheme-handler/https,
     * classifies each one, and expands browsers into one target per profile.
     *
     * @param ownStorageId our own desktop id, excluded unconditionally --
     *        listing ourselves would be an infinite launch loop.
     * @param addedApplications desktop ids to include although they do not
     *        register for https, see addableApplications(). One that is not
     *        installed, or cannot take a link, is left out without complaint.
     */
    static QList<Target> discover(const QString &ownStorageId, const QStringList &addedApplications = {});
    // Also used by fixture-based discovery tests without the live KSycoca database.
    static QList<Target> fromServices(const KService::List &services, const QString &ownStorageId);

    /**
     * The target for @p id, or an empty target.
     *
     * @param remembered treats a bare desktop id as a memory written before
     *        profile ids existed: it resolves to that browser's only profile,
     *        and to nothing at all when several exist, because a memory from
     *        back then cannot say which one was meant.
     */
    static Target resolve(const QList<Target> &targets, const QString &id, bool remembered = false);

    /// The same targets minus rows that duplicate another one, for display.
    static QList<Target> withoutRedundantProfiles(const QList<Target> &targets);

    /// The same targets in the user's order: those @p order names first, as it
    /// names them, and the rest behind in the order they came in. A profile
    /// that is not named sits with its browser where the browser, or another
    /// of its profiles, is.
    static QList<Target> inOrder(const QList<Target> &targets, const QStringList &order);

    /// The same targets minus those the user hid, for display. By id only, so
    /// hiding one profile says nothing about the browser's other rows.
    static QList<Target> withoutHidden(const QList<Target> &targets, const QStringList &hidden);

    /// The same targets, each one the user named carrying that name as its
    /// label. By exact id, so naming one profile does not rename its browser.
    /// Everything else about the target is untouched: the id a rule names, the
    /// profile name and desktop id the picker's filter also searches.
    static QList<Target> withLabels(const QList<Target> &targets, const QMap<QString, QString> &labels);

    /// Whether the entry's Exec line has somewhere to put a link (%u or %U).
    /// One that takes only files would be handed a download of the page.
    static bool acceptsUrls(const KService::Ptr &service);

    /// Installed applications that could be added as a destination by hand:
    /// visible, able to take a link, safe to launch, and not @p known already.
    /// This is the way in for an application that does not register for https
    /// at all, or whose registration the user removed so that it stops being
    /// offered as a default browser.
    static KService::List addableApplications(const QString &ownStorageId, const QList<Target> &known);
};

} // namespace Lob
