//
// Copyright 2015-2017 Sony Corporation
//
import QtQuick 2.3
import QtQuick.Window 2.2
import "../components"

Item {
    id: playerWindow
    visible: true

    property var headerArea
    property var basicPlayerControls
    property var navigationBar
    property var pageIndicator
    property var sourceDirectOrClearAudio

    signal reconfigureScreen();

  // スワイプ感知領域の拡大対応
  MouseArea {
    id: headerArea

    anchors.top: parent.top
    width: parent.width
    height: header.height
  }

    HeaderArea { // 44
        id: header
        anchors.top: parent.top
        properties: playerWindow.headerArea
    }

    SourceDirectOrClearAudioComp {
        id: directSound
        anchors { top: header.bottom; right: parent.right; }
        properties: playerWindow.sourceDirectOrClearAudio
    }

    // スワイプ感知領域の拡大対応
    // ページインジケータは、MouseAreaを内包しないエレメントのため、範囲に含めない
    // また、BasicPlayerControlsのHeight変化により、当footerAreaのHeightも変化となる
    // 当MouseAreaの高さを適切に変更しないと、Screenの高さが変更されない状態となるため注意が必要。
    MouseArea {
      id: footerArea

      anchors.bottom: parent.bottom
      width: parent.width
      height: ((operation.visible && operation.opacity === 1.0) ? operation.height : 0) + ((footer.visible && footer.opacity === 1.0) ? footer.height : 0)
    }

    PageIndicator {
      id: pageindicator
      anchors { bottom: operation.top; bottomMargin: 10; horizontalCenter: parent.horizontalCenter; }
      properties: playerWindow.pageIndicator
    }

    BasicPlayerControls { // 120
        id: operation
        anchors.bottom: footer.top
        properties: playerWindow.basicPlayerControls

        onHeightChanged: {
            screenController.reconfigureScreen();
        }
    }
    NavigationBar { // 56
        id: footer
        anchors.bottom: parent.bottom
        properties: playerWindow.navigationBar
    }

  // スワイプ感知領域の拡大対応
  SwipeSelector {
    id: headerSwipeSelector
    objectName: "headerSwipeSelector"

    anchors.fill: headerArea
  }
  SwipeSelector {
    id: footerSwipeSelector
    objectName: "footerSwipeSelector"

    anchors.fill: footerArea
  }


    // Native delete-current queue re-anchor controller.
    property bool wOn: false
    property bool wBusy: false
    property string wTok: ""
    property int wIdx: 0
    property string wTitle: ""
    property int wTaps: 0
    property int wTick: 0
    property int wStable: 0

    function wFind(o, f, n) {
        if (!o || n > 20000) return null;
        if (f(o)) return o;
        var c = o.children || [];
        for (var i = 0; i < c.length; i++) {
            var r = wFind(c[i], f, n + 1);
            if (r) return r;
        }
        return null;
    }
    function wRoot() {
        var r = playerWindow;
        while (r.parent) r = r.parent;
        return r;
    }
    function wAck() {
        try {
            var a = new XMLHttpRequest();
            a.open("GET", "http://127.0.0.1:8765/ack?t=" + encodeURIComponent(wTok) + "&ts=" + Date.now(), true);
            a.send();
        } catch (e) {}
    }
    function wStep() {
        if (!wOn) return;
        wTick++;
        if (wTick > 90) { wOn = false; wStable = 0; return; }
        var id = screenController.currentScreenID;
        var w = playerWindow;
        while (w && w.objectName !== screenController.windowID) w = w.parent;
        if (!w) return;
        var cur = wFind(wRoot(), function(o) { return o.visible !== false && o.objectName === id; }, 0);
        if (!cur) return;
        var tv = null;
        if (id === "AllTrackList") {
            tv = (typeof cur.touchListAt === "function") ? cur : wFind(cur, function(o) { return typeof o.touchListAt === "function"; }, 0);
        }
        if (tv) {
            wStable++;
            if (wStable >= 20) {
                try { tv.touchListAt(wIdx, wTitle); } catch (e) {}
                wOn = false; wStable = 0; wTaps = 0;
                wAck();
            }
            return;
        }
        wStable = 0;
        var lb = (cur.icon_list !== undefined && typeof cur.touchListAt === "function") ? cur : wFind(cur, function(o) { return o.visible !== false && o.icon_list !== undefined && typeof o.touchListAt === "function"; }, 0);
        if (lb) {
            if (wTaps < 4) {
                wTaps++;
                var n = (typeof lb.icon_list.count === "function") ? lb.icon_list.count() : (lb.icon_list.count || 0);
                var re = /所有歌曲|All Songs|すべての曲|All Tracks/i;
                for (var j = 0; j < n; j++) {
                    var it = lb.icon_list.get(j);
                    var nm = it ? String(it.icon_name || it.icon_name_oneline || it.name || it.title || "") : "";
                    if (re.test(nm)) {
                        lb.touchListAt(j);
                        return;
                    }
                }
            }
            return;
        }
        if (id === "MusicPlayer") {
            if (wTick <= 2 || wTick % 20 === 0) {
                var fb = wFind(w, function(o) { return o.visible !== false && o.objectName === "FunctionTopButton"; }, 0);
                if (fb && typeof fb.clicked === "function") fb.clicked(null); else footer.library();
            }
        } else if (wTick === 1 || wTick === 20 || wTick === 40) footer.library();
    }

    Timer {
        interval: 300; repeat: true; running: true
        onTriggered: {
            var w = playerWindow;
            while (w && w.objectName !== screenController.windowID) w = w.parent;
            if (!w) return;
            if (!wBusy) {
                wBusy = true;
                var x = new XMLHttpRequest();
                x.onreadystatechange = function() {
                    if (x.readyState === 4) {
                        wBusy = false;
                        if (x.status === 200 && !wOn) {
                            var s = x.responseText || "";
                            var a = s.split("\t");
                            if (a.length >= 2) {
                                var h = a[0];
                                if (h.indexOf("RE:") === 0) h = h.substring(3);
                                if (h && h !== wTok) {
                                    wTok = h;
                                    wIdx = parseInt(a[1], 10);
                                    wTitle = a.slice(2).join("\t").replace(/\n/g, "").replace(/\r/g, "");
                                    wTaps = 0; wTick = 0; wStable = 0; wOn = true;
                                }
                            }
                        }
                        if (wOn) wStep();
                    }
                };
                try {
                    x.open("GET", "http://127.0.0.1:8765/nextreq?ts=" + Date.now(), true);
                    x.send();
                } catch (e) { wBusy = false; }
            } else if (wOn) {
                wStep();
            }
        }
    }
}
