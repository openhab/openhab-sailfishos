import QtQuick 2.0
import Nemo.Configuration 1.0

ConfigurationGroup {
    id: openHAB

    path: "/apps/harbour-openhab"

    property bool demoMode: true
    property string lastVisitedPage: ""
    property string base_url: "https://demo.openhab.org"

    // "Detect NFC Actions": arms the NFC read path. Default off on purpose --
    // while it is on, laying a tag on the phone sends a command even when the
    // app is only in the background, so this switch is the single brake the
    // user has.
    property bool nfcEnabled: false

    onDemoModeChanged: {
        if (demoMode) {
            console.log("[Settings] demoMode activated – setting base_url to demo server")
            base_url = "https://demo.openhab.org"
        }
    }

    // Remote server (openHAB Cloud, e.g. myopenhab.org). Only used when
    // remote_enabled is on; ConnectionManager then picks local or remote.
    property bool remote_enabled: false
    property string remote_url: "https://myopenhab.org"
    property string username_remote: ""
    // Stored as base64-obfuscated string (prefix "b64"), like password_local
    property string password_remote: ""

    // Bundles what OpenHabApi.js needs; a .js library cannot read these
    // properties on its own. Always the *active* connection (local or
    // remote, see ConnectionManager), not necessarily base_url.
    function apiConfig() {
        return {
            baseUrl: connection.baseUrl,
            username: connection.username,
            password: connection.password
        }
    }

    // One line for the UI about the connection in use.
    function connectionStatusText() {
        if (connection.checking) return qsTr("Checking connection…")
        switch (connection.type) {
        case "local":  return qsTr("Connected via local server")
        case "remote": return qsTr("Connected via %1").arg(hostOf(connection.baseUrl))
        default:       return qsTr("No server reachable")
        }
    }

    function hostOf(url) {
        var match = /^[a-z]+:\/\/([^\/:]+)/i.exec(url || "")
        return match ? match[1] : url
    }

    // Normalize a URL string: fix single-slash protocol, strip trailing slashes
    function normalizeUrl(url) {
        // Fix "http:/" → "http://" and "https:/" → "https://"
        var singleSlashPattern = /^(https?):\/([^\/])/
        if (singleSlashPattern.test(url)) {
            url = url.replace(singleSlashPattern, "$1://$2")
        }
        // Remove trailing slashes
        while (url.length > 0 && url.charAt(url.length - 1) === '/') {
            url = url.substring(0, url.length - 1)
        }
        return url
    }

    // Where notifications come from: "off", "cloud" or "unifiedpush" (the
    // openHAB add-on). Empty until saved once; then the old switch
    // openhab_cloud_service still counts.
    property string notification_source: ""
    property bool openhab_cloud_service: false
    // openHAB API token for the UnifiedPush add-on, stored like the passwords.
    property string unifiedpush_token: ""

    function notificationSource() {
        if (notification_source !== "") return notification_source
        return openhab_cloud_service ? "cloud" : "off"
    }

    property string coverAction1: ""
    property string coverAction1_command: ""
    property string coverAction1_icon: ""
    property string coverAction2: ""
    property string coverAction2_command: ""
    property string coverAction2_icon: ""
    property string username_local: ""
    property string coverItem1: ""
    property string coverItem2: ""
    property int coverItemRefreshTime: 30000
    // Stored as base64-obfuscated string (prefix "b64")
    property string password_local: ""

    // Encodes a plain-text password for storage in dconf.
    function encodePassword(plain) {
        if (!plain || plain === "") return ""
        try {
            return "b64:" + Qt.btoa(plain)
        } catch(e) {
            console.warn("[Settings] encodePassword failed: " + e)
            return plain
        }
    }

    // Decodes a stored password value back to plain text.
    // Falls back to the raw value for migration compatibility (old plain-text entries).
    function decodePassword(enc) {
        if (!enc || enc === "") return ""
        if (enc.indexOf("b64:") !== 0) return enc   // plain-text fallback (migration)
        try {
            return Qt.atob(enc.substring(4))
        } catch(e) {
            console.warn("[Settings] decodePassword failed: " + e)
            return ""
        }
    }
}
