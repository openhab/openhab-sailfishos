import QtQuick 2.0
import Sailfish.Silica 1.0

// One line of a status list: "Label: value", the value colored by its state for Settings-Page, Section Notifications
Item {
    id: row

    property alias label: labelText.text
    property alias value: valueText.text
    property bool ok: true

    width: parent ? parent.width : 0
    height: Math.max(labelText.height, valueText.height) + Theme.paddingSmall

    Label {
        id: labelText
        x: Theme.horizontalPageMargin
        // Fixed share, so the values of several rows line up.
        width: (row.width - 2 * Theme.horizontalPageMargin) * 0.4
        font.pixelSize: Theme.fontSizeSmall
        color: Theme.secondaryColor
        wrapMode: Text.Wrap
    }

    Label {
        id: valueText
        anchors {
            left: labelText.right
            leftMargin: Theme.paddingMedium
            right: parent.right
            rightMargin: Theme.horizontalPageMargin
        }
        font.pixelSize: Theme.fontSizeSmall
        color: row.ok ? Theme.secondaryHighlightColor : Theme.errorColor
        wrapMode: Text.Wrap
    }
}
