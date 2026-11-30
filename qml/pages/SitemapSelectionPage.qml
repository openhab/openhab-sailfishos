import QtQuick 2.0
import Sailfish.Silica 1.0
import "../base"
import "../base/utilities/SseEvents.js" as SseEvents

Page {
    id: sitemapSelectionPage
    allowedOrientations: Orientation.All

    signal sitemapSelected(string name, string label)

    property var sitemapModel: availableSitemapModel

    // Own instance, like SitemapPage and CoverPage do, so the demo-mode check
    // on the NFC entry does not depend on id lookup across components.
    Settings { id: settings }

    SilicaFlickable {
        id: flickableSelectionPage
        anchors.fill: parent
        contentHeight: contentColumn.height

        Column {
            id: contentColumn
            width: parent.width

            PageHeader {
                title: qsTr("Navigation")
                // Which server the app talks to -- only shown once a remote
                // server is set up, otherwise it is always the local one.
                description: connection.remoteConfigured ? settings.connectionStatusText() : ""
            }

            // ── Main ────────────────────────────────────
            SectionHeader {
                text: qsTr("Main")
            }

            ListItem {
                id: homeItem
                contentHeight: Theme.itemSizeMedium

                onClicked: {
                    SseEvents.stopSSE(sseManager)
                    pageStack.replaceAbove(null, Qt.resolvedUrl("MainUiPage.qml"))
                }

                Row {
                    anchors {
                        fill: parent
                        leftMargin: Theme.horizontalPageMargin
                        rightMargin: Theme.horizontalPageMargin
                    }
                    spacing: Theme.paddingMedium

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        source: "image://theme/icon-m-home"
                        color: homeItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Home")
                        color: homeItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                        font.pixelSize: Theme.fontSizeMedium
                    }
                }
            }

            // ── Sitemaps ────────────────────────────────
            SectionHeader {
                text: qsTr("Sitemaps")
                visible: sitemapModel.count > 0
            }

            Repeater {
                model: sitemapModel

                ListItem {
                    id: sitemapItem
                    contentHeight: Theme.itemSizeMedium

                    onClicked: {
                        sitemapSelectionPage.sitemapSelected(model.name, model.label || model.name)
                        //pageStack.pop()
                    }

                    Row {
                        anchors {
                            fill: parent
                            leftMargin: Theme.horizontalPageMargin
                            rightMargin: Theme.horizontalPageMargin
                        }
                        spacing: Theme.paddingMedium

                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            source: "image://theme/icon-m-levels"
                            color: sitemapItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                        }

                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: model.label || model.name
                            color: sitemapItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                            font.pixelSize: Theme.fontSizeMedium
                            truncationMode: TruncationMode.Fade
                        }
                    }
                }
            }

            // ── NFC ─────────────────────────────────────
            SectionHeader {
                text: qsTr("NFC")
            }

            ListItem {
                id: nfcItem
                contentHeight: Theme.itemSizeMedium
                // Greyed out without a reader and in demo mode: a tag pointing
                // at demo.openhab.org items would be worthless.
                enabled: nfcManager.available && !settings.demoMode

                onClicked: {
                    SseEvents.stopSSE(sseManager)
                    pageStack.animatorReplace(Qt.resolvedUrl("NfcPage.qml"))
                }

                Row {
                    anchors {
                        fill: parent
                        leftMargin: Theme.horizontalPageMargin
                        rightMargin: Theme.horizontalPageMargin
                    }
                    spacing: Theme.paddingMedium

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        source: "image://theme/icon-m-nfc"
                        opacity: nfcItem.enabled ? 1.0 : Theme.opacityLow
                        color: nfcItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                    }

                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - Theme.iconSizeMedium - Theme.paddingMedium

                        Label {
                            width: parent.width
                            text: qsTr("Write NFC Tag")
                            color: nfcItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                            opacity: nfcItem.enabled ? 1.0 : Theme.opacityLow
                            font.pixelSize: Theme.fontSizeMedium
                            truncationMode: TruncationMode.Fade
                        }

                        Label {
                            width: parent.width
                            visible: !nfcItem.enabled
                            text: !nfcManager.available
                                  ? qsTr("No NFC reader on this device")
                                  : qsTr("Not available in demo mode")
                            color: Theme.secondaryColor
                            font.pixelSize: Theme.fontSizeExtraSmall
                            truncationMode: TruncationMode.Fade
                        }
                    }
                }
            }

            // ── System ──────────────────────────────────
            SectionHeader {
                text: qsTr("System")
            }

            ListItem {
                id: notificationsItem
                contentHeight: Theme.itemSizeMedium

                onClicked: pageStack.animatorReplace(Qt.resolvedUrl("NotificationsPage.qml"))

                Row {
                    anchors {
                        fill: parent
                        leftMargin: Theme.horizontalPageMargin
                        rightMargin: Theme.horizontalPageMargin + (unreadLabel.visible
                                     ? unreadLabel.width + Theme.paddingMedium : 0)
                    }
                    spacing: Theme.paddingMedium

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        source: "image://theme/icon-m-notifications"
                        color: notificationsItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Notifications")
                        color: notificationsItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                        font.pixelSize: Theme.fontSizeMedium
                    }
                }

                // Unread entries in the history.
                Label {
                    id: unreadLabel
                    anchors {
                        right: parent.right
                        rightMargin: Theme.horizontalPageMargin
                        verticalCenter: parent.verticalCenter
                    }
                    visible: notificationHistory.unreadCount > 0
                    text: notificationHistory.unreadCount
                    color: Theme.highlightColor
                    font.pixelSize: Theme.fontSizeLarge
                }
            }

            ListItem {
                id: settingsItem
                contentHeight: Theme.itemSizeMedium

                onClicked: pageStack.animatorReplace(Qt.resolvedUrl("SettingsPage.qml"))

                Row {
                    anchors {
                        fill: parent
                        leftMargin: Theme.horizontalPageMargin
                        rightMargin: Theme.horizontalPageMargin
                    }
                    spacing: Theme.paddingMedium

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        source: "image://theme/icon-m-setting"
                        color: settingsItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Settings")
                        color: settingsItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                        font.pixelSize: Theme.fontSizeMedium
                    }
                }
            }

            ListItem {
                id: refreshItem
                contentHeight: Theme.itemSizeMedium

                onClicked: appWindow.loadAvailableSitemaps()

                Row {
                    anchors {
                        fill: parent
                        leftMargin: Theme.horizontalPageMargin
                        rightMargin: Theme.horizontalPageMargin
                    }
                    spacing: Theme.paddingMedium

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        source: "image://theme/icon-m-refresh"
                        color: refreshItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Refresh Sitemaps")
                        color: refreshItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                        font.pixelSize: Theme.fontSizeMedium
                    }
                }
            }

            // Bottom spacer
            Item {
                width: 1
                height: Theme.paddingLarge
            }
        }

        VerticalScrollDecorator {}
    }
}

