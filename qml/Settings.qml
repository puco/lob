import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami

Kirigami.ApplicationWindow {
    id: root

    title: i18nc("@title:window", "Lob Settings")
    width: Kirigami.Units.gridUnit * 44
    height: Kirigami.Units.gridUnit * 34
    minimumWidth: Kirigami.Units.gridUnit * 30
    minimumHeight: Kirigami.Units.gridUnit * 24

    // Closing settings must not take the daemon down with it: the window is a
    // view onto a process whose job is to be there when a link is clicked.
    onClosing: (close) => { close.accepted = true }

    readonly property var matchNames: [
        i18n("Host"), i18n("Domain"), i18n("URL prefix"), i18n("Regular expression")
    ]
    readonly property var actionNames: [i18n("Open"), i18n("Always ask"), i18n("Copy")]

    function targetLabel(id) {
        if (id === "") return i18n("(none)")
        for (let i = 0; i < settings.targets.length; ++i) {
            const t = settings.targets[i]
            // A profile's label already names the profile ("Firefox — Work").
            if (t.id === id) return t.label
        }
        // A rule can name a browser that is not installed here. Saying so beats
        // showing an empty cell that looks like the rule lost its target.
        return i18nc("a target id that is not installed", "%1 (not installed)", id)
    }

    pageStack.initialPage: Kirigami.ScrollablePage {
        title: i18nc("@title", "Lob")

        header: QQC2.ToolBar {
            visible: settings.lastError !== ""
            contentItem: RowLayout {
                Kirigami.Icon { source: "dialog-error" }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: settings.lastError
                }
            }
        }

        ColumnLayout {
            spacing: Kirigami.Units.largeSpacing

            // ---- Rules ----
            Kirigami.Heading {
                level: 2
                text: i18n("Rules")
            }

            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.7
                font: Kirigami.Theme.smallFont
                // Order is semantics, not decoration: someone reordering this
                // list is changing which rule decides a link.
                text: i18n("The first rule that matches decides, so order matters. Rules always beat remembered choices.")
            }

            Repeater {
                model: settings.rules
                delegate: Kirigami.AbstractCard {
                    id: ruleCard
                    // ComboBox.activated(int index) shadows the delegate's own
                    // index inside its handler, so the row is read from here.
                    readonly property int row: index
                    Layout.fillWidth: true
                    contentItem: ColumnLayout {
                        RowLayout {
                            Layout.fillWidth: true

                            QQC2.CheckBox {
                                checked: model.enabled
                                onToggled: settings.rules.setEnabled(index, checked)
                                QQC2.ToolTip.text: i18n("A disabled rule stays in the file and decides nothing")
                                QQC2.ToolTip.visible: hovered
                            }

                            QQC2.Label {
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                                opacity: model.enabled ? 1 : 0.5
                                text: model.description
                            }

                            QQC2.ToolButton {
                                icon.name: "go-up"
                                enabled: index > 0
                                onClicked: settings.rules.move(index, -1)
                                QQC2.ToolTip.text: i18n("Match this earlier")
                                QQC2.ToolTip.visible: hovered
                            }
                            QQC2.ToolButton {
                                icon.name: "go-down"
                                enabled: index < settings.rules.count - 1
                                onClicked: settings.rules.move(index, 1)
                                QQC2.ToolTip.text: i18n("Match this later")
                                QQC2.ToolTip.visible: hovered
                            }
                            QQC2.ToolButton {
                                icon.name: "edit-delete"
                                onClicked: settings.rules.remove(index)
                                QQC2.ToolTip.text: i18n("Delete this rule")
                                QQC2.ToolTip.visible: hovered
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Kirigami.Units.smallSpacing

                            QQC2.ComboBox {
                                model: root.matchNames
                                currentIndex: matchKind
                                onActivated: settings.rules.setMatchKind(ruleCard.row, currentIndex)
                            }
                            QQC2.TextField {
                                Layout.fillWidth: true
                                text: pattern
                                onEditingFinished: if (text !== pattern) settings.rules.setPattern(index, text)
                            }
                            QQC2.ComboBox {
                                model: root.actionNames
                                currentIndex: action
                                onActivated: settings.rules.setAction(ruleCard.row, currentIndex)
                            }
                            QQC2.Label {
                                visible: action === 0
                                text: root.targetLabel(targetId)
                                elide: Text.ElideRight
                                Layout.maximumWidth: Kirigami.Units.gridUnit * 12
                            }
                        }
                    }
                }
            }

            QQC2.Button {
                icon.name: "list-add"
                text: i18n("Add Rule…")
                onClicked: addSheet.open()
            }

            // ---- Remembered ----
            Kirigami.Heading {
                level: 2
                text: i18n("Remembered choices")
                visible: settings.memories.count > 0
            }

            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.7
                font: Kirigami.Theme.smallFont
                visible: settings.memories.count > 0
                // Not reorderable, and the reason is worth saying: these are
                // kept narrowest-first by whatever wrote them.
                text: i18n("Written by “remember” in the picker, narrowest first. Delete one to be asked again.")
            }

            Repeater {
                model: settings.memories
                delegate: Kirigami.AbstractCard {
                    Layout.fillWidth: true
                    contentItem: RowLayout {
                        QQC2.CheckBox {
                            checked: model.enabled
                            onToggled: settings.memories.setEnabled(index, checked)
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            opacity: model.enabled ? 1 : 0.5
                            text: model.description
                        }
                        QQC2.ToolButton {
                            icon.name: "edit-delete"
                            onClicked: settings.memories.remove(index)
                            QQC2.ToolTip.text: i18n("Forget this")
                            QQC2.ToolTip.visible: hovered
                        }
                    }
                }
            }

            // ---- Picker entries ----
            Kirigami.Heading {
                level: 2
                text: i18n("Browsers and applications")
            }

            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.7
                font: Kirigami.Theme.smallFont
                // Two things a tick box alone does not say: that the order is
                // also what the digit keys count, and that an unticked browser
                // is only out of sight -- a rule naming it still opens it.
                text: i18n("The picker lists what is ticked, in this order, and its number keys follow it. A rule can still open a browser that is not ticked. Applications that are not browsers stay off until ticked.")
            }

            Repeater {
                id: entryRepeater
                model: settings.pickerEntries
                delegate: RowLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing

                    QQC2.CheckBox {
                        checked: modelData.shown
                        onToggled: settings.setEntryShown(modelData.id, checked)
                        QQC2.ToolTip.text: i18n("Show in the picker")
                        QQC2.ToolTip.visible: hovered
                    }
                    Kirigami.Icon {
                        source: modelData.iconName
                        implicitWidth: Kirigami.Units.iconSizes.smallMedium
                        implicitHeight: Kirigami.Units.iconSizes.smallMedium
                        opacity: modelData.shown ? 1 : 0.5
                    }
                    QQC2.Label {
                        elide: Text.ElideRight
                        opacity: modelData.shown ? 1 : 0.5
                        text: modelData.label
                        Layout.maximumWidth: Kirigami.Units.gridUnit * 16
                    }
                    QQC2.Label {
                        // A row the user renamed still says what it is: "Work"
                        // alone does not tell which browser will open.
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        opacity: 0.6
                        font: Kirigami.Theme.smallFont
                        text: modelData.renamed ? modelData.defaultLabel : ""
                    }
                    QQC2.Label {
                        visible: !modelData.browser
                        opacity: 0.7
                        font: Kirigami.Theme.smallFont
                        text: i18nc("an application that can open links but is not a web browser", "not a browser")
                    }
                    QQC2.ToolButton {
                        icon.name: "edit-rename"
                        onClicked: renameSheet.edit(modelData)
                        QQC2.ToolTip.text: i18n("Rename in the picker")
                        QQC2.ToolTip.visible: hovered
                    }
                    QQC2.ToolButton {
                        icon.name: "go-up"
                        enabled: index > 0
                        onClicked: settings.moveEntry(modelData.id, -1)
                        QQC2.ToolTip.text: i18n("List this earlier")
                        QQC2.ToolTip.visible: hovered
                    }
                    QQC2.ToolButton {
                        icon.name: "go-down"
                        enabled: index < entryRepeater.count - 1
                        onClicked: settings.moveEntry(modelData.id, 1)
                        QQC2.ToolTip.text: i18n("List this later")
                        QQC2.ToolTip.visible: hovered
                    }
                    QQC2.ToolButton {
                        icon.name: "list-remove"
                        // Only what was added by hand can be removed. The rest
                        // is what the system reports, and is hidden instead.
                        enabled: modelData.added
                        opacity: modelData.added ? 1 : 0
                        onClicked: settings.removeApplication(modelData.storageId)
                        QQC2.ToolTip.text: i18n("Remove this application")
                        QQC2.ToolTip.visible: hovered && modelData.added
                    }
                }
            }

            QQC2.Button {
                icon.name: "list-add"
                text: i18n("Add Application…")
                onClicked: appSheet.open()
            }

            // ---- Behaviour ----
            Kirigami.Heading {
                level: 2
                text: i18n("Behaviour")
            }

            RowLayout {
                QQC2.Label { text: i18n("Hold bar:") }
                QQC2.SpinBox {
                    from: 0
                    to: 60000
                    stepSize: 100
                    value: settings.holdMs
                    onValueModified: settings.holdMs = value
                }
                QQC2.Label {
                    opacity: 0.7
                    text: settings.holdMs === 0
                        ? i18n("ms — zero opens immediately, with nothing to interrupt")
                        : i18n("ms before a decided link opens")
                }
            }

            QQC2.CheckBox {
                text: i18n("Strip tracking parameters from links")
                checked: settings.stripTracking
                onToggled: settings.stripTracking = checked
            }

            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.6
                font: Kirigami.Theme.smallFont
                text: i18n("Everything here is %1, which stays hand-editable.", settings.configPath())
            }
        }

        // Adding a rule is a form rather than a blank row, because the store
        // refuses an incomplete rule -- and it is right to: a rule with no
        // pattern matches nothing and says nothing about it.
        Kirigami.OverlaySheet {
            id: addSheet
            title: i18nc("@title:window", "Add Rule")

            property int kind: 0
            property int act: 0

            ColumnLayout {
                QQC2.ComboBox {
                    Layout.fillWidth: true
                    model: root.matchNames
                    currentIndex: addSheet.kind
                    onActivated: addSheet.kind = currentIndex
                }
                QQC2.TextField {
                    id: patternField
                    Layout.fillWidth: true
                    placeholderText: addSheet.kind === 2 ? "github.com/anthropics" : "example.com"
                }
                QQC2.ComboBox {
                    Layout.fillWidth: true
                    model: root.actionNames
                    currentIndex: addSheet.act
                    onActivated: addSheet.act = currentIndex
                }
                QQC2.ComboBox {
                    id: targetField
                    Layout.fillWidth: true
                    visible: addSheet.act === 0
                    model: settings.targets
                    textRole: "label"
                    valueRole: "id"
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    visible: settings.lastError !== ""
                    color: Kirigami.Theme.negativeTextColor
                    text: settings.lastError
                }
                QQC2.Button {
                    text: i18n("Add")
                    onClicked: {
                        const ok = settings.rules.appendRule(
                            patternField.text, addSheet.kind, addSheet.act,
                            addSheet.act === 0 ? targetField.currentValue : "", false)
                        // Only close on success: a refusal has something to say
                        // about the field, and closing would throw it away
                        // along with what was typed.
                        if (ok) {
                            patternField.text = ""
                            addSheet.close()
                        }
                    }
                }
            }
        }

        // A name of the user's own for one row. Only the label changes: rules
        // and memories name the target by its id, which stays put.
        Kirigami.OverlaySheet {
            id: renameSheet
            title: i18nc("@title:window", "Rename")

            property string targetId: ""
            property string defaultLabel: ""

            function edit(entry) {
                targetId = entry.id
                defaultLabel = entry.defaultLabel
                labelField.text = entry.label
                open()
            }
            function apply(text) {
                settings.setEntryLabel(targetId, text)
                close()
            }

            onOpened: {
                labelField.forceActiveFocus()
                labelField.selectAll()
            }

            ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                QQC2.Label {
                    Layout.fillWidth: true
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 22
                    wrapMode: Text.Wrap
                    opacity: 0.7
                    font: Kirigami.Theme.smallFont
                    text: i18n("Shown in the picker instead of “%1”. Rules keep working: they go by the target, not by its name.", renameSheet.defaultLabel)
                }
                QQC2.TextField {
                    id: labelField
                    Layout.fillWidth: true
                    placeholderText: renameSheet.defaultLabel
                    onAccepted: renameSheet.apply(text)
                }
                RowLayout {
                    QQC2.Button {
                        text: i18n("Rename")
                        onClicked: renameSheet.apply(labelField.text)
                    }
                    QQC2.Button {
                        text: i18n("Use Original Name")
                        onClicked: renameSheet.apply("")
                    }
                }
            }
        }

        // For an application the system does not report as a link handler: one
        // that never registered for https, or whose registration was removed
        // so it would stop turning up as a default browser.
        Kirigami.OverlaySheet {
            id: appSheet
            title: i18nc("@title:window", "Add Application")

            property var applications: []
            readonly property var matching: {
                const terms = appFilter.text.toLowerCase().split(" ").filter(term => term !== "")
                return applications.filter(app => terms.every(term =>
                    app.label.toLowerCase().includes(term) || app.id.toLowerCase().includes(term)))
            }

            // Asked for on opening, not held as a binding: the list is every
            // installed application that takes a link, and it is only worth
            // reading when someone is about to choose from it.
            onOpened: {
                appFilter.text = ""
                applications = settings.addableApplications()
                appFilter.forceActiveFocus()
            }

            ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    opacity: 0.7
                    font: Kirigami.Theme.smallFont
                    text: i18n("Any installed application that accepts links can be offered, whether or not it registers as a browser.")
                }
                Kirigami.SearchField {
                    id: appFilter
                    Layout.fillWidth: true
                }
                QQC2.ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 26
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 16

                    ListView {
                        clip: true
                        model: appSheet.matching

                        // An empty list with no word on it reads as a list
                        // that failed to load.
                        Kirigami.PlaceholderMessage {
                            anchors.centerIn: parent
                            width: parent.width - Kirigami.Units.gridUnit * 4
                            visible: parent.count === 0
                            text: i18n("No application matches")
                        }
                        delegate: QQC2.ItemDelegate {
                            width: ListView.view.width
                            icon.name: modelData.iconName
                            text: modelData.comment !== ""
                                ? i18nc("application name, then what kind of application it is", "%1 — %2", modelData.label, modelData.comment)
                                : modelData.label
                            onClicked: {
                                settings.addApplication(modelData.id)
                                appSheet.close()
                            }
                        }
                    }
                }
            }
        }
    }
}
