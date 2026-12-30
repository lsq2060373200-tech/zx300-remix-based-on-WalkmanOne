// SPDX-License-Identifier: MIT. LMS player shortcut in the Sony home library grid.
import QtQuick 2.3
Rectangle {
 id: entry; objectName:"ZX300SonyLmsEntry"
 property var rootItem
 property var swipe
 property var nativeApp
 property var homeItem:null
 property var libraryPager:null
 property var scrollingPager:null
 property int librarySlot:-1
 property bool pageOpen:false
 property string key:""
 property int requestEpoch:0
 property string statusState:"waiting"
 property string statusDetail:""
 property string statusServer:""
 property string statusLabel:entry.statusState==="playing"?"正在播放":entry.statusState==="paused"?"已暂停":entry.statusState==="connected"?"LMS 已连接":entry.statusState==="stopped"?"已停止":"等待 LMS 连接"
 property string wifiText:""
 property var page:null
 x:libraryPager&&librarySlot>=0?Math.floor(librarySlot/libraryPager.iconCountPerPage)*libraryPager.width+librarySlot%libraryPager.columnCount*width:0
 y:libraryPager&&librarySlot>=0?Math.floor((librarySlot%libraryPager.iconCountPerPage)/libraryPager.columnCount)*height:0
 width:libraryPager?libraryPager.cellWidth:240;height:libraryPager?libraryPager.cellHeight:100;z:91
 color:hit.pressed?"#202020":"transparent"
 visible:!pageOpen&&homeItem!==null&&librarySlot>=0&&homeItem.visible&&libraryPager&&!libraryPager.iconAnimation&&nativeApp&&!nativeApp.visible
 function placeInLibrary(home){
  var queue=[home],grid=null,pager=null;
  for(var n=0;n<queue.length&&n<250;n++){
   var item=queue[n];if(item===entry)continue;
   if(typeof item.gridViewBinding==="function"&&item.contentItem)grid=item;
   if(item.objectName==="ZX300SonyHomeMotion")pager=item;
   var children=item.children||[];for(var j=0;j<children.length;j++)queue.push(children[j]);
  }
  librarySlot=-1;
  if(!grid||!home.icon_list||typeof home.icon_list.get!=="function")return false;
  var model=home.icon_list,count=typeof model.count==="function"?model.count():model.count;
  var sensme=-1,folder=-1;
  for(var i=0;i<count;i++){
   var row=model.get(i);
   var label=String(row.icon_name_oneline||row.icon_name||"");
   var file=String(row.file_name||"");
   if(label.toLowerCase().indexOf("sensme")>=0||file.toLowerCase().indexOf("sensme")>=0)sensme=i;
   if(label==="文件夹"||file.indexOf("filter_folders")>=0)folder=i;
  }
  var base=sensme>=0?sensme:folder;
  if(base<0)return false;
  // SensMe 下方；如果 native 标签没有匹配到，则退到文件夹下方一格的左侧。
  var slot=base+grid.columnCount-(sensme>=0?0:1);
  if(Math.floor(base/grid.iconCountPerPage)!==Math.floor(slot/grid.iconCountPerPage)||slot<count)return false;
  homeItem=home;libraryPager=grid;scrollingPager=pager||grid;
  parent=scrollingPager.contentItem;librarySlot=slot;return true;
 }
 function refresh(){
  try{
   var c=swipe.children[0].children[0].children;
   for(var i=0;i<c.length;i++){
    var p=c[i].item;
    if(p&&typeof p.daIconClicked==="function"&&p.icon_list!==undefined){homeItem=p;placeInLibrary(p);return;}
   }
  }catch(e){}
  homeItem=null;librarySlot=-1;
 }
 function readKey(){
  var xhr=new XMLHttpRequest(),epoch=requestEpoch;
  xhr.onreadystatechange=function(){
   if(xhr.readyState!==4||epoch!==requestEpoch||!entry.pageOpen)return;
   var k=String(xhr.responseText||"").replace(/[\r\n]/g,"");
   var m=k.match(/\/[0-9a-f]{32}\//);
   if(m){entry.key=m[0];entry.wifiOn();}
   else{entry.wifiText="文件共享服务未就绪";}
   entry.readStatus();
  };
  xhr.open("GET","file:///data/zx-dav2/key");xhr.send();
 }
 function wifiOn(){
  if(!entry.key)return;
  var xhr=new XMLHttpRequest(),epoch=requestEpoch;
  xhr.onreadystatechange=function(){
   if(xhr.readyState!==4||epoch!==requestEpoch||!entry.pageOpen)return;
   entry.wifiText=xhr.status===200?"":"WiFi 控制不可用";
  };
  xhr.open("POST","http://127.0.0.1:18084"+entry.key+"wifi/on");xhr.send();
 }
 function wifiOff(){
  if(!entry.key)return;
  try{var xhr=new XMLHttpRequest();xhr.open("POST","http://127.0.0.1:18084"+entry.key+"wifi/off");xhr.send();}catch(e){}
 }
 function readStatus(){
  if(!entry.pageOpen)return;
  var xhr=new XMLHttpRequest(),epoch=requestEpoch;
  xhr.onreadystatechange=function(){
   if(xhr.readyState!==4||epoch!==requestEpoch||!entry.pageOpen)return;
   if(xhr.status!==200&&xhr.status!==0)return;
   var lines=String(xhr.responseText||"").split(/\r?\n/),values={};
   for(var i=0;i<lines.length;i++){var p=lines[i].indexOf("=");if(p>0)values[lines[i].substring(0,p)]=lines[i].substring(p+1);}
   if(values.state){entry.statusState=values.state;entry.statusDetail=values.detail||"";entry.statusServer=values.server||"";}
  };
  xhr.open("GET","file:///tmp/lms-player.status");xhr.send();
 }
 function statusText(){
  if(entry.statusState==="playing")return "正在播放";
  if(entry.statusState==="paused")return "已暂停";
  if(entry.statusState==="connected")return "LMS 已连接";
  if(entry.statusState==="stopped")return "已停止";
  return "等待 LMS 连接";
 }
 function openPage(){
  if(entry.pageOpen||!entry.rootItem)return;
  entry.pageOpen=true;entry.requestEpoch++;entry.key="";entry.wifiText="正在连接 WiFi…";
  entry.statusState="waiting";entry.statusDetail="";entry.statusServer="";
  entry.page=pageComponent.createObject(entry.rootItem,{});
  if(!entry.page){entry.pageOpen=false;return;}
  entry.readKey();
 }
 function closePage(){
  if(!entry.pageOpen)return;
  entry.wifiOff();
  entry.pageOpen=false;entry.requestEpoch++;
  if(entry.page){entry.page.destroy();entry.page=null;}
 }
 function uninstall(){entry.closePage();}
 Component.onDestruction:uninstall()
 Timer {interval:1500;repeat:true;running:!entry.homeItem||(entry.homeItem.visible&&entry.nativeApp&&!entry.nativeApp.visible);onTriggered:entry.refresh()}
 Timer {interval:1000;repeat:true;running:entry.pageOpen;onTriggered:entry.readStatus()}
 Item {x:12;y:(entry.height-height)/2;width:64;height:64;scale:Math.min(1,Math.max(0,(entry.height-4)/64))
  Rectangle {anchors.fill:parent;radius:32;color:"#000000";border.color:"#83dfc6";border.width:2;antialiasing:true}
  Text {anchors.centerIn:parent;text:"LMS";color:"#83dfc6";font.pixelSize:20;font.bold:true;font.letterSpacing:1}
 }
 Text {x:84;width:Math.max(0,entry.width-96);anchors.verticalCenter:parent.verticalCenter;text:"LMS";color:"#eeeeee";font.pixelSize:24;elide:Text.ElideRight}
 MouseArea {id:hit;objectName:"SonyLmsHit";anchors.fill:parent;enabled:!entry.pageOpen;onClicked:entry.openPage()}
 Component {id:pageComponent
  Rectangle {
   id:lmsPage;objectName:"SonyLmsPage";anchors.fill:parent;z:100000;color:"#101418"
   MouseArea {anchors.fill:parent}
   Rectangle {x:0;y:0;width:parent.width;height:100;color:"#14191e"
    Text {x:24;y:27;text:"LMS";color:"#83dfc6";font.pixelSize:30;font.bold:true}
    Text {x:24;y:66;text:"WALKMAN · ZX300 · SlimProto";color:"#a3acb8";font.pixelSize:15;font.letterSpacing:1}
    Rectangle {objectName:"LmsClose";x:parent.width-106;y:22;width:82;height:56;radius:28;color:closeHit.pressed?"#34424f":"#222b34"
     Text {anchors.centerIn:parent;text:"返回";color:"#eaeef3";font.pixelSize:21}
     MouseArea {id:closeHit;anchors.fill:parent;onClicked:entry.closePage()}
    }
   }
   Text {objectName:"LmsState";x:24;y:132;width:parent.width-48;text:entry.statusLabel;color:"#eaeef3";font.pixelSize:28;font.bold:true;elide:Text.ElideRight}
   Text {objectName:"LmsDetail";x:24;y:176;width:parent.width-48;text:entry.statusDetail||"等待 ZX300A-LMS 注册";color:"#a3acb8";font.pixelSize:18;wrapMode:Text.Wrap}
   Rectangle {x:24;y:240;width:parent.width-48;height:150;radius:16;color:"#171b20";border.width:1;border.color:"#28313a"
    Text {x:18;y:16;width:parent.width-36;text:"播放器";color:"#83dfc6";font.pixelSize:16;font.letterSpacing:1}
    Text {x:18;y:44;width:parent.width-36;text:"ZX300A-LMS";color:"#eaeef3";font.pixelSize:26;font.bold:true}
    Text {x:18;y:84;width:parent.width-36;text:"服务器  "+(entry.statusServer||"192.168.1.186:3483");color:"#a3acb8";font.pixelSize:18;elide:Text.ElideRight}
    Text {x:18;y:114;width:parent.width-36;text:entry.wifiText;color:"#a3acb8";font.pixelSize:16;elide:Text.ElideRight}
   }
   Text {x:24;y:430;width:parent.width-48;color:"#c8c4d0";font.pixelSize:20;lineHeight:1.35;wrapMode:Text.Wrap
    text:"在手机 xTune 或 LMS Web 里选择 ZX300A-LMS 播放。\n本页只显示连接和播放状态，不提供曲库浏览。"
   }
   Text {x:24;y:560;width:parent.width-48;color:"#a3acb8";font.pixelSize:18;lineHeight:1.4;wrapMode:Text.Wrap
    text:"进入本页会按需连接已保存 WiFi；离开时断开。\n开机不会自动连接 WiFi。"
   }
   Text {x:24;y:parent.height-54;width:parent.width-48;text:"LMS · SLIMPROTO";color:"#83dfc6";font.pixelSize:15;font.letterSpacing:2;horizontalAlignment:Text.AlignRight}
  }
 }
}
