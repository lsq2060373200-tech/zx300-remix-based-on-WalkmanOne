#!/usr/bin/env python3
"""Only newly authored QML is shipped; never packages extracted Sony QML."""
import hashlib,json,argparse
from pathlib import Path
r=Path(__file__).resolve().parents[1]
def qml_json(text):
    return json.dumps(text,ensure_ascii=False).replace('\u2028','\\u2028').replace('\u2029','\\u2029')
p=argparse.ArgumentParser();p.add_argument('--output',type=Path)
a=p.parse_args();out=a.output or r/'build/sony-cloud-r31/sony-cloud-body.js';out.parent.mkdir(exist_ok=True)
entry=(r/'resources/astrapod/SonyCloudEntry.qml').read_text(encoding='utf-8')
webdav=(r/'resources/astrapod/SonyWebDavEntry.qml').read_text(encoding='utf-8')
app=(r/'resources/sony-cloud/NativeCloud.qml').read_text(encoding='utf-8')
# Use typed Qt item references: a deleted helper must invalidate the shell.
# Both library entries can be reparented under a Sony page after startup.
fields="""
 property string shellFingerprint:""
 property Item shellNativePage:null
 property Item shellEntry:null
 property Item shellWebDav:null
 property Item shellMotion:null
 property Item shellSearch:null
 property Item shellDelete:null"""
if 'property bool shellReady:' not in app:
    fields+='\n property bool shellReady:false'
