import QtQuick 2.0
import Nemo.Notifications 1.0

/**
 * Central place for user notifications.
 *
 * This has to be a QML component rather than the originally planned
 * NotificationManager.js: a .js library cannot `import Nemo.Notifications`,
 * because JS libraries have no access to QML module imports.
 *
 * Instantiate once in the ApplicationWindow; everything else (pages and the
 * cover) reaches it through that id, the same way `settings` is used.
 *
 * Every call publishes its own Notification object. Reusing one object meant
 * close() + publish(), and close() also removed the previous entry from the
 * events view -- a second NFC tag or a cover error wiped the first message.
 *
 * Built to grow: openHAB cloud notifications are meant to arrive here later,
 * which is why urgency is a parameter rather than hard-coded per call site.
 */
Item {
    id: notificationManager

    /** Fired when the user taps the banner or the entry in the list. */
    signal notificationClicked()

    // Live Notification objects. Kept referenced so they are not garbage
    // collected while the entry is still shown (its clicked signal must keep
    // working); removed again once the system reports the entry closed.
    property var _active: []
    // Upper bound for _active, in case the system never reports "closed".
    readonly property int _maxActive: 20

    Component {
        id: notificationComponent

        Notification {
            id: notificationItem
            appName: "openHAB"
            appIcon: "harbour-openhab"
            category: "x-nemo.generic"

            // openHAB's reference-id and tag, so a later message can replace
            // or close this one.
            property string referenceId: ""
            property string tag: ""

            // Without a "default" action the entry is not tappable. It calls
            // the app's D-Bus adaptor (harbour-openhab.qml), which brings
            // the window to the front.
            remoteActions: [ {
                "name": "default",
                "displayName": "",
                "service": "org.openhab.harbour-openhab",
                "path": "/org/openhab/harbouropenhab",
                "iface": "org.openhab.harbouropenhab",
                "method": "activate"
            } ]

            onClicked: notificationManager.notificationClicked()
            onClosed: notificationManager._release(notificationItem)
        }
    }

    function _urgency(name, isError) {
        switch (name) {
        case "low":      return Notification.Low
        case "normal":   return Notification.Normal
        case "critical": return Notification.Critical
        default:         return isError ? Notification.Critical : Notification.Normal
        }
    }

    function _release(item) {
        var index = _active.indexOf(item)
        if (index >= 0) _active.splice(index, 1)
        item.destroy()
    }

    /**
     * Show a notification.
     *
     * summary/body feed the entry in the notification list, previewSummary and
     * previewBody the banner that pops up over the current view -- without the
     * preview pair there is no banner at all, only a silent list entry.
     *
     * @param summary  short headline, already translated
     * @param body     detail line, already translated
     * @param isError  raises the urgency so the banner is distinguishable
     * @param options  optional:
     *                 transient     -- banner only, no entry in the events view
     *                 expireTimeout -- ms until the notification is removed;
     *                                  default 0 = stays until the user clears it
     *                 urgency       -- "low", "normal" or "critical"; overrides
     *                                  the urgency derived from isError (a string,
     *                                  so callers need no Nemo.Notifications import)
     *                 icon          -- icon shown in the banner/entry
     *                 referenceId   -- replaces a shown notification with the
     *                                  same reference id, see close()
     *                 tag           -- kept for close()
     *                 onClick       -- openHAB on-click; tapping opens it
     *                                  (appWindow.openClickTarget)
     *                 alert         -- like a chat message: turns the display
     *                                  on, shows on the lock screen, sound
     *                                  and vibration (openHAB Cloud messages)
     */
    function notify(summary, body, isError, options) {
        options = options || {}
        var replaced = options.referenceId ? _find(options.referenceId, "") : []

        var n = notificationComponent.createObject(notificationManager, {
            "summary": summary,
            "body": body || "",
            "previewSummary": summary,
            "previewBody": body || "",
            "urgency": _urgency(options.urgency, isError),
            "expireTimeout": options.expireTimeout !== undefined ? options.expireTimeout : 0,
            "isTransient": options.transient === true
        })
        if (!n) {
            console.warn("[NotificationManager] could not create notification: " + summary)
            return
        }
        if (options.icon) n.icon = options.icon
        if (options.alert) {
            // lipstick hints; without them the generic category stays silent
            // while the device is locked.
            // setHintValue() is C++ only, see src/notificationhints.h.
            notificationHints.set(n, "x-nemo-display-on", true)
            notificationHints.set(n, "x-nemo-priority", 120)
            notificationHints.set(n, "x-nemo-feedback", "chat")
        }
        if (options.onClick) {
            // Tapping opens the target (sitemap, Main UI page, web page)
            // instead of only bringing the app up.
            n.remoteActions = [ {
                "name": "default",
                "displayName": "",
                "service": "org.openhab.harbour-openhab",
                "path": "/org/openhab/harbouropenhab",
                "iface": "org.openhab.harbouropenhab",
                "method": "openTarget",
                "arguments": [ options.onClick ]
            } ]
        }
        n.referenceId = options.referenceId || ""
        n.tag = options.tag || ""
        if (replaced.length > 0) {
            // Takes the place of the old entry instead of adding a second one.
            n.replacesId = replaced[0].replacesId
            for (var r = 0; r < replaced.length; r++) _release(replaced[r])
        }

        _active.push(n)
        while (_active.length > _maxActive) {
            _active.shift().destroy()
        }
        n.publish()
    }

    function _find(referenceId, tag) {
        var found = []
        for (var i = 0; i < _active.length; i++) {
            var n = _active[i]
            if ((referenceId && n.referenceId === referenceId)
                    || (!referenceId && tag && n.tag === tag)) {
                found.push(n)
            }
        }
        return found
    }

    /**
     * Closes the notifications with this reference id, or, without one, all
     * with this tag (openHAB's hideNotificationByReferenceId / ...ByTag).
     */
    function close(referenceId, tag) {
        var found = _find(referenceId, tag)
        for (var i = 0; i < found.length; i++) found[i].close()
        return found.length
    }

    function notifyError(summary, body, options) {
        notify(summary, body, true, options)
    }

    function notifySuccess(summary, body, options) {
        notify(summary, body, false, options)
    }
}
