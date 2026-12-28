// SPDX-License-Identifier: MIT
// Preserve Sony's native page transitions while Remix pages are inactive.
// This component no longer adds playback-screen entries.
import QtQuick 2.3
Item {
 id:bridge
 objectName:"ZX300SonyNativePageBridge"
 property var rootItem:null
 property var nativeApp:null
 property var swipe:null
 readonly property Item motion: nativeApp && nativeApp.shellMotion ? nativeApp.shellMotion : null
 readonly property Item gesture: !stopped && motion && motion.preserveNativePageMotion &&
                                motion.swipe===swipe && motion.touchGrid ? motion.touchGrid : null
 property bool stopped:false
 function child(p,i){return p&&p.children&&p.children.length>i?p.children[i]:null;}
 function currentDialog(){
  var loader=child(child(child(rootItem,6),0),2);
  return loader&&loader.item&&loader.item.visible?loader.item:null;
 }
 function isPlayer(p){
  return p.is_activated&&p.currently_playing_time!==undefined&&p.total_playback_time!==undefined;
 }
 function isHome(p){
  return p.pageindex!==undefined&&p.icon_list!==undefined&&typeof p.setpageindex==="function";
 }
 function centerPage(forRefresh){
  // Sony keeps neighbouring screens loaded and visible during a swipe.
  // Only the page at the centre of the settled grid owns playback.
  var viewport=child(swipe,0),area=child(viewport,0);
  if(!area||!area.visible||viewport.width<=0||viewport.height<=0||
     area.width!==3*viewport.width||area.height!==3*viewport.height||
     area.x!==-viewport.width||area.y!==-viewport.height||
     (gesture&&gesture.swipeDirection))return null;
  var match=null;
  for(var i=0;i<area.children.length;i++){
   var p=area.children[i].item;
   if(!p||!p.visible||p.opacity!==1||p.x!==viewport.width||p.y!==viewport.height)continue;
   // Sony's title and controls belong to a separate window. Sound settings
   // and other centre pages can be on screen without playback properties.
   var registered=forRefresh&&p.z===2&&p.objectName&&area.cache&&area.cache[p.objectName]===p;
   if(isPlayer(p)||(forRefresh&&isHome(p))||registered){
    if(match&&match!==p)return null;
    match=p;
   }
  }
  return match;
 }
 function player(){return centerPage(false);}
 // On a return swipe the animator ends at 0 or -2W. Sony re-centres
 // the logical grid at -W and repopulates BOTH neighbours. A delayed
 // first refresh can expose the opposite neighbour for several frames.
 property bool sawDirection:false
 property Item settlingGrid:null
 property Item returningGrid:null
 onGestureChanged:if(settlingGrid||returningGrid||sawDirection||handoffGrid)cancelSync()
 function cancelSync(keepHandoff){
  fallback.stop();afterSwipe.stop();watchResize.stop();
  if(!keepHandoff)endHandoff();
  returningGrid=null;settlingGrid=null;sawDirection=false;
 }
 // On this Qt build the render thread can present the Animator endpoint
 // for another frame even after the logical grid has returned to centre.
 // Draw only the centre rectangle in grid-local coordinates for the
 // handoff. Leave the original grid running underneath, including input.
 property Item handoffGrid:null
 function endHandoff(){releaseFrame.stop();handoffGrid=null;}
 function showCenter(area){
  var v=child(swipe,0);
  if(!area||!v||!gesture||gesture.pressed||gesture.swipeDirection||!nativeApp||
     nativeApp.visible||currentDialog()||area!==motion.pageGrid||
     area!==child(v,0)||!area.visible||!area.cache||v.width!==480||v.height<=0||v.height>800||
     area.width!==3*v.width||area.height!==3*v.height||area.x!==-v.width||area.y!==-v.height||
     area.scale!==1||area.rotation!==0)return false;
  handoffGrid=area;
  releaseFrame.restart();
  return true;
 }
 Timer {id:releaseFrame;interval:112;onTriggered:bridge.endHandoff()}
 Loader {
  id:handoff;objectName:"SonySwipeHandoff"
  parent:bridge.handoffGrid?bridge.handoffGrid.parent:bridge
  z:1;enabled:false;visible:active
  width:active&&parent?parent.width:0;height:active&&parent?parent.height:0
  active:!!bridge.handoffGrid&&!!bridge.gesture&&!bridge.gesture.pressed&&
         !bridge.gesture.swipeDirection&&!!bridge.nativeApp&&!bridge.nativeApp.visible&&
         bridge.handoffGrid.visible&&bridge.handoffGrid.width===1440&&
         bridge.handoffGrid.height>0&&bridge.handoffGrid.height<=2400
  sourceComponent:Component {
   Rectangle {
    color:"black"
    ShaderEffectSource {
     objectName:"SonyCenterTexture";anchors.fill:parent
     // An empty sourceRect would capture the entire 3x3 grid. Disconnect
     // during reparenting or a zero-size layout instead.
     sourceItem:width===480&&height>0&&height<=800?bridge.handoffGrid:null
     sourceRect:Qt.rect(width,height,width,height)
     textureSize:Qt.size(480,Math.max(1,Math.min(800,height)))
     live:true;hideSource:false;smooth:false
    }
   }
  }
 }
 function armReturn(){
  if(!gesture||gesture.pressed||gesture.swipeDirection||!sawDirection)return;
  returningGrid=motion.pageGrid;
  fallback.restart();
 }
 function invalidateGrid(area){
  area.scale=1.0001;
  area.scale=1;
 }
 // Sony can redeploy all five screens within the same event as the
 // coordinate reset, before the next timer tick. Mark just the grid dirty
 // at that edge. The incoming page need not be bound or activated yet.
 function gridReturned(){
  var area=returningGrid, viewport=child(swipe,0);
  if(!area||!viewport||area.x!==-viewport.width||area.y!==-viewport.height)return;
  returningGrid=null;
  if(showCenter(area))invalidateGrid(area);
 }
 Connections {
  target:bridge.returningGrid
  onXChanged:bridge.gridReturned()
  onYChanged:bridge.gridReturned()
 }
 function queueSync(delay){
  if(!watchResize.running)return;
  afterSwipe.stop();
  afterSwipe.interval=delay;
  afterSwipe.start();
 }
 function scheduleSync(finished){
  var pending=returningGrid;
  cancelSync(finished&&!!handoffGrid);
  if(!gesture)return;
  if(gesture.pressed){sawDirection=true;return;}
  var viewport=child(swipe,0),area=child(viewport,0);
  if(!area||area!==motion.pageGrid||area.width!==3*viewport.width)return;
  settlingGrid=area;
  if(pending===area)returningGrid=area;
  if(finished&&centerPage(true))showCenter(area);
  watchResize.start();
  // Let Sony finish assigning pages in this signal handler. Invalidate
  // at the first animation tick, even when the new page is already loaded.
  queueSync(1);
 }
 function syncDestination(){
  if(!gesture||gesture.pressed||!nativeApp||nativeApp.visible||currentDialog()){
   cancelSync();return;
  }
  var area=motion.pageGrid, page=centerPage(true);
  if(!area||area!==settlingGrid||area!==child(child(swipe,0),0)){cancelSync();return;}
  if(!page||area.scale!==1||area.rotation!==0||page.scale!==1||page.rotation!==0){
   queueSync(40);
   return;
  }
  // Never write x/y or redirect a native Animator. Restore scale before
  // scene sync so neither transform is presented at the temporary size.
  returningGrid=null;
  invalidateGrid(area);
  if(isPlayer(page)||isHome(page)){
   page.scale=1.0001;
   page.scale=1;
  }
 }
 // The independent footer may reconfigure the screen height after the
 // animation. Listen only within this transition and coalesce resizes.
 Timer {id:watchResize;interval:620;onTriggered:bridge.cancelSync()}
 Connections {
  target:bridge.settlingGrid
  onHeightChanged:bridge.queueSync(1)
  // A slow loader can reset the grid one turn after finishedAnimation.
  // Wake a pending retry immediately when both coordinates are back.
  onXChanged:bridge.centeredAgain()
  onYChanged:bridge.centeredAgain()
 }
 function centeredAgain(){
  var area=settlingGrid;
  if(!area||!afterSwipe.running||area.x*3!==-area.width||area.y*3!==-area.height)return;
  if(!handoffGrid&&centerPage(true))showCenter(area);
  if(afterSwipe.interval>1)queueSync(1);
 }
 Timer {id:afterSwipe;interval:1;onTriggered:bridge.syncDestination()}
 // Cancelled fades can reset direction without a finishedAnimation.
 Timer {id:fallback;interval:330;onTriggered:bridge.scheduleSync()}
 Connections {
  target:bridge.gesture
  ignoreUnknownSignals:true
  onPressedChanged:{
   if(bridge.gesture&&bridge.gesture.pressed)bridge.cancelSync();
   else bridge.armReturn();
  }
  onSwipeDirectionChanged:{
   if(bridge.gesture&&bridge.gesture.swipeDirection){
    bridge.cancelSync();bridge.sawDirection=true;
   }else bridge.armReturn();
  }
  onFinishedAnimation:bridge.scheduleSync(true)
 }
 function uninstall(){cancelSync();stopped=true;}
}