app=app.replace('Rectangle {','Rectangle {'+fields,1)
# The native playback-screen entries are intentionally absent; only the
# native page-transition bridge remains.
cloud=r/'resources/sony-cloud'
native_page=(cloud/'SonyNativePageBridge.qml').read_text(encoding='utf-8')
wave=(cloud/'WaveLibrary.qml').read_text(encoding='utf-8')
assert app.count('WaveLibrary { host:app }')==1
app=app.replace('WaveLibrary { host:app }',wave[wave.index('Item {'):].replace('property var host:null','property var host:app'))
motion=(r/'resources/astrapod/SonyScrollMotion.qml').read_text(encoding='utf-8')
track_rows=(r/'resources/astrapod/SonyTrackRows.qml').read_text(encoding='utf-8')
native_search=(r/'resources/astrapod/SonyNativeSearch.qml').read_text(encoding='utf-8')
native_delete=(r/'resources/astrapod/SonyNativeDelete.qml').read_text(encoding='utf-8')
# The device receives one authored source string. Inline the component once
# so each new TrackView instantiates compiled QML instead of reparsing it.
assert motion.count('SonyTrackRows {}') == 1
motion=motion.replace('SonyTrackRows {}',track_rows[track_rows.index('Item {'):])
home=(r/'resources/astrapod/SonyHomeMotion.qml').read_text(encoding='utf-8')
assert motion.count('SonyHomeMotion{}') == 1
motion=motion.replace('SonyHomeMotion{}',home[home.index('Flickable {'):])
album=(r/'resources/astrapod/SonyAlbumFlow.qml').read_text(encoding='utf-8')
assert motion.count('SonyAlbumFlow{}') == 1
motion=motion.replace('SonyAlbumFlow{}',album[album.index('Item {'):])
body='''try {
var root=swipeItem.parent;
var fingerprint="__ZX300_SHELL_SHA256__";
function mounted(item,name){
 if(!item||item.objectName!==name||item.rootItem!==root)return false;
 for(var p=item.parent,d=0;p&&d<32;p=p.parent,d++)if(p===root)return true;
 return false;
}
function complete(a){
 if(!a||a.objectName!=="ZX300NativeCloud"||a.parent!==root||
    a.shellFingerprint!==fingerprint||a.api!==launchUrl.slice(0,-4))return false;
 var b=a.shellNativePage,e=a.shellEntry,d=a.shellWebDav,m=a.shellMotion,s=a.shellSearch,del=a.shellDelete;
 return mounted(b,"ZX300SonyNativePageBridge")&&b.nativeApp===a&&b.swipe===swipeItem&&!b.stopped&&
        mounted(e,"ZX300SonyCloudEntry")&&e.nativeApp===a&&e.swipe===swipeItem&&e.launchUrl===launchUrl&&
        mounted(d,"ZX300SonyWebDavEntry")&&d.nativeApp===a&&d.swipe===swipeItem&&
        mounted(m,"ZX300SonyScrollMotion")&&m.swipe===swipeItem&&m.style===viewstyle&&m.preserveNativePageMotion===true&&
        mounted(s,"ZX300SonyNativeSearch")&&s.nativeApp===a&&s.swipe===swipeItem&&
        mounted(del,"ZX300SonyNativeDelete")&&del.nativeApp===a&&del.swipe===swipeItem;
}
// A late acknowledgement may redeliver the same shell. Preserve all live
// objects and acknowledge this delivery's tag only after validating the set.
for(var n=0;n<root.children.length;n++){
 var current=root.children[n];
 if(current&&current.objectName==="ZX300NativeCloud"&&current.shellReady===true&&complete(current))
    return "ZX300_CLOUD_"+"READY_"+tag;
}
function collect(p,d,a){if(!p||d>12)return;if(p.objectName==="ZX300SonyNativePageBridge"||p.objectName==="ZX300SonyWebDavEntry"||p.objectName==="ZX300SonyCloudEntry"||p.objectName==="ZX300NativeCloud"||p.objectName==="ZX300SonyScrollMotion"||p.objectName==="ZX300SonyPageMotion"||p.objectName==="ZX300SonyTrackRows"){a.push(p);return;}var c=p.children||[];for(var i=0;i<c.length;i++)collect(c[i],d+1,a);}
var old=[];collect(root,0,old);
// The library may reparent our entries below the legacy tree scan's limit.
// Follow only the registered shell's own links, without scanning deeper.
function reclaim(owner,item,name){
 if(!mounted(item,name)||old.indexOf(item)>=0)return;
 if(name==="ZX300SonyScrollMotion"?item.swipe===swipeItem:item.nativeApp===owner)old.push(item);
}
for(var i=0,count=old.length;i<count;i++){
 var owner=old[i];
 if(owner.objectName!=="ZX300NativeCloud"||owner.parent!==root||!owner.shellFingerprint)continue;
 reclaim(owner,owner.shellEntry,"ZX300SonyCloudEntry");
 reclaim(owner,owner.shellWebDav,"ZX300SonyWebDavEntry");
 reclaim(owner,owner.shellNativePage,"ZX300SonyNativePageBridge");
 reclaim(owner,owner.shellMotion,"ZX300SonyScrollMotion");
 reclaim(owner,owner.shellSearch,"ZX300SonyNativeSearch");
 reclaim(owner,owner.shellDelete,"ZX300SonyNativeDelete");
}
for(var i=0;i<old.length;i++){
 if(old[i].objectName==="ZX300NativeCloud"&&old[i].shellReady===true)old[i].shellReady=false;
 old[i].visible=false;if(typeof old[i].uninstall==="function")old[i].uninstall();old[i].destroy();
}
var app=Qt.createQmlObject('''+qml_json(app)+''',root,"ZX300NativeCloud.qml");
app.api=launchUrl.slice(0,-4);
app.shellFingerprint=fingerprint;
app.pinyin='''+(r/'resources/sony-cloud/Pinyin.json').read_text(encoding='utf-8')+''';
app.pinyinPhrases='''+(r/'resources/sony-cloud/PinyinPhrases.json').read_text(encoding='utf-8')+''';
var nativePage=Qt.createQmlObject('''+qml_json(native_page)+''',root,"ZX300SonyNativePageBridge.qml");
nativePage.rootItem=root;nativePage.swipe=swipeItem;nativePage.nativeApp=app;app.shellNativePage=nativePage;
var o=Qt.createQmlObject('''+qml_json(entry)+''',root,"ZX300SonyCloudEntry.qml");
o.rootItem=root;o.swipe=swipeItem;o.nativeApp=app;o.launchUrl=launchUrl;app.shellEntry=o;o.refresh();
var d=Qt.createQmlObject('''+qml_json(webdav)+''',root,"ZX300SonyWebDavEntry.qml");
d.rootItem=root;d.swipe=swipeItem;d.nativeApp=app;app.shellWebDav=d;d.refresh();
var motion=Qt.createQmlObject('''+qml_json(motion)+''',root,"ZX300SonyScrollMotion.qml");
// Qt 5.3 must retain Sony's original Animator targets across scene graph resume.
motion.preserveNativePageMotion=true;
motion.rootItem=root;motion.swipe=swipeItem;
motion.style=viewstyle;app.shellMotion=motion;
function findTouch(o,d){if(!o||d>3)return null;if(o.objectName==="SwipeGrid")return o;var c=o.children||[];for(var i=0;i<c.length;i++){var t=findTouch(c[i],d+1);if(t)return t;}return null;}
motion.touchGrid=findTouch(root,0);
motion.refresh();
var s=Qt.createQmlObject('''+qml_json(native_search)+''',root,"ZX300SonyNativeSearch.qml");
s.rootItem=root;s.swipe=swipeItem;s.nativeApp=app;app.shellSearch=s;s.attach();
var del=Qt.createQmlObject('''+qml_json(native_delete)+''',root,"ZX300SonyNativeDelete.qml");
del.rootItem=root;del.swipe=swipeItem;del.nativeApp=app;app.shellDelete=del;del.attach();
if(!complete(app))return "ZX300_CLOUD_ERROR: incomplete shell";
app.shellReady=true;
if(app.shellReady!==true)return "ZX300_CLOUD_ERROR: missing completion mark";
return "ZX300_CLOUD_"+"READY_"+tag;
} catch(e) { return "ZX300_CLOUD_ERROR: "+String(e); }
'''
# Hash the complete deterministic template, including the dictionaries, QML,
# drawing code and initialization logic, before filling its single digest slot.
slot='__ZX300_SHELL_SHA256__'
if body.count(slot)!=1:
    raise ValueError('Unexpected bundle fingerprint slot count')
fingerprint=hashlib.sha256(body.encode('utf-8')).hexdigest()
out.write_bytes(body.replace(slot,fingerprint).encode('utf-8'))
