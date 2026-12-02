import QtQuick 2.0
import Sailfish.Silica 1.0
import Sailfish.WebView 1.0
import "../base"

Page {
    id: mainUiPage
    allowedOrientations: Orientation.All

    Settings { id: settings }

    // Path inside the Main UI to open, e.g. "/page/windows" (on-click of a
    // cloud notification). Empty: the start page.
    property string startPath: ""

    // Address the WebView was last pointed at (server part, without path).
    property string _loadedUrl: ""
    // Login prompts answered for the current load. Capped, so wrong
    // credentials do not end in a loop of rejected logins.
    property int _authAnswers: 0
    readonly property int _maxAuthAnswers: 3

    function loadMainUi() {
        _loadedUrl = connection.mainUiUrl
        _authAnswers = 0
        var base = connection.mainUiUrl
        while (startPath !== "" && base.charAt(base.length - 1) === "/") {
            base = base.substring(0, base.length - 1)
        }
        webView.url = base + startPath
    }

    function hostOf(url) {
        var match = /^[a-z]+:\/\/([^\/:]+)/i.exec(url || "")
        return match ? match[1].toLowerCase() : (url || "").toLowerCase()
    }

    // Answer the login prompt of the Main UI server (the cloud's proxy host
    // asks for Basic auth) with the credentials of the active connection,
    // instead of showing the WebView's login dialog.
    Component {
        id: autoAuthPopup
        Item {
            id: autoAuth
            // Set by the WebView's popup opener.
            property string hostname: ""
            property string realm: ""
            // Read by the popup opener on accepted().
            property string usernameValue: ""
            property string passwordValue: ""
            property bool rememberValue: false
            signal accepted
            signal rejected

            // The opener connects to accepted/rejected only after creating
            // this item, so answer on the next event loop turn.
            Timer {
                running: true
                interval: 0
                onTriggered: {
                    // The opener does not always pass the hostname (empty on
                    // SFOS 4.5); then the page shown must be the Main UI.
                    var host = mainUiPage.hostOf(autoAuth.hostname !== ""
                                                 ? autoAuth.hostname
                                                 : webView.url.toString())
                    var ours = host !== "" && host === mainUiPage.hostOf(mainUiPage._loadedUrl)
                    if (ours && connection.username !== "" && connection.password !== ""
                            && mainUiPage._authAnswers < mainUiPage._maxAuthAnswers) {
                        mainUiPage._authAnswers++
                        console.log("[MainUiPage] answering login prompt for " + host)
                        autoAuth.usernameValue = connection.username
                        autoAuth.passwordValue = connection.password
                        autoAuth.accepted()
                    } else {
                        console.log("[MainUiPage] login prompt for " + host + " not answered")
                        autoAuth.rejected()
                    }
                }
            }
        }
    }

    Component.onCompleted: {
        console.log("[MainUiPage] loaded")
        settings.lastVisitedPage = "MainUiPage"
        // Replaces the WebView's login dialog (Sailfish.WebView popups).
        if (webView.popupProvider) {
            webView.popupProvider.authPopup = autoAuthPopup
        } else {
            console.log("[MainUiPage] WebView has no popupProvider, login dialog stays")
        }
    }

    onStatusChanged: {
        if (status === PageStatus.Active) {
            if (_loadedUrl !== connection.mainUiUrl) loadMainUi()
            webView.active = true
        } else if (status === PageStatus.Deactivating) {
            webView.active = false
        }
    }

    // Toolbar header with navigation icons
    Item {
        id: toolbar
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        // Top spacer keeps the title and menu button clear of the
        // status bar / notch in portrait (landscape is inset by the OS).
        height: Theme.itemSizeMedium + notchSpacer
        readonly property real notchSpacer: mainUiPage.isPortrait ? Theme.itemSizeSmall / 2 : 0

        // Background spans spacer and bar so the notch area matches the bar
        Rectangle {
            anchors.fill: parent
            color: Theme.rgba(Theme.highlightBackgroundColor, 0.15)
        }

        Label {
            id: titleLabel
            text: qsTr("openHAB Main UI")
            color: Theme.highlightColor
            font.pixelSize: Theme.fontSizeLarge
            anchors {
                verticalCenter: parent.verticalCenter
                verticalCenterOffset: toolbar.notchSpacer / 2
                left: parent.left
                leftMargin: Theme.horizontalPageMargin
                right: menuButton.left
                rightMargin: Theme.paddingMedium
            }
            horizontalAlignment: Text.AlignLeft
            truncationMode: TruncationMode.Fade
        }

        // Sitemap/Navigation menu button
        IconButton {
            id: menuButton
            icon.source: "image://theme/icon-m-menu"
            anchors {
                verticalCenter: parent.verticalCenter
                verticalCenterOffset: toolbar.notchSpacer / 2
                right: parent.right
                rightMargin: Theme.horizontalPageMargin
            }
            onClicked: {
                var page = pageStack.animatorPush(Qt.resolvedUrl("SitemapSelectionPage.qml"))
                page.pageCompleted.connect(function(selPage) {
                    selPage.sitemapSelected.connect(function(name, label) {
                        settings.lastVisitedPage = name
                        console.log("[MainUiPage] Sitemap selected: " + settings.lastVisitedPage)
                        // Replace the whole stack (see SitemapSelectionPage):
                        // the MainUI with its WebView must not stay below.
                        pageStack.replaceAbove(null, Qt.resolvedUrl("SitemapPage.qml"), {
                            "sitemapName": name,
                            "pageTitle": label
                        })
                    })
                })
            }
        }
    }

    WebView {
        id: webView
        x: 0
        y: toolbar.height
        width: mainUiPage.width
        height: mainUiPage.height - toolbar.height
        active: false
    }

    // Local to remote switch while the Main UI is open: the old address is
    // usually unreachable now, so load the page from the new one.
    Connections {
        target: connection
        onActiveChanged: {
            if (connection.type === "none") return
            if (mainUiPage.status === PageStatus.Active
                    && mainUiPage._loadedUrl !== connection.mainUiUrl) {
                mainUiPage.loadMainUi()
            }
        }
    }
}
