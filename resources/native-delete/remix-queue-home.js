(function(){
 var root=swipeItem; while(root.parent) root=root.parent;
 function find(o,f,n){if(!o||n>30000)return null;if(f(o))return o;var c=o.children||[];for(var i=0;i<c.length;i++){var r=find(c[i],f,n+1);if(r)return r;}return null;}
 var b=find(root,function(o){return o.objectName==='FunctionTopButton'&&o.visible!==false;},0);
 if(b&&typeof b.clicked==='function'){b.clicked(null);return 'HOME_OK';}
 return 'HOME_NO_BUTTON '+screenController.currentScreenID;
})()
