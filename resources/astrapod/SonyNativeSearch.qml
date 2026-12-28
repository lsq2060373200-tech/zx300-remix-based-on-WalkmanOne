// SPDX-License-Identifier: MIT
// In-page All Songs search.  Mounted inside the native TrackView (below its
// title), with the native Pinyin input method and stock 85px result rows.
import QtQuick 2.3

Item {
    id: search
    objectName: "ZX300SonyNativeSearch"
    visible: false
    z: 500
    width: 480
    height: 712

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
    property int titleHeight: 88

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
            // Cover only the list area below the native title.  Do not reparent
            // the injected QML object: changing its QObject parent at runtime
            // made the ZX300 Qt session unstable across IME close/reopen.
            layoutSearch();
            search.z = 500;
            button.parent = page;
            button.x = 344;
            button.y = 100;
            button.z = 50;
            page.visibleChanged.connect(function() {
                search.layoutSearch();
                button.visible = page.visible && !search.visible;
                if (!page.visible) search.closeSearch();
            });
            page.heightChanged.connect(search.layoutSearch);
        }
    }

    function layoutSearch() {
        if (!page) return;
        search.x = 0;
        search.y = titleHeight;
        search.width = page.width;
        search.height = Math.max(1, page.height - titleHeight);
    }

    Timer { id: attachTimer; interval: 500; repeat: true; running: true; onTriggered: search.attach() }

    Rectangle {
        id: button
        objectName: "ZX300SonyNativeSearchButton"
        width: 48; height: 48
        color: mouse.pressed ? "#202020" : "#000000"
        visible: search.page !== null && search.page.visible && !search.visible
        Image {
            anchors.centerIn: parent
            width: 32; height: 32
            source: "file:///contents/.remix-diag/ui/ic_search.png"
            fillMode: Image.PreserveAspectFit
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
                applySearch();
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
        if (!page) return;
        layoutSearch();
        visible = true;
        query = "";
        results = [];
        if (searchEdit) searchEdit.text = "";
        if (!loaded && !loading) loadIndex();
        applySearch();
        showIme();
    }

    function closeSearch() {
        closeIme();
        visible = false;
        query = "";
        results = [];
        if (searchEdit) searchEdit.text = "";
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

    function showIme() {
        var created = false;
        if (!ime) {
            var c = Qt.createComponent("qrc:/components/ImePanelPopup.qml");
            if (!c || c.status !== Component.Ready) {
                statusText = "无法打开输入面板";
                return;
            }
            var host = rootItem || search;
            ime = c.createObject(host, { width: 480, height: host.height, z: 700 });
            if (!ime) { statusText = "无法打开输入面板"; return; }
            ime.imeType = "ChinesePinyin";
            ime.inputMaxLength = 60;
            ime.initInputContent = query;
            ime.okButtonClicked.connect(function(text) { search.runQuery(text); });
            ime.cancelButtonClicked.connect(function() { search.closeIme(); });
            ime.inputTitle = "搜索";
            created = true;
        }
        ime.initInputContent = query;
        ime.visible = true;
        if (!created) {
            // The stock panel only builds its input panel after inputTitle changes
            // or hasLoaded resets.  Reuse it and re-run the loader; do not destroy
            // it while the native plugin is closing (that hung the Qt UI thread).
            ime.onImeTypeChanged();
        }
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
        if (searchEdit) searchEdit.text = query;
        applySearch();
    }

    function onInputChanged(text) {
        query = String(text || "");
        applySearch();
    }

    function applySearch() {
        var out = [];
        var q = String(query || "").replace(/^\s+|\s+$/g, "").toLowerCase();
        var toks = q ? q.split(/\s+/) : [];
        for (var i = 0; i < items.length; i++) {
            var it = items[i];
            var hay = (String(it.name || "") + " " + String(it.artist || "") + " " + String(it.album || "")).toLowerCase();
            var ok = true;
            for (var k = 0; k < toks.length; k++) {
                if (hay.indexOf(toks[k]) < 0) { ok = false; break; }
            }
            if (ok) {
                out.push({
                    idx: i,
                    name: it.name || "",
                    artist: it.artist || "",
                    album: it.album || "",
                    format: it.format || "",
                    duration: it.duration || 0,
                    highRes: !!it.highRes
                });
            }
        }
        results = out;
    }

    function fmtDuration(ms) {
        var total = Math.floor((Number(ms) || 0) / 1000);
        var m = Math.floor(total / 60);
        var s = total % 60;
        return m + ":" + (s < 10 ? "0" : "") + s;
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
        MouseArea { anchors.fill: parent }
    }

    Rectangle {
        id: searchBar
        x: 0; y: 0; width: parent.width; height: 76
        color: "#000000"
        Image {
            id: backIcon
            x: 8; y: 14; width: 48; height: 48
            source: "file:///contents/.remix-diag/ui/ic_back.png"
            fillMode: Image.PreserveAspectFit
        }
        MouseArea { x: 0; y: 0; width: 60; height: 76; onClicked: search.closeSearch() }

        Rectangle {
            id: searchBox
            x: 56; y: 12; width: 404; height: 52
            color: "#dcdcdc"; border.color: "#686868"; border.width: 1
            radius: 2
            Image {
                x: 10; y: 12; width: 28; height: 28
                source: "file:///contents/.remix-diag/ui/ic_search_dark.png"
                fillMode: Image.PreserveAspectFit
            }
            Text {
                x: 48; y: 0; height: parent.height
                verticalAlignment: Text.AlignVCenter
                text: "搜索歌曲、歌手、专辑"
                color: "#777777"; font.pixelSize: 22
                visible: searchEdit.text.length === 0
            }
            TextInput {
                id: searchEdit
                objectName: "ZX300SonyNativeSearchEdit"
                focus: false
                x: 48; y: 0; width: parent.width - 88; height: parent.height
                verticalAlignment: Text.AlignVCenter
                font.pixelSize: 24
                color: "#000000"
                selectByMouse: true
                onTextChanged: search.onInputChanged(text)
                onAccepted: search.closeIme()
            }
            MouseArea {
                id: fieldMouse
                anchors.fill: parent
                onClicked: search.showIme()
            }
            Text {
                x: parent.width - 40; y: 0; width: 32; height: parent.height
                verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter
                text: "×"; color: "#222222"; font.pixelSize: 30
                visible: searchEdit.text.length > 0
            }
            MouseArea {
                x: parent.width - 48; y: 0; width: 48; height: parent.height
                onClicked: { searchEdit.text = ""; search.showIme(); }
            }
        }
    }

    Text {
        id: infoLine
        x: 20; y: 80; width: 440; height: 28
        verticalAlignment: Text.AlignVCenter
        color: "#989898"; font.pixelSize: 18
        text: search.loading ? "正在加载曲库…" : ("曲库中 " + search.items.length + " 首，找到 " + search.results.length + " 首")
        elide: Text.ElideRight
    }

    ListView {
        id: resultList
        x: 0; y: 112; width: 480; height: parent.height - 112
        clip: true
        model: search.results
        visible: !search.loading
        delegate: Item {
            width: 480; height: 85
            Rectangle { anchors.fill: parent; color: rowMouse.pressed ? "#303030" : "#000000" }
            Text {
                x: 20; y: 8; width: 312; height: 36
                verticalAlignment: Text.AlignVCenter
                text: modelData.name || ""
                color: "#ffffff"; font.pixelSize: 26
                elide: Text.ElideRight
            }
            Text {
                x: 332; y: 8; width: 80; height: 36
                verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignRight
                text: modelData.format || ""
                color: modelData.highRes ? "#c0a565" : "#ffffff"
                font.pixelSize: 20
            }
            Text {
                x: 20; y: 44; width: 312; height: 32
                verticalAlignment: Text.AlignVCenter
                text: modelData.artist || ""
                color: "#989898"; font.pixelSize: 18
                elide: Text.ElideRight
            }
            Text {
                x: 332; y: 44; width: 80; height: 32
                verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignRight
                text: search.fmtDuration(modelData.duration)
                color: "#989898"; font.pixelSize: 18
            }
            Rectangle { x: 0; y: 84; width: 480; height: 1; color: "#333333" }
            MouseArea {
                id: rowMouse; anchors.fill: parent
                onClicked: search.playResult(modelData)
            }
        }
    }

    Text {
        anchors.centerIn: parent
        visible: !search.loading && search.results.length === 0 && search.query.length > 0
        text: "没有匹配的歌曲"; color: "#999999"; font.pixelSize: 24
    }
}
