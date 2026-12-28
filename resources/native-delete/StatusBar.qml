import QtQuick 2.0
import "qrc:/parts"
Rectangle {
    id:stateBar
    width: 480
    height: 12
    color : viewstyle.bgcolor.D1
    property bool isEnableStatusBarMouseArea
    property var stateIconList
    signal statusBarClicked()

    // Delete-current status layer.  The OptionMenu looks for an object with
    // wmDelBox === true and calls wmStart() on it.
    property bool wmDelBox: true
    property bool wmDelOn: false
    property string wmDelMsg: ""
    property string wmBase: "http://127.0.0.1:8765"

    function wmGet(path, cb) {
        var x = new XMLHttpRequest()
        x.onreadystatechange = function() {
            if (x.readyState !== 4) return
            var txt = ""
            try { txt = String(x.responseText || "") } catch (e) {}
            if (x.status !== 200) txt = "FAIL"
            cb(txt)
        }
        x.onerror = function() { cb("FAIL") }
        x.ontimeout = function() { cb("FAIL") }
        x.timeout = 5000
        x.open("GET", wmBase + path + ((path.indexOf("?") < 0) ? "?" : "&") + "ts=" + Date.now(), true)
        x.send()
    }

    function wmShow(msg, ms) {
        wmStat.stop()
        wmFall.stop()
        wmDelMsg = msg
        wmDelOn = true
        wmFin.interval = ms
        wmFin.restart()
    }

    function wmStart() {
        if (wmDelOn) return
        wmDelOn = true
        wmDelMsg = "正在删除…"
        wmGet("/del", function(txt) {
            if (txt.indexOf("DELETED") >= 0) {
                wmShow("已删除", 300)
            } else if (txt.indexOf("QUEUED") >= 0) {
                wmStat.restart()
                wmFall.restart()
            } else {
                wmShow("删除失败", 800)
            }
        })
    }

    Timer {
        id: wmStat
        interval: 400
        repeat: true
        onTriggered: {
            if (!wmDelOn) { stop(); return }
            wmGet("/delstat", function(txt) {
                var s = txt.split("\n")[0]
                if (s.indexOf("DELETED") >= 0 || s.indexOf("DONE") >= 0)
                    wmShow("已删除", 300)
                else if (s.indexOf("FAIL") >= 0 || s.indexOf("TIMEOUT") >= 0)
                    wmShow("删除失败", 800)
            })
        }
    }

    Timer {
        id: wmFall
        interval: 300000
        repeat: false
        onTriggered: {
            if (wmDelOn) wmShow("删除超时", 1000)
        }
    }

    Timer {
        id: wmFin
        interval: 300
        repeat: false
        onTriggered: {
            wmDelOn = false
            wmDelMsg = ""
        }
    }
    Row{
        readonly property string iconQmlPath: "icon/"
        readonly property var iconQml:["","StatusIcon.qml","VolumeIcon.qml","VolumeChangeIcon.qml","BatteryRemainingNumIcon.qml","BatteryRemainingImageIcon.qml"]
        id:row
        Repeater {
            id:repeater
            model:stateIconList
            Loader{
                id:loader
                property int qmlNum:QmlIntRole+0
                readonly property bool nativeBattery: qmlNum === 1 && /^stat_sys_battery_(level_[1-4]|full|empty)\.png$/.test(String(ParamAnimationImageRole))
                height:stateBar.height
                width:ParamIntFrameSize
                source:( 1 <= qmlNum && 5 >= qmlNum ) ? row.iconQmlPath + (nativeBattery ? "BatteryRemainingImageIcon.qml" : row.iconQml[qmlNum]):""
                Binding{
                    target:loader.item
                    when:loader.status == Loader.Ready
                    property:'animationImage'
                    value:ParamAnimationImageRole
                }
                Binding{
                    target:loader.item
                    when:loader.status == Loader.Ready && loader.qmlNum !== 5 && !loader.nativeBattery
                    property:'param'
                    value:ParamQvariantRole
                }
            }
        }
    }
    ClickArea {
        readonly property real feedBackRectOpacity: 0.2
        readonly property color feedBackRectBgColor: "#ffffff"
        anchors.fill:parent
        enabled: isEnableStatusBarMouseArea
        onClicked: statusBarClicked()
        Rectangle {
            id: feedBackRect
            anchors.fill: parent
            visible: parent.pressedButton
            opacity: parent.feedBackRectOpacity
            color: parent.feedBackRectBgColor
        }
    }

    Rectangle {
        x: 0
        y: 0
        width: 480
        height: 800
        z: 9999
        visible: stateBar.wmDelOn
        color: "#cc000000"
        MouseArea { anchors.fill: parent }
        SCmnLabel {
            anchors.centerIn: parent
            color: "#ffffff"
            font.pixelSize: 30
            font.weight: Font.Light
            text: stateBar.wmDelMsg
        }
    }
}
