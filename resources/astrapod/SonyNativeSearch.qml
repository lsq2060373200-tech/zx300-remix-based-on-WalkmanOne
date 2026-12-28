// SPDX-License-Identifier: MIT
// Experimental local-library search for Sony's native All Songs page.
// Results are played through the real AllTrackList.touchListAt signal, so the
// stock player owns the queue; this component does not create a cloud queue.
import QtQuick 2.3

Item {
    id: search
    objectName: "ZX300SonyNativeSearch"
    visible: false
    z: 500

    property var rootItem: null
    property var swipe: null
    property var nativeApp: null
    property var page: null
    property var items: []
    property var results: []
    property string query: ""
    property string statusText: ""
    property bool loading: false
    property bool loaded: false
    property var ime: null

    width: 480
    height: 800

    function findPage() {
        if (!swipe || !swipe.children || !swipe.children.length) return null;
        var viewport = swipe.children[0];
        var area = viewport && viewport.children && viewport.children[0];
        var pages = area && area.children;
        if (!pages) return null;
        for (var i = 0; i < pages.length; i++) {
            var p = pages[i] && pages[i].item ? pages[i].item : null;
            if (p && p.objectName === "AllTrackList") return p;
        }
        return null;
    }

    function attach() {
        var p = findPage();
        if (p === page) return;
        page = p;
        if (page) {
            button.parent = page;
            button.x = Math.max(0, page.width - 88);
            button.y = 18;
            button.z = 50;
            page.visibleChanged.connect(function() { button.visible = page.visible && !search.visible; });
        }
    }

    Timer { id: attachTimer; interval: 500; repeat: true; running: true; onTriggered: search.attach() }

    Rectangle {
        id: button
        objectName: "ZX300SonyNativeSearchButton"
        width: 80; height: 52; radius: 4
        color: mouse.pressed ? "#202020" : "#000000"
        border.color: "#000000"; border.width: 1
        visible: search.page !== null && search.page.visible && !search.visible
        Text {
            anchors.centerIn: parent
            text: "搜索"; color: "#ffffff"; font.pixelSize: 22
        }
        MouseArea {
            id: mouse; anchors.fill: parent
            onClicked: search.openSearch()
        }
    }

    Component.onCompleted: {
        attach();
        loadIndex();
    }

    function loadIndex() {
        if (loaded || loading) return;
        loading = true;
        statusText = "正在加载本地索引…";
        var x = new XMLHttpRequest();
        x.onreadystatechange = function() {
            if (x.readyState !== 4) return;
            loading = false;
            if (x.status !== 200 && x.status !== 0) {
                statusText = "无法读取本地索引";
                return;
            }
            try {
                var d = JSON.parse(x.responseText);
                items = d.items || [];
                loaded = true;
                statusText = "本地曲库 " + items.length + " 首";
            } catch (e) {
                statusText = "本地索引解析失败";
            }
        };
        x.open("GET", "file:///contents/.remix-diag/local-library.json");
        x.send();
    }

    function reloadIndex() {
        loaded = false;
        loading = false;
        items = [];
        results = [];
        statusText = "";
        loadIndex();
    }

    function openSearch() {
        visible = true;
        if (!loaded && !loading) loadIndex();
        showIme();
    }

    function closeSearch() {
        closeIme();
        visible = false;
        query = "";
        results = [];
    }

    function showIme() {
        var created = false;
        if (!ime) {
            var c = Qt.createComponent("qrc:/components/ImePanelPopup.qml");
            if (!c || c.status !== Component.Ready) {
                statusText = "无法打开输入面板";
                return;
            }
            ime = c.createObject(search, { width: 480, height: 800, z: 10 });
            if (!ime) { statusText = "无法打开输入面板"; return; }
            ime.imeType = "ChinesePinyin";
            ime.inputMaxLength = 60;
            ime.initInputContent = query;
            ime.okButtonClicked.connect(function(text) { search.runQuery(text); });
            ime.cancelButtonClicked.connect(function() { search.closeIme(); });
            ime.inputTitle = "全库搜索";
            created = true;
        }
        ime.initInputContent = query;
        ime.visible = true;
        if (!created) {
            // ImePanelPopup only loads its panel when inputTitle changes or
            // hasLoaded resets.  Reusing the object is safer than destroying
            // it (destroying it while the native IME plugin is closing hung
            // the Qt UI thread in testing).
            ime.onImeTypeChanged();
        }
    }

    function findInputProxy(o) {
        if (!o) return null;
        var stack = [o], seen = [];
        while (stack.length) {
            var x = stack.shift();
            if (!x || seen.indexOf(x) >= 0) continue;
            seen.push(x);
            try { if (typeof x.closeInputContextPlugin === "function") return x; } catch (e) {}
            try { var c = x.children || []; for (var i = 0; i < c.length; i++) stack.push(c[i]); } catch (e) {}
            try { var d = x.data || []; for (var j = 0; j < d.length; j++) stack.push(d[j]); } catch (e) {}
        }
        return null;
    }

    function closeIme() {
        if (!ime) return;
        try { Qt.inputMethod.commit(); } catch (e) {}
        try { var p = findInputProxy(ime); if (p) p.closeInputContextPlugin(); } catch (e) {}
        ime.visible = false;
    }

    function runQuery(text) {
        query = String(text || "").replace(/^\s+|\s+$/g, "");
        closeIme();
        applySearch();
    }

    function applySearch() {
        results = [];
        if (!query) return;
        var q = query.toLowerCase();
        var out = [];
        for (var i = 0; i < items.length; i++) {
            var it = items[i];
            var hay = String(it.name || "") + " " + String(it.artist || "") + " " + String(it.album || "");
            if (hay.toLowerCase().indexOf(q) >= 0) out.push({ idx: i, name: it.name, artist: it.artist, album: it.album });
            if (out.length >= 500) break;
        }
        results = out;
    }

    function playResult(item) {
        if (!page || typeof page.touchListAt !== "function") {
            statusText = "原生列表不可用";
            return;
        }
        closeSearch();
        page.touchListAt(item.idx, item.name);
    }

    Rectangle {
        anchors.fill: parent
        color: "#000000"
        visible: search.visible

        Rectangle {
            id: top
            width: parent.width; height: 88; color: "#171717"
            Text { x: 20; y: 26; text: "本地曲库搜索"; color: "white"; font.pixelSize: 28 }
            Text {
                x: 20; y: 58; width: 280; height: 24
                text: search.query ? search.query : search.statusText
                color: search.query ? "#ffcc66" : "#aaaaaa"; font.pixelSize: 18; elide: Text.ElideRight
            }
            Text {
                x: 360; y: 24; width: 100; height: 48
                text: "关闭"; color: "white"; font.pixelSize: 22
                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                MouseArea { anchors.fill: parent; onClicked: search.closeSearch() }
            }
            MouseArea {
                x: 330; y: 0; width: 30; height: 88
                onClicked: search.closeSearch()
            }
        }

        Text {
            x: 20; y: 100; width: 440; height: 42
            text: search.query ? "点击这里重新输入" : (search.loading ? "正在加载本地索引…" : search.statusText)
            color: "#cccccc"; font.pixelSize: 20
            verticalAlignment: Text.AlignVCenter
            MouseArea { anchors.fill: parent; onClicked: search.showIme() }
        }

        ListView {
            id: resultList
            x: 0; y: 150; width: 480; height: 620
            clip: true
            model: search.results
            visible: search.query !== "" && !search.loading
            delegate: Rectangle {
                width: 480; height: 72; color: rowMouse.pressed ? "#303030" : "#101010"
                Text {
                    x: 20; y: 8; width: 440; height: 32
                    text: modelData.name || ""; color: "white"; font.pixelSize: 24; elide: Text.ElideRight
                }
                Text {
                    x: 20; y: 40; width: 440; height: 24
                    text: (modelData.artist || "") + (modelData.album ? "  ·  " + modelData.album : "")
                    color: "#999999"; font.pixelSize: 18; elide: Text.ElideRight
                }
                MouseArea { id: rowMouse; anchors.fill: parent; onClicked: search.playResult(modelData) }
            }
        }

        Text {
            anchors.centerIn: parent
            visible: search.query !== "" && !search.loading && search.results.length === 0
            text: "没有匹配的歌曲"; color: "#999999"; font.pixelSize: 24
        }
    }
}
