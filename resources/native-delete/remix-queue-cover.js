// Freeze the current ZX300 page while the QML controller re-anchors the
// playback queue through All Songs.  The worker injects this file through
// the existing /tmp/js QML probe, sets REANCHOR first, then writes the
// controller request.  The overlay is removed only after the player page is
// back, so the All Songs navigation is never visible.

function zxRoot(o) {
    while (o && o.parent) o = o.parent;
    return o;
}

function zxFindVisible(o, name) {
    var q = [o], n = 0;
    while (q.length && n < 50000) {
        var x = q.shift();
        n++;
        if (!x) continue;
        if (String(x.objectName || "") === name && x.visible !== false) return x;
        var c = x.children || [];
        for (var i = 0; i < c.length; i++) q.push(c[i]);
    }
    return null;
}

function zxCleanup(root) {
    if (!root) return;
    if (root._zxQueueCoverPoll) {
        try { root._zxQueueCoverPoll.stop(); root._zxQueueCoverPoll.destroy(); } catch (e) {}
        root._zxQueueCoverPoll = null;
    }
    if (root._zxQueueCoverFreeze) {
        try { root._zxQueueCoverFreeze.stop(); root._zxQueueCoverFreeze.destroy(); } catch (e) {}
        root._zxQueueCoverFreeze = null;
    }
    if (root._zxQueueCover) {
        try { root._zxQueueCover.destroy(); } catch (e) {}
    }
    root._zxQueueCover = null;
    root._zxQueueCoverShader = null;
    root._zxQueueCoverReturning = false;
    root._zxQueueCoverSince = 0;
}

(function () {
    if (typeof swipeItem === "undefined" || !swipeItem) return "QUEUECOVER ERR no_swipe";
    var root = zxRoot(swipeItem);
    if (!root) return "QUEUECOVER ERR no_root";
    zxCleanup(root);

    var id = String(screenController.currentScreenID);
    var cur = zxFindVisible(root, id);
    if (!cur) return "QUEUECOVER ERR no_screen " + id;

    var ov = null, sh = null;
    try {
        ov = Qt.createQmlObject('import QtQuick 2.0; Rectangle { color: "#00000000"; z: 100000; MouseArea { anchors.fill: parent } }', root, 'zxQueueCover');
        ov.width = root.width;
        ov.height = root.height;
        sh = Qt.createQmlObject('import QtQuick 2.0; ShaderEffectSource { live: true; hideSource: false }', ov, 'zxQueueShader');
        sh.sourceItem = cur;
        sh.width = cur.width;
        sh.height = cur.height;
        var p = cur.mapToItem(root, 0, 0);
        sh.x = p.x;
        sh.y = p.y;
        var bg = Qt.createQmlObject('import QtQuick 2.0; Rectangle { color: "#000000" }', ov, 'zxQueueBg');
        bg.x = p.x;
        bg.y = p.y;
        bg.width = cur.width;
        bg.height = cur.height;
        bg.z = 0;
        sh.z = 1;
    } catch (e) {
        if (ov) { try { ov.destroy(); } catch (e2) {} }
        return "QUEUECOVER ERR create";
    }

    root._zxQueueCover = ov;
    root._zxQueueCoverShader = sh;
    root._zxQueueCoverReturning = false;
    root._zxQueueCoverSince = Date.now();

    root._zxQueueCoverFreeze = Qt.createQmlObject('import QtQuick 2.0; Timer { interval: 150; repeat: false; running: true }', root, 'zxQueueFreeze');
    root._zxQueueCoverFreeze.triggered.connect(function () {
        try { if (root._zxQueueCoverShader) root._zxQueueCoverShader.live = false; } catch (e) {}
    });

    root._zxQueueCoverPoll = Qt.createQmlObject('import QtQuick 2.0; Timer { interval: 350; repeat: true; running: true }', root, 'zxQueuePoll');
    root._zxQueueCoverPoll.triggered.connect(function () {
        if (!root._zxQueueCover) {
            try { root._zxQueueCoverPoll.stop(); } catch (e) {}
            return;
        }
        if (Date.now() - root._zxQueueCoverSince > 20000) {
            zxCleanup(root);
            return;
        }
        var x = new XMLHttpRequest();
        x.onreadystatechange = function () {
            if (x.readyState !== 4) return;
            if (x.status !== 200) return;
            var s = String(x.responseText || "").split("\n")[0];
            if (s.indexOf("DONE") < 0 && s.indexOf("FAIL") < 0 && s.indexOf("TIMEOUT") < 0) return;
            if (String(screenController.currentScreenID) === "MusicPlayer") {
                zxCleanup(root);
            } else if (!root._zxQueueCoverReturning) {
                root._zxQueueCoverReturning = true;
                var b = zxFindVisible(root, "NowPlayingButton");
                if (b && typeof b.clicked === "function") b.clicked(null);
            }
        };
        try {
            x.open("GET", "http://127.0.0.1:8765/delstat?ts=" + Date.now(), true);
            x.send();
        } catch (e) {}
    });

    return "QUEUECOVER OK " + id;
})()
