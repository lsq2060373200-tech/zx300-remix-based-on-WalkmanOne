//
// Copyright 2018 Sony Corporation
//
import QtQuick 2.3

Item {
  id: root
  readonly property string imagePath: "qrc:/assets/images/"
  property int capacity: -1
  property double lastBatteryAt: 0
  property var animationImage

  // Capacity is Sony's voltage-derived estimate (no coulomb counter), so it
  // moves with load and charger voltage. Keep the first reading, allow at most
  // one point per 10 s upward (with elapsed-time catch-up), and one point per
  // poll downward. Never display beyond the latest raw value.
  function applyCapacity(raw, now) {
    if (!isFinite(raw) || raw < 0 || raw > 100) return
    if (capacity < 0) { capacity = raw; lastBatteryAt = now; return }
    var elapsed = now - lastBatteryAt
    if (!isFinite(elapsed) || elapsed < 0) elapsed = 0
    var steps = Math.floor(elapsed / 10000)
    if (steps < 1) steps = 1
    if (steps > 100) steps = 100
    if (raw > capacity) capacity = capacity + Math.min(raw - capacity, steps)
    else if (raw < capacity) capacity = capacity - Math.min(capacity - raw, 1)
    lastBatteryAt = now
  }
  function refresh() {
    var x = new XMLHttpRequest()
    x.onreadystatechange = function() {
      if (x.readyState === XMLHttpRequest.DONE) {
        var value = parseInt(x.responseText)
        applyCapacity(value, Date.now())
      }
    }
    x.open("GET", "file:///sys/class/power_supply/battery/capacity")
    x.send()
  }
  Timer { interval: 10000; repeat: true; running: true; onTriggered: refresh() }
  Component.onCompleted: refresh()

  Image {
    id: batteryImage
    anchors.left: parent.left
    anchors.verticalCenter: parent.verticalCenter
    anchors.verticalCenterOffset: -2
    source: (root.animationImage && root.animationImage.length > 0) ? root.imagePath + root.animationImage : ""
  }
  Text {
    id: percentLabel
    anchors.right: batteryImage.left
    anchors.rightMargin: 3
    anchors.verticalCenter: batteryImage.verticalCenter
    text: root.capacity >= 0 ? root.capacity + "%" : ""
    color: "white"
    font.pixelSize: 12
    font.bold: true
    renderType: Text.NativeRendering
    z: 2
  }
}
