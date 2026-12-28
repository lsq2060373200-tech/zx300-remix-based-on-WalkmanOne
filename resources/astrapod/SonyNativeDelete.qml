// SPDX-License-Identifier: MIT
// Experimental "delete current track" entry on Sony's native player page.
// The actual switch/delete/scan sequence runs in a service script so the
// player is never asked to unlink the file it still owns.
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
    property var page: null
    property string phase: "idle"
    property string message: ""
    property bool started: false

    function findPage() {
        if (!swipe || !swipe.children || !swipe.children.length) return null;
        var viewport = swipe.children[0];
        var area = viewport && viewport.children && viewport.children[0];
        var pages = area && area.children;
        if (!pages) return null;
        for (var i = 0; i < pages.length; i++) {
            var p = pages[i] && pages[i].item ? pages[i].item : null;
            if (p && p.objectName === "MusicPlayer") return p;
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
            button.y = 16;
            button.z = 50;
            page.visibleChanged.connect(function() { button.visible = page.visible && !deleteRoot.visible; });
        }
    }

    Timer { id: attachTimer; interval: 500; repeat: true; running: true; onTriggered: deleteRoot.attach() }
    Component.onCompleted: attach()

    Rectangle {
        id: button
        objectName: "ZX300SonyNativeDeleteButton"
        width: 78; height: 50; radius: 4
        color: mouse.pressed ? "#553333" : "#442020"
        border.color: "#b06060"; border.width: 1
        visible: deleteRoot.page !== null && deleteRoot.page.visible && deleteRoot.page.is_activated && !deleteRoot.visible
        Text { anchors.centerIn: parent; text: "删除"; color: "#ffdddd"; font.pixelSize: 22 }
        MouseArea { id: mouse; anchors.fill: parent; onClicked: deleteRoot.openConfirm() }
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
