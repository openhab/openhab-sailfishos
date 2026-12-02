import QtQuick 2.0
import Sailfish.Silica 1.0
import "../base/utilities/ClickTarget.js" as ClickTarget

/**
 * History of the notifications from openHAB Cloud, newest first. Kept
 * locally (notificationHistory, C++), so it is also there offline.
 */
Page {
    id: notificationsPage
    allowedOrientations: Orientation.All

    // Entries that were unread when the page opened: stay highlighted while
    // the page is open, although opening marks everything as read.
    property var unreadAtOpen: []
    // Bumped every minute, so "5 minutes ago" stays right.
    property int clock: 0

    readonly property bool cloudOff: cloudNotifications.state === "off"

    function isNew(notificationId, read) {
        return !read || unreadAtOpen.indexOf(notificationId) >= 0
    }

    onStatusChanged: {
        if (status === PageStatus.Active) {
            unreadAtOpen = notificationHistory.unreadIds()
            notificationHistory.markAllRead()
        } else if (status === PageStatus.Deactivating) {
            // What came in while the page was open has been seen as well.
            notificationHistory.markAllRead()
        }
    }

    Connections {
        target: notificationHistory
        // New entries while the page is open: highlight them too.
        onCountChanged: {
            if (notificationsPage.status !== PageStatus.Active) return
            var ids = notificationHistory.unreadIds()
            if (ids.length === 0) return
            notificationsPage.unreadAtOpen = notificationsPage.unreadAtOpen.concat(ids)
            notificationHistory.markAllRead()
        }
    }

    Timer {
        interval: 60000
        repeat: true
        running: notificationsPage.status === PageStatus.Active && Qt.application.active
        onTriggered: notificationsPage.clock++
    }

    RemorsePopup { id: clearRemorse }

    SilicaListView {
        id: listView
        anchors.fill: parent
        model: notificationHistory

        header: PageHeader {
            title: qsTr("Notifications")
        }

        PullDownMenu {
            busy: cloudNotifications.busy

            MenuItem {
                text: qsTr("Clear history")
                enabled: listView.count > 0
                onClicked: clearRemorse.execute(qsTr("Clearing history"),
                                                function() { notificationHistory.clear() })
            }
            MenuItem {
                text: qsTr("Refresh")
                enabled: cloudNotifications.polling && !cloudNotifications.busy
                onClicked: cloudNotifications.refresh()
            }
        }

        ViewPlaceholder {
            enabled: listView.count === 0
            text: qsTr("No notifications")
            hintText: notificationsPage.cloudOff
                      ? qsTr("Set up openHAB Cloud as notification source in the settings.")
                      : qsTr("Messages of openHAB rules (sendNotification, sendBroadcastNotification) appear here.")
        }

        delegate: ListItem {
            id: entryItem

            property bool expanded: false
            readonly property bool fresh: notificationsPage.isNew(model.notificationId, model.read)
            readonly property bool hasTarget: ClickTarget.hasClickTarget(model.onClick)

            contentHeight: entryColumn.height + 2 * Theme.paddingMedium
            // Closed by hideNotification: kept, but greyed out.
            opacity: model.hidden ? Theme.opacityLow : 1.0

            // With an on-click target, tapping opens it (like the system
            // notification); the full text is then in the context menu.
            onClicked: {
                if (hasTarget) appWindow.openClickTarget(model.onClick)
                else expanded = !expanded
            }

            menu: ContextMenu {
                MenuItem {
                    visible: entryItem.hasTarget
                    text: entryItem.expanded ? qsTr("Show less") : qsTr("Show full text")
                    onClicked: entryItem.expanded = !entryItem.expanded
                }
                MenuItem {
                    text: qsTr("Remove")
                    onClicked: {
                        var id = model.notificationId
                        entryItem.remorseAction(qsTr("Removing"), function() {
                            notificationHistory.remove(id)
                        })
                    }
                }
            }

            // Marks unread entries like the unread dot in Sailfish mail.
            Rectangle {
                visible: entryItem.fresh
                width: Theme.paddingSmall
                height: titleLabel.height
                anchors {
                    left: parent.left
                    leftMargin: Theme.paddingSmall
                    top: entryColumn.top
                }
                radius: width / 2
                color: Theme.highlightColor
            }

            Column {
                id: entryColumn
                x: Theme.horizontalPageMargin
                y: Theme.paddingMedium
                width: parent.width - 2 * Theme.horizontalPageMargin
                spacing: Theme.paddingSmall / 2

                Item {
                    width: parent.width
                    height: titleLabel.height

                    Label {
                        id: titleLabel
                        anchors {
                            left: parent.left
                            right: timeLabel.left
                            rightMargin: Theme.paddingMedium
                        }
                        text: model.title !== "" ? model.title : "openHAB"
                        font.bold: true
                        truncationMode: TruncationMode.Fade
                        color: model.critical ? Theme.errorColor
                             : entryItem.highlighted || entryItem.fresh ? Theme.highlightColor
                             : Theme.primaryColor
                    }

                    Label {
                        id: timeLabel
                        anchors {
                            right: parent.right
                            baseline: titleLabel.baseline
                        }
                        text: {
                            notificationsPage.clock    // re-evaluated every minute
                            return model.created ? Format.formatDate(model.created, Formatter.DurationElapsed)
                                                 : ""
                        }
                        font.pixelSize: Theme.fontSizeExtraSmall
                        color: entryItem.highlighted ? Theme.secondaryHighlightColor
                                                     : Theme.secondaryColor
                    }
                }

                Label {
                    width: parent.width
                    text: model.message
                    wrapMode: Text.Wrap
                    maximumLineCount: entryItem.expanded ? 1000 : 3
                    elide: Text.ElideRight
                    font.pixelSize: Theme.fontSizeSmall
                    color: entryItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                }

                Label {
                    width: parent.width
                    visible: text !== ""
                    text: {
                        var parts = []
                        if (model.tag !== "") parts.push(model.tag)
                        if (model.hidden) parts.push(qsTr("closed"))
                        return parts.join(" · ")
                    }
                    font.pixelSize: Theme.fontSizeExtraSmall
                    truncationMode: TruncationMode.Fade
                    color: entryItem.highlighted ? Theme.secondaryHighlightColor
                                                 : Theme.secondaryColor
                }
            }
        }

        VerticalScrollDecorator {}
    }

    // Shortcut to the settings when there is no source yet.
    Button {
        visible: listView.count === 0 && notificationsPage.cloudOff
        anchors {
            horizontalCenter: parent.horizontalCenter
            bottom: parent.bottom
            bottomMargin: Theme.itemSizeLarge
        }
        text: qsTr("Settings")
        onClicked: pageStack.animatorReplace(Qt.resolvedUrl("SettingsPage.qml"))
    }
}
