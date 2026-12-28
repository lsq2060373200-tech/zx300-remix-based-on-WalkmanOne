//
// Copyright 2015-2016 Sony Corporation
//
import QtQuick 2.3
import QtQuick.Controls 1.2

Item {
    id: base
    property var model: dmpDialog.list_model
    signal selected(var item_id)
    signal accepted()
    signal closed();

    height: dmpDialog.height
    width: dmpDialog.width

    Component.onCompleted: {
        tempModel.createData()
    }

    Connections {
        target: dmpDialog
        onOptionMenuBack: {
            decrementLevel()
        }
    }

    function decrementLevel() {
        base.closed()
    }

    // Find the top-level window object without depending on injection globals.
    function omRoot() {
        var x = base
        while (x && x.parent) x = x.parent
        return x
    }

    function omFind(o, name) {
        if (!o || !name) return null
        var q = [o]
        var seen = 0
        while (q.length && seen < 20000) {
            var x = q.shift()
            seen += 1
            if (!x) continue
            try { if (String(x.objectName || "") === name) return x } catch (e) {}
            try {
                var c = x.children || []
                for (var i = 0; i < c.length; i++) q.push(c[i])
            } catch (e) {}
        }
        return null
    }

    // Only offer the delete action when the current screen is the player.
    // The ZX300 exposes screens such as MusicPlayer / MusicPlayerTop; the
    // WM1A record's property probe is kept as an additional check.
    function omIsPlayerMenu() {
        try {
            if (screenController.windowID !== "MusicWindow") return false
            var id = screenController.currentScreenID
            if (!id && screenController.screenID) id = screenController.screenID
            var root = omRoot()
            var scr = root ? omFind(root, id) : null
            if (scr && typeof scr.total_playback_time !== "undefined" &&
                (typeof scr.entry_id !== "undefined" || typeof scr.meta_data !== "undefined"))
                return true
            return id === "MusicPlayer" || id === "MusicPlayerTop"
        } catch (e) {}
        return false
    }

    function omFindBox(o) {
        if (!o) return null
        var q = [o]
        var seen = 0
        while (q.length && seen < 20000) {
            var x = q.shift()
            seen += 1
            if (!x) continue
            try { if (x.wmDelBox === true) return x } catch (e) {}
            try {
                var c = x.children || []
                for (var i = 0; i < c.length; i++) q.push(c[i])
            } catch (e) {}
        }
        return null
    }

    // The StatusBar patch provides a full-screen status object with wmDelBox
    // and wmStart().  Until that layer is installed this just closes the menu.
    function startDelete() {
        var box = omFindBox(omRoot())
        if (box && typeof box.wmStart === "function") {
            try { box.wmStart() } catch (e) {}
        }
        base.accepted()
    }

    ListModel {
      id: tempModel

      function createData() {
        // メニュー1階層目の絞込みを実施
        tempModel.clear()
        if (base.model !== null) {
            var i
            var list_count = base.model.count()
            for (i = 0; i < list_count; i++) {
                if (base.model.level(i) === 1) {
                    tempModel.append({list_data: base.model.listData(i),
                                      level: base.model.level(i),
                                      groupL1: base.model.parentIndex(i),
                                      index: base.model.listIndex(i),
                                      type: base.model.type(i),
                                      coverIcon:base.model.coverIcon(i)})
                }
            }
        }
        if (base.model !== null && base.omIsPlayerMenu()) {
            tempModel.append({list_data: "删除",
                              level: 1,
                              groupL1: -1,
                              index: -7777,
                              type: "false",
                              coverIcon: "file:///contents/ZX300-Remix/ic_trash.png"})
        }
      }
    }

    Rectangle {
        id: opacityArea
        anchors { fill: parent; bottomMargin: p.bottomSpace; }  // NavigationBarの高さ分考慮
        opacity: 0.0
        MouseArea {
            anchors.fill: parent
            onClicked: {
                console.log("opacity area click")
                base.closed()
            }
        }
    }

    Item {
        id: menuArea
        height: levelOneMenu.height
        width: levelOneMenu.width
        anchors {
            bottom: base.bottom; right: base.right;
            bottomMargin: p.menuBottomSpace; rightMargin: p.menu_right_margin;
        }
        clip: true
        OptionMenuList {
            id: levelOneMenu
            x: 0
            height: (p.visibleAreaCellCount < tempModel.count )? p.menu_max_height : (levelOneMenu.cell_height * tempModel.count) + (p.menu_separator_height * (tempModel.count - 1)) + p.menu_vertical_margin
            anchors { bottom: parent.bottom; right: parent.right; }
            model: tempModel
            visible_area_cell_count: p.visibleAreaCellCount
            onClicked: {
                if (index === -7777) {
                    base.startDelete()
                } else {
                    base.selected(index)
                    base.accepted()
                }
            }
        }
    }

    QtObject {
        id: p
        property int visibleAreaCellCount: 6
        property int bottomSpace: 56
        property int menuBottomSpace: 90
         property int menu_right_margin: 24
        property int menu_vertical_margin: 5 * 2
        property int menu_separator_height: 1
        property int menu_max_height: 581
    }
}
