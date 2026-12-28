// SPDX-License-Identifier: MIT
// Experimental native delete-current entry.  It adds a row to Sony's stock
// OptionMenu on the player screen, then runs the switch/delete/scan worker.
import QtQuick 2.3

Rectangle {
    id: deleteRoot
    objectName: "ZX300SonyNativeDelete"
    visible: false
    z: 520
    color: "#cc000000"
    width: 480
    height: 800

    property var rootItem: null
    property var swipe: null
    property var nativeApp: null
    property var optionButton: null
    property var optionMenu: null
    property var optionList: null
    property bool menuPatched: false
    property string phase: "idle"
    property string message: ""
    property bool started: false

    function childNamed(o, name) {
        if (!o) return null;
        var c = o.children || [];
        for (var i = 0; i < c.length; i++) {
            if (String(c[i].objectName || "") === name) return c[i];
            var r = childNamed(c[i], name);
            if (r) return r;
        }
        return null;
    }

    function findOptionButton() {
        if (!rootItem) return null;
        var q = [rootItem], seen = 0;
        while (q.length && seen < 20000) {
            var p = q.shift(); seen++;
            if (!p) continue;
            if (p.visible && p.properties && String(p).indexOf("NavigationBar_") >= 0 && p.properties.OptionButton && p.properties.OptionButton.Enabled) {
                var b = childNamed(p, "OptionButton");
                if (b) return b;
            }
            var c = p.children || [];
            for (var i = 0; i < c.length; i++) q.push(c[i]);
        }
        return null;
    }

    function attach() {
        if (!rootItem) return;
        var b = findOptionButton();
        if (!b || b === optionButton) return;
        optionButton = b;
        try { b.clicked.connect(deleteRoot.optionClicked); } catch (e) {}
    }

    Timer { id: attachTimer; interval: 300; repeat: true; running: true; onTriggered: deleteRoot.attach() }
    Component.onCompleted: attach()

    function optionClicked() {
        if (String(screenController.currentScreenID).indexOf("MusicPlayer") !== 0) return;
        menuTimer.attempts = 0;
        menuTimer.restart();
    }

    Timer {
        id: menuTimer
        interval: 80
        repeat: true
        running: false
        property int attempts: 0
        onTriggered: {
            if (deleteRoot.patchMenu()) {
                stop();
            } else {
                attempts++;
                if (attempts > 25) stop();
            }
        }
    }

    function findOptionMenu() {
        if (!rootItem) return false;
        var q = [rootItem], seen = 0, om = null, ol = null;
        while (q.length && seen < 30000) {
            var p = q.shift(); seen++;
            if (!p) continue;
            var s = String(p);
            if (!om && s.indexOf("OptionMenu_QMLTYPE") >= 0) om = p;
            if (!ol && s.indexOf("OptionMenuList_QMLTYPE") >= 0) ol = p;
            if (om && ol) break;
            var c = p.children || [];
            for (var i = 0; i < c.length; i++) q.push(c[i]);
        }
        if (!om || !ol) return false;
        if (om !== optionMenu || ol !== optionList) {
            optionMenu = om;
            optionList = ol;
            menuPatched = false;
        }
        return true;
    }

    function patchMenu() {
        if (!findOptionMenu()) return false;
        if (menuPatched) return true;
        var model = optionList.model;
        if (!model) return false;
        for (var i = 0; i < model.count; i++) {
            var row = model.get(i);
            if (row && row.index === -7777) {
                try { optionList.menuChange.connect(deleteRoot.menuChanged); } catch (e) {}
                menuPatched = true;
                return true;
            }
        }
        model.append({ list_data: "删除", level: 1, groupL1: -1, index: -7777, type: "true",
                       coverIcon: "file:///contents/.remix-diag/ui/ic_trash.png" });
        try { optionList.menuChange.connect(deleteRoot.menuChanged); } catch (e) {}
        menuPatched = true;
        relayoutTimer.tries = 0;
        relayoutTimer.restart();
        return true;
    }

    function relayoutMenu() {
        if (!optionList) return false;
        try { optionList.setWidth(); return true; } catch (e) { return false; }
    }

    Timer {
        id: relayoutTimer
        interval: 80
        repeat: true
        running: false
        property int tries: 0
        onTriggered: {
            if (deleteRoot.relayoutMenu()) stop();
            else if (++tries > 20) stop();
        }
    }

    function menuChanged(index) {
        if (index !== -7777) return;
        var om = optionMenu;
        if (om) { try { om.accepted(); } catch (e) {} }
        openConfirm();
    }

    function openConfirm() {
        phase = "confirm";
        message = "";
        visible = true;
    }

    function close() {
        poll.stop();
        visible = false;
        phase = "idle";
        message = "";
    }

    function begin() {
        started = true;
        phase = "status";
        message = "正在切到下一首并删除…";
        if (!nativeApp) { phase = "failed"; message = "服务未就绪"; return; }
        try { nativeApp.action("sony-delete-current", "", { confirm: true }); } catch (e) { phase = "failed"; message = "无法发送删除请求"; return; }
        poll.start();
    }

    function readStatus() {
        var x = new XMLHttpRequest();
        x.onreadystatechange = function() {
            if (x.readyState !== 4) return;
            if (x.status !== 200 && x.status !== 0) return;
            var s = String(x.responseText || "");
            var k = s.split(/\s+/)[0];
            if (k === "BUSY") { phase = "status"; message = "已切歌，正在删除…"; }
            else if (k === "SCANNING") { phase = "status"; message = "文件已删除，正在刷新曲库…"; }
            else if (k === "INDEXING") { phase = "status"; message = "文件已删除，正在更新搜索索引…"; }
            else if (k === "DONE") { poll.stop(); phase = "done"; message = "已删除，原生曲库已刷新"; if (nativeApp && nativeApp.shellSearch) nativeApp.shellSearch.reloadIndex(); closeTimer.restart(); }
            else if (k === "INDEX_FAIL") { poll.stop(); phase = "failed"; message = "文件已删除，但搜索索引刷新失败"; closeTimer.restart(); }
            else if (k === "FAIL" || k === "SCAN_FAIL") { poll.stop(); phase = "failed"; message = k === "SCAN_FAIL" ? "文件已删除，但曲库扫描失败" : "删除失败，当前曲目未改动"; }
        };
        x.open("GET", "file:///contents/.remix-diag/delete-status");
        x.send();
    }

    Timer { id: poll; interval: 800; repeat: true; running: false; onTriggered: deleteRoot.readStatus() }
    Timer { id: closeTimer; interval: 2600; repeat: false; onTriggered: deleteRoot.close() }

    Rectangle {
        x: 16; y: 240; width: 448; height: 320; radius: 20; color: "#202020"; border.color: "#555555"; border.width: 1
        Text {
            x: 24; y: 28; width: 400; text: deleteRoot.phase === "confirm" ? "删除当前曲？" : deleteRoot.phase === "done" ? "已删除" : deleteRoot.phase === "failed" ? "未完成" : "删除当前曲"
            color: "white"; font.pixelSize: 30
        }
        Text {
            x: 24; y: 92; width: 400; height: 110
            wrapMode: Text.WordWrap; lineHeight: 1.3; color: "#cccccc"; font.pixelSize: 22
            text: deleteRoot.phase === "confirm"
                ? "先确认播放器切到下一首，再删除当前文件并刷新原生曲库。单曲队列无法切换，不会删除。"
                : deleteRoot.message
        }
        Row {
            x: 22; y: 246; spacing: 12; visible: deleteRoot.phase === "confirm"
            Rectangle {
                width: 196; height: 58; radius: 4; color: cancel.pressed ? "#444444" : "#303030"
                border.color: "#777777"; border.width: 1
                Text { anchors.centerIn: parent; text: "取消"; color: "white"; font.pixelSize: 22 }
                MouseArea { id: cancel; anchors.fill: parent; onClicked: deleteRoot.close() }
            }
            Rectangle {
                width: 196; height: 58; radius: 4; color: accept.pressed ? "#884444" : "#6a2929"
                border.color: "#b06060"; border.width: 1
                Text { anchors.centerIn: parent; text: "删除"; color: "#ffdddd"; font.pixelSize: 22 }
                MouseArea { id: accept; anchors.fill: parent; onClicked: deleteRoot.begin() }
            }
        }
        Rectangle {
            x: 22; y: 246; width: 404; height: 58; radius: 4; color: "#303030"; visible: deleteRoot.phase !== "confirm"
            border.color: "#777777"; border.width: 1
            Text { anchors.centerIn: parent; text: deleteRoot.phase === "failed" ? "关闭" : "请稍候…"; color: "white"; font.pixelSize: 22 }
            MouseArea { anchors.fill: parent; onClicked: deleteRoot.close() }
        }
    }
}
