.pragma library

/**
 * Where tapping an openHAB Cloud notification leads (its "on-click" value).
 *
 *     https://…, http://…                 → browser
 *     ui:/basicui/app?sitemap=demo&w=0100  → sitemap page /demo/0100
 *     ui:navigate:/page/windows, ui:/…     → Main UI at that path
 *     ui:popup:…, ui:sidebar:… etc.        → Main UI start page
 *     anything else (command:, rule:, …)   → nothing, the app only comes up
 *
 * Result: { kind: "url" | "sitemap" | "mainui" | "none",
 *           url, path, rootSitemap }
 *
 * Function names are unique on purpose: the JS tests load all utility files
 * into one global scope.
 */

function _clickResult(kind) {
    return { kind: kind, url: "", path: "", rootSitemap: "" }
}

function _clickDecode(value) {
    try {
        return decodeURIComponent(String(value).replace(/\+/g, " "))
    } catch (e) {
        return null
    }
}

function _clickQuery(query) {
    var result = {}
    var pairs = String(query || "").split("&")
    for (var i = 0; i < pairs.length; i++) {
        if (pairs[i] === "") continue
        var eq = pairs[i].indexOf("=")
        var key = eq >= 0 ? pairs[i].substring(0, eq) : pairs[i]
        var value = _clickDecode(eq >= 0 ? pairs[i].substring(eq + 1) : "")
        if (value !== null) result[key] = value
    }
    return result
}

function parseClickTarget(onClick) {
    var value = String(onClick || "").trim()

    if (/^https?:\/\/[^\s\/]+/i.test(value)) {
        var url = _clickResult("url")
        url.url = value
        return url
    }

    if (value.indexOf("ui:") !== 0) return _clickResult("none")
    var rest = value.substring(3)

    if (rest.indexOf("navigate:") === 0) {
        rest = rest.substring(9)
    } else if (/^[a-z]+:/i.test(rest)) {
        // Popups, sidebars, … only exist inside the Main UI.
        return _clickResult("mainui")
    }

    if (rest === "" || rest === "/") return _clickResult("mainui")
    // A path on the server only -- "//host" would leave it.
    if (rest.charAt(0) !== "/" || rest.charAt(1) === "/" || rest.indexOf("\\") >= 0) {
        return _clickResult("none")
    }

    var basic = /^\/basicui\/app\/?(?:\?(.*))?$/.exec(rest)
    if (basic) {
        var params = _clickQuery(basic[1])
        var sitemap = params.sitemap || ""
        var widget = params.w || ""
        if (!/^[A-Za-z0-9_-]+$/.test(sitemap)) return _clickResult("none")
        var result = _clickResult("sitemap")
        result.rootSitemap = sitemap
        result.path = "/" + sitemap
        // The start page of a sitemap has the sitemap's name as id.
        if (/^[A-Za-z0-9_-]+$/.test(widget) && widget !== sitemap) {
            result.path += "/" + widget
        }
        return result
    }

    var mainUi = _clickResult("mainui")
    mainUi.path = rest
    return mainUi
}

/** True if tapping leads somewhere (more than bringing the app up). */
function hasClickTarget(onClick) {
    return parseClickTarget(onClick).kind !== "none"
}
