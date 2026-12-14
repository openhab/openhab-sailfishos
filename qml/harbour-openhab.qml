import QtQuick 2.0
import Sailfish.Silica 1.0
import Nemo.KeepAlive 1.2
import Nemo.DBus 2.0
import "pages"
import "base"
import "components"
import "base/utilities/SitemapLoader.js" as SitemapLoader
import "base/utilities/NfcUri.js" as NfcUri
import "base/utilities/OpenHabApi.js" as OpenHabApi
import "base/utilities/ClickTarget.js" as ClickTarget

ApplicationWindow {
    id: appWindow

    Settings { id: settings }

    // Single instance, reachable from everywhere -- same idea as `settings`.
    NotificationManager { id: notificationManager }

    ListModel {
        id: availableSitemapModel
    }

    function loadAvailableSitemaps() {
        SitemapLoader.loadAvailableSitemaps(
            connection.baseUrl, availableSitemapModel,
            undefined, undefined,
            connection.username, connection.password
        )
    }

    // ════════════════════════════════════════════════
    //  Connection (local / remote via openHAB Cloud)
    // ════════════════════════════════════════════════

    /** Hands the stored settings to ConnectionManager (C++). */
    function syncConnection() {
        connection.configure(
            settings.normalizeUrl(settings.base_url),
            settings.username_local,
            settings.decodePassword(settings.password_local),
            // Demo mode stays local-only.
            settings.remote_enabled && !settings.demoMode,
            settings.normalizeUrl(settings.remote_url),
            settings.username_remote,
            settings.decodePassword(settings.password_remote))
    }

    Connections {
        target: settings
        onBase_urlChanged: syncConnection()
        onUsername_localChanged: syncConnection()
        onPassword_localChanged: syncConnection()
        onRemote_enabledChanged: syncConnection()
        onRemote_urlChanged: syncConnection()
        onUsername_remoteChanged: syncConnection()
        onPassword_remoteChanged: syncConnection()
        onDemoModeChanged: syncConnection()
    }

    // ════════════════════════════════════════════════
    //  Notifications from openHAB Cloud
    // ════════════════════════════════════════════════

    /** Hands the stored settings to NotificationPoller (C++). */
    function syncNotifications() {
        if (settings.notificationSource() === "unifiedpush") {
            // The add-on runs on the openHAB server: the connection in use,
            // local or through the cloud.
            cloudNotifications.configureUnifiedPush(
                !settings.demoMode,
                connection.type === "none" ? "" : connection.baseUrl,
                connection.username,
                connection.password,
                settings.decodePassword(settings.unifiedpush_token),
                settings.normalizeUrl(settings.base_url))
            return
        }
        cloudNotifications.configure(
            settings.notificationSource() === "cloud" && settings.remote_enabled
                && !settings.demoMode,
            // Always the cloud, also while connected locally.
            settings.normalizeUrl(settings.remote_url),
            settings.username_remote,
            settings.decodePassword(settings.password_remote))
    }

    /** New cloud entries, oldest first (a hide may close an earlier one). */
    function showCloudNotifications(messages) {
        for (var i = 0; i < messages.length; i++) {
            var m = messages[i]
            if (m.type === "hideNotification") {
                notificationManager.close(m.referenceId, m.tag)
                continue
            }
            notificationManager.notify(
                m.title !== "" ? m.title : "openHAB", m.message, false, {
                    "urgency": m.critical ? "critical" : "normal",
                    "referenceId": m.referenceId,
                    "tag": m.tag,
                    "onClick": ClickTarget.hasClickTarget(m.onClick) ? m.onClick : "",
                    "alert": true
                })
        }
    }

    /**
     * Opens the on-click target of a cloud notification: sitemap page,
     * Main UI page or web page. Without a usable target only the app comes up.
     */
    function openClickTarget(onClick) {
        var target = ClickTarget.parseClickTarget(onClick)
        console.log("[App] open click target: " + target.kind)
        switch (target.kind) {
        case "url":
            Qt.openUrlExternally(target.url)
            break
        case "sitemap":
            appWindow.activate()
            openSitemapPath(target.path, target.rootSitemap)
            break
        case "mainui":
            appWindow.activate()
            settings.lastVisitedPage = "MainUiPage"
            pageStack.replaceAbove(null, Qt.resolvedUrl("pages/MainUiPage.qml"),
                                   { "startPath": target.path })
            break
        default:
            appWindow.activate()
        }
    }

    Connections {
        target: settings
        onNotification_sourceChanged: syncNotifications()
        onOpenhab_cloud_serviceChanged: syncNotifications()
        onRemote_enabledChanged: syncNotifications()
        onRemote_urlChanged: syncNotifications()
        onUsername_remoteChanged: syncNotifications()
        onPassword_remoteChanged: syncNotifications()
        onDemoModeChanged: syncNotifications()
        onUnifiedpush_tokenChanged: syncNotifications()
        onBase_urlChanged: syncNotifications()
    }

    // The add-on source follows the connection (local / remote / none).
    Connections {
        target: connection
        onActiveChanged: syncNotifications()
    }

    Connections {
        target: cloudNotifications
        onNotificationsReceived: showCloudNotifications(messages)
        onPollFinished: if (notificationJob.running) notificationJob.finished()
    }

    Connections {
        target: notificationManager
        onNotificationClicked: appWindow.activate()
    }

    // Target of the notifications' default action (tap). The bus name is
    // the one Sailjail grants the app (OrganizationName.ApplicationName).
    DBusAdaptor {
        service: "org.openhab.harbour-openhab"
        path: "/org/openhab/harbouropenhab"
        iface: "org.openhab.harbouropenhab"
        xml: '  <interface name="org.openhab.harbouropenhab">' +
             '    <method name="activate"/>' +
             '    <method name="openTarget">' +
             '      <arg name="onClick" type="s" direction="in"/>' +
             '    </method>' +
             '  </interface>'

        function activate() {
            console.log("[App] notification tapped")
            appWindow.activate()
        }

        // Tap on a cloud notification with an on-click target.
        function openTarget(onClick) {
            console.log("[App] notification tapped, on-click: " + onClick)
            appWindow.openClickTarget(onClick)
        }
    }

    // Battery state from mce: below CloudConfig's threshold and not charging,
    // or with power saving on, the poller slows down.
    QtObject {
        id: battery
        property int level: -1          // percent, -1 = unknown
        property bool charging: false
        property bool powerSave: false
        readonly property bool saving: powerSave
                || (level >= 0 && level < cloudNotifications.lowBatteryPercent && !charging)
        onSavingChanged: cloudNotifications.batterySaving = saving
    }

    DBusInterface {
        id: mceRequest
        bus: DBus.SystemBus
        service: "com.nokia.mce"
        path: "/com/nokia/mce/request"
        iface: "com.nokia.mce.request"

        function readAll() {
            typedCall("get_battery_level", [],
                      function(level) { battery.level = level },
                      function() { console.warn("[App] mce: battery level not readable") })
            typedCall("get_charger_state", [],
                      function(state) { battery.charging = state === "on" },
                      function() { console.warn("[App] mce: charger state not readable") })
            typedCall("get_psm_state", [],
                      function(active) { battery.powerSave = active },
                      function() { console.warn("[App] mce: power saving state not readable") })
        }
    }

    DBusInterface {
        bus: DBus.SystemBus
        service: "com.nokia.mce"
        path: "/com/nokia/mce/signal"
        iface: "com.nokia.mce.signal"
        signalsEnabled: true

        function battery_level_ind(level) { battery.level = level }
        function charger_state_ind(state) { battery.charging = state === "on" }
        function psm_state_ind(active) { battery.powerSave = active }
    }

    // Keeps polling with the display off and wakes the device for it, as
    // long as the app runs (also as cover only).
    BackgroundJob {
        id: notificationJob
        enabled: cloudNotifications.scheduled
        frequency: BackgroundJob.Range
        // Seconds. The system may bundle the wakeup with others in this range.
        minimumWait: cloudNotifications.intervalSec
        maximumWait: cloudNotifications.intervalSec + 5
        onTriggered: {
            console.log("[App] notification poll (background job)")
            cloudNotifications.pollNow()
        }
    }

    Connections {
        target: connection
        // Switching between local and remote: the sitemap list may differ
        // in URLs only, but reload it so nothing points at the old server.
        // Pages refresh themselves (SitemapPage, MainUiPage, CoverPage).
        onActiveChanged: {
            if (!_ready) return
            console.log("[App] connection now " + connection.type + ": " + connection.baseUrl)
            // Nothing reachable: keep what is shown, it reloads once a
            // server is back.
            if (connection.type === "none") return
            loadAvailableSitemaps()
        }
    }

    // Coming back to the foreground: the network may have changed meanwhile
    // (left home Wi-Fi), so check again which connection to use.
    Connections {
        target: Qt.application
        onStateChanged: {
            var active = Qt.application.state === Qt.ApplicationActive
            connection.setForeground(active)
            if (active) {
                connection.refresh()
                cloudNotifications.pollNow()
            }
        }
    }

    // Track whether sitemaps were already loaded by a base_url change
    property bool _sitemapsLoaded: false

    // Guard: ignore base_url changes during initial property loading
    property bool _ready: false

    // Reload sitemaps and navigate to MainUI when base_url changes
    Connections {
        target: settings
        onBase_urlChanged: {
            // Update the connection first, so the reload below already goes
            // to the new server.
            syncConnection()
            if (!_ready) return
            console.log("[App] base_url changed to: " + settings.base_url + ", reloading sitemaps...")

            // Reset last visited page so the app doesn't try to load
            // an old sitemap that may not exist on the new server
            settings.lastVisitedPage = "MainUiPage"

            // Clear old sitemaps and load new ones
            availableSitemapModel.clear()
            loadAvailableSitemaps()
            _sitemapsLoaded = true

            // Delay navigation so the SettingsPage dialog-close animation
            // can finish first; avoids "cannot push while transition is in progress"
            _navigateToMainTimer.restart()
        }
    }

    Timer {
        id: _navigateToMainTimer
        interval: 600
        repeat: false
        onTriggered: {
            if (pageStack.busy) {
                // Page transition still running – try again shortly
                console.log("[App] PageStack busy, retrying navigation...")
                _navigateToMainTimer.restart()
                return
            }
            console.log("[App] Navigating to MainUiPage after base_url change")
            pageStack.clear()
            pageStack.push(mainUiPageComponent)
        }
    }

    initialPage: {
        if (settings.lastVisitedPage === "Sitemap") {
            return mainUiPageComponent
        }
        else if (settings.lastVisitedPage === "MainUiPage") {
            return mainUiPageComponent
        }
        else if (settings.lastVisitedPage !== "") {
            return sitemapPageComponent
        }
        else {
            return mainUiPageComponent
        }
    }

    // ════════════════════════════════════════════════
    //  NFC
    // ════════════════════════════════════════════════

    /**
     * Static per-type command table. Loaded once here because both the
     * NFC page and the sitemap context menu need it.
     *
     * Shipped as a plain file rather than inside ressources.qrc so it stays
     * adjustable on the device; a missing or broken file must therefore never
     * break the feature -- the command selection then falls back to free text.
     */
    property var nfcStaticCommands: ({})
    property var nfcReadOnlyTypes: []
    property bool nfcCommandTableLoaded: false

    function loadNfcCommandTable() {
        var xhr = new XMLHttpRequest()
        xhr.open("GET", Qt.resolvedUrl("base/data/item-commands.json"))
        xhr.onreadystatechange = function() {
            if (xhr.readyState !== XMLHttpRequest.DONE) return
            try {
                var json = JSON.parse(xhr.responseText)
                appWindow.nfcStaticCommands = json.commands || {}
                appWindow.nfcReadOnlyTypes = json.readOnlyTypes || []
            } catch (e) {
                console.warn("[NFC] item-commands.json unusable: " + e
                             + " - falling back to free text input")
                appWindow.nfcStaticCommands = {}
                appWindow.nfcReadOnlyTypes = []
            }
            appWindow.nfcCommandTableLoaded = true
        }
        xhr.send()
    }

    /**
     * Listening is tied to the settings switch alone -- deliberately NOT to
     * Qt.application.state. That means tags also work while the app is
     * only in the cover or fully in the background, which is what makes the
     * default-off switch the single brake the user has.
     */
    function syncNfcListening() {
        var shouldListen = nfcManager.available
                && settings.nfcEnabled
                && !settings.demoMode
        if (shouldListen && !nfcManager.listening) {
            console.log("[NFC] start listening")
            nfcManager.startListening()
        } else if (!shouldListen && nfcManager.listening) {
            console.log("[NFC] stop listening")
            nfcManager.stopListening()
        }
    }

    Connections {
        target: settings
        onNfcEnabledChanged: syncNfcListening()
        onDemoModeChanged: syncNfcListening()
    }

    Connections {
        target: nfcManager
        onAvailableChanged: syncNfcListening()
        onTagRead: appWindow.handleNfcTag(uri)
    }

    /** Entry point of the read path. `uri` is the raw openhab:// URI. */
    function handleNfcTag(uri) {
        var tag = NfcUri.parse(uri)
        if (!tag.valid) {
            // A foreign or unusable tag is ignored without bothering the user.
            // Device-id tags land here too: their state is a placeholder that
            // must never be sent.
            console.log("[Nfc] ignoring tag: " + tag.reason + " (" + uri + ")")
            return
        }
        if (tag.kind === "item") {
            _nfcRunItemCommand(tag)
        } else if (tag.kind === "sitemap") {
            openSitemapPath(tag.path, tag.rootSitemap)
        }
    }

    /**
     * What the notification calls the command. Only the server is trusted
     * here: the tag's `l` and `m` are free text, so a crafted tag could
     * claim "Kitchen Light → ON" while switching something else entirely.
     */
    function _nfcCommandLabel(item, command) {
        var lists = [
            item.commandDescription && item.commandDescription.commandOptions,
            item.stateDescription && item.stateDescription.options
        ]
        for (var l = 0; l < lists.length; l++) {
            var options = lists[l] || []
            for (var i = 0; i < options.length; i++) {
                var option = options[i]
                var value = option.command !== undefined ? option.command : option.value
                if (value === command && option.label) {
                    return option.label
                }
            }
        }
        return command
    }

    function _nfcRunItemCommand(tag) {
        // Check the item exists before sending, so a tag from another server
        // produces a clear message instead of a silent no-op.
        OpenHabApi.fetchItem(settings.apiConfig(), tag.item,
            function(item) {
                var name = item.label && item.label !== "" ? item.label : tag.item
                var shown = _nfcCommandLabel(item, tag.command)
                OpenHabApi.sendCommand(settings.apiConfig(), tag.item, tag.command,
                    function() {
                        // "sent", not "executed": a 200 only means openHAB
                        // accepted the command, not that the device reacted.
                        notificationManager.notifySuccess(
                            name + " → " + shown,
                            qsTr("Command sent to openHAB"))
                    },
                    function(error) {
                        notificationManager.notifyError(
                            qsTr("Command failed"),
                            name + " → " + shown + ": " + _nfcErrorText(error))
                    })
            },
            function(error) {
                notificationManager.notifyError(
                    qsTr("Command failed"),
                    error.kind === "notFound"
                        ? qsTr("Item \"%1\" does not exist on this server.").arg(tag.item)
                        : _nfcErrorText(error))
            })
    }

    /**
     * Opens a sitemap page, `path` as behind /rest/sitemaps ("/demo" or
     * "/demo/0100"). Used by NFC tags and notification on-click targets.
     */
    function openSitemapPath(path, rootSitemap) {
        OpenHabApi.checkSitemapPath(settings.apiConfig(), path,
            function() {
                var isSub = NfcUri.isSubPagePath(path)
                // Navigate to whatever the tag points at, but persist only the
                // root sitemap: a subpage in lastVisitedPage would make every
                // cold start land there, permanently without SSE.
                var target = isSub
                        ? connection.baseUrl + "/rest/sitemaps" + path
                        : rootSitemap
                settings.lastVisitedPage = rootSitemap

                // A sitemap tag says "show me this page", so bring the window
                // up front -- otherwise the navigation happens invisibly behind
                // the cover. Item tags deliberately do NOT do this: firing a
                // command should not steal the foreground.
                appWindow.activate()

                // For a subpage, put the root sitemap underneath so "back"
                // leads to it; the root page also owns the SSE connection.
                pageStack.clear()
                if (isSub) {
                    pageStack.push(Qt.resolvedUrl("pages/SitemapPage.qml"),
                                   { "sitemapName": rootSitemap },
                                   PageStackAction.Immediate)
                }
                pageStack.push(Qt.resolvedUrl("pages/SitemapPage.qml"),
                               { "sitemapName": target })
            },
            function(error) {
                notificationManager.notifyError(
                    qsTr("Sitemap not opened"),
                    error.kind === "notFound"
                        ? qsTr("This sitemap does not exist on this server.")
                        : _nfcErrorText(error))
            })
    }

    /** Turns an OpenHabApi error object into a translated sentence. */
    function _nfcErrorText(error) {
        switch (error.kind) {
        case "network":      return qsTr("Server not reachable.")
        case "unauthorized": return qsTr("Not authorized. Check user name and password.")
        case "notFound":     return qsTr("Not found on this server.")
        case "server":       return qsTr("The server reported an error (%1).").arg(error.status)
        default:             return qsTr("Request failed (%1).").arg(error.status)
        }
    }

    Component.onCompleted: {
        console.log("[Start] settings.demoMode = " + settings.demoMode)
        console.log("[Start] settings.lastVisitedPage = " + settings.lastVisitedPage)
        syncConnection()
        syncNotifications()
        mceRequest.readAll()
        if (!_sitemapsLoaded) {
            loadAvailableSitemaps()
        }
        _ready = true
        loadNfcCommandTable()
        syncNfcListening()
    }

    cover: Qt.resolvedUrl("cover/CoverPage.qml")
    allowedOrientations: defaultAllowedOrientations

    Component {
        id: mainUiPageComponent
        MainUiPage {}
    }

    Component {
        id: settingsPageComponent
        SettingsPage {}
    }

    Component {
        id: sitemapPageComponent
        SitemapPage {
            sitemapName: settings.lastVisitedPage
        }
    }
}
