// Refresh the stock player's high-level queue model after the bridge has
// edited the low-level NodeTrackSequence tree.  The delete action is only
// offered on the MusicPlayer screen (OptionMenu.qml).  Calling the middle
// transport control is a no-op for playback state, but makes the app
// recalculate the current/total queue counters and current index.
(function(){
  var root = swipeItem;
  while (root.parent) root = root.parent;
  var target = null;
  function hit(o) {
    if (!o || target) return;
    if (o.visible !== false && typeof o.clicked === 'function') {
      try {
        var p = o.mapToItem(null, 0, 0);
        if (p.x >= 185 && p.x < 295 && p.y >= 650 && p.y < 760) {
          target = o;
          return;
        }
      } catch (e) {}
    }
    var c = o.children || [];
    for (var i = 0; i < c.length && !target; i++) hit(c[i]);
  }
  hit(root);
  if (!target) return 'QUEUE_SYNC NOCTRL';
  try {
    target.clicked(null);
  } catch (e) {
    return 'QUEUE_SYNC ERROR ' + e;
  }
  return 'QUEUE_SYNC OK';
})()
