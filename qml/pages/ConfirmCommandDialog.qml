import QtQuick 2.0
import Sailfish.Silica 1.0

// Asks before a sitemap command is sent (sitemap parameter confirmCmd,
// openHAB 5.3 and later). The server decides whether a widget needs
// confirmation and sends the text to show as commandConfirmMessage.
Dialog {
    id: confirmDialog
    allowedOrientations: Orientation.All

    property string message: ""
    property string widgetLabel: ""
    // What will be sent, as shown to the user (mapping label or raw command)
    property string commandText: ""

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: contentColumn.height

        Column {
            id: contentColumn
            width: parent.width
            spacing: Theme.paddingLarge

            DialogHeader {
                acceptText: qsTr("Send")
                cancelText: qsTr("Cancel")
                title: confirmDialog.widgetLabel
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                text: confirmDialog.message
                color: Theme.highlightColor
                font.pixelSize: Theme.fontSizeLarge
                wrapMode: Text.Wrap
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: confirmDialog.commandText !== ""
                text: qsTr("Command: %1").arg(confirmDialog.commandText)
                color: Theme.secondaryColor
                font.pixelSize: Theme.fontSizeSmall
                wrapMode: Text.Wrap
            }
        }

        VerticalScrollDecorator {}
    }
}
