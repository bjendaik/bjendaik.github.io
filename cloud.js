(()=>{'use strict';
const $=id=>document.getElementById(id),idOk=s=>typeof s==='string'&&/^[A-Za-z0-9_-]{1,80}$/.test(s),prefixOk=s=>typeof s==='string'&&s.length<=100&&/^[A-Za-z0-9_-]+(?:\/[A-Za-z0-9_-]+)*$/.test(s);
const clientId='web_'+crypto.randomUUID().replaceAll('-','').slice(0,24),devices=new Map(),pending=new Map();
let client=null,connected=false,subscribed=false,selected='',preferred='',restoreUntil=0,counter=0,config={},endpoint=null,prefix='',storageKey='',sessionOpen=false,sessionNote='',pageGone=false,activeView='overview';
function message(text,error=false){$('cloudMessage').textContent=text;$('cloudMessage').dataset.error=String(error)}
function validConfig(){try{const c=window.SOLAR_CLOUD_CONFIG;if(!c||typeof c.wssUrl!=='string'||!prefixOk(c.topicPrefix))throw Error();const u=new URL(c.wssUrl.trim());if(u.protocol!=='wss:'||u.username||u.password||u.hash||!u.hostname||u.hostname.toLowerCase().includes('your-emqx'))throw Error();endpoint=u.href;prefix=c.topicPrefix;storageKey='solarCloudV2:'+JSON.stringify([endpoint,prefix]);return true}catch{message('Trang chưa được cấu hình để kết nối.',true);$('cloudConnect').disabled=true;return false}}
const configured=validConfig();
if(configured){try{config=JSON.parse(localStorage.getItem(storageKey)||'{}')}catch{};if(!config||typeof config!=='object'||Array.isArray(config))config={};}
function ensure(id){if(!idOk(id))return null;if(!devices.has(id))devices.set(id,{id,state:null,descriptor:null,online:null,nonce:'',clockAt:0,clockUptime:0,epoch:0,hello:null});return devices.get(id)}
preferred=idOk(config.selected||'')?config.selected:'';delete config.devices;delete config.excluded;
function fillLogin(){
 $('cloudUsername').value=typeof config.username==='string'?config.username:'';
 $('cloudPassword').value=typeof config.password==='string'?config.password:'';
}
function save(){
 if(!configured)return;
 config.selected=preferred;config.group=group;
 try{localStorage.setItem(storageKey,JSON.stringify(config))}catch{message('Trình duyệt chưa lưu được thông tin đăng nhập.',true)}
}
function visible(){return !pageGone&&document.visibilityState!=='hidden'}
let group=['luxpower','smart_switch'].includes(config.group)?config.group:'';
const groupFor=entry=>entry?.descriptor?.device_type==='smart_switch'?'smart_switch':'luxpower';
const inGroup=entry=>!group||groupFor(entry)===group;
function online(entry){return !!(connected&&subscribed&&entry?.online===true&&entry.nonce&&entry.descriptor)}
function active(id,view){return visible()&&online(devices.get(id))&&id===selected&&(!view||view===activeView)}
const deviceTextMeasure=document.createElement('canvas').getContext('2d');
function sizeDeviceSelect(){const field=$('cloudDevice'),text=field.selectedOptions[0]?.textContent||'',style=getComputedStyle(field);if(!deviceTextMeasure)return;deviceTextMeasure.font=style.font||`${style.fontWeight} ${style.fontSize} ${style.fontFamily}`;const spacing=(parseFloat(style.letterSpacing)||0)*Math.max(0,text.length-1),chrome=24+parseFloat(style.paddingLeft)+parseFloat(style.paddingRight)+parseFloat(style.borderLeftWidth)+parseFloat(style.borderRightWidth);field.style.width=Math.ceil(deviceTextMeasure.measureText(text).width+spacing+chrome)+'px';field.title=text;}
window.addEventListener('resize',sizeDeviceSelect);document.fonts?.ready.then(sizeDeviceSelect);
function preferredLabel(entry){
 const name=entry.descriptor?.device_name||entry.state?.device_name;
 if(entry.descriptor?.device_type==='smart_switch')return 'Công tắc · '+(name||entry.id);
 if(!name||name===entry.id||name==='LuxPower '+entry.id.slice(-6))return 'LuxPower';
 return name;
}
function deviceLabel(id){
 const entry=devices.get(id);if(!entry)return 'LuxPower';
 const label=preferredLabel(entry);
 const siblings=[...devices.values()].filter(other=>online(other)&&preferredLabel(other)===label).map(other=>other.id).sort();
 return siblings.length>1?label+' ('+(siblings.indexOf(id)+1)+')':label;
}
function renderDevices(){
 const entries=[...devices.values()].filter(entry=>online(entry)&&inGroup(entry)),empty=new Option(entries.length?'Chọn thiết bị…':'Chưa có thiết bị online','');
 const picker=$('cloudDevice');
 picker.replaceChildren(empty,...entries.map(entry=>new Option(deviceLabel(entry.id),entry.id)));
 picker.value=online(devices.get(selected))?selected:'';picker.disabled=!entries.length;picker.hidden=!sessionOpen;
 $('cloudSections').hidden=!sessionOpen;
 $('cloudLux').setAttribute('aria-current',group==='luxpower'?'page':'false');
 $('cloudSwitch').setAttribute('aria-current',group==='smart_switch'?'page':'false');
 $('cloudBadge').textContent=subscribed?'Đã kết nối':sessionOpen?'Đang kết nối…':'Chưa đăng nhập';
 $('cloudBadge').dataset.online=String(subscribed);
 $('cloudConnectPanel').hidden=sessionOpen;$('cloudDisconnect').hidden=!sessionOpen;
 $('cloudEmpty').hidden=!sessionOpen||!$('cloudFrame').hidden;
 $('cloudEmpty').textContent=sessionNote||(subscribed?(group==='smart_switch'?'Chưa có Smart Switch online. Kết nối ESP32 công tắc vào cùng MQTT để điều khiển.':group==='luxpower'?'Chưa có biến tần online.':'Chưa có thiết bị online.'):'Đang kết nối lại…');
 if(sessionOpen)sizeDeviceSelect();
}
function clearSelection(reason){const old=selected;selected='';activeView='overview';if(old)clearPending(reason,job=>job.deviceId===old);$('cloudFrame').hidden=true;$('cloudFrame').srcdoc='';$('cloudEmpty').hidden=!sessionOpen;}
function reconcileDevices(){if(selected&&(!online(devices.get(selected))||!inGroup(devices.get(selected))))clearSelection('Thiết bị đã offline hoặc chuyển mục; dừng đọc dữ liệu.');const desired=devices.get(preferred),restore=online(desired)&&inGroup(desired)&&performance.now()<restoreUntil,target=restore?preferred:selected||[...devices.values()].find(entry=>online(entry)&&inGroup(entry))?.id||'';if(target&&target!==selected)choose(target);renderDevices();}
function openGroup(next){if(!sessionOpen||!['luxpower','smart_switch'].includes(next))return;if(group===next)return;group=next;restoreUntil=0;preferred='';clearSelection('Đã đổi mục; dừng đọc máy trước.');reconcileDevices();save();}
$('cloudLux').onclick=()=>openGroup('luxpower');
$('cloudSwitch').onclick=()=>openGroup('smart_switch');

function noticeFrame(){try{$('cloudFrame').contentWindow?.dispatchEvent(new CustomEvent('solarcloud:visibility',{detail:{active:active(selected)}}))}catch{}}
function iframeHtml(raw,id,registers=false){
 if(registers)raw=raw.replace('<body>','<body class="embedded">');
 else if(groupFor(devices.get(id))==='luxpower'){const marker='<a class="nav-item" href="#fan"';raw=raw.replace(marker,`<a class="nav-item" href="#smart-switch" onclick="event.preventDefault();window.SolarCloud.openGroup('smart_switch')"><svg class="icon"><use href="#ico-settings"/></svg>Smart Switch</a>`+marker);}
 const boot=`<script>window.SolarCloud=parent.SolarCloud;window.LUX_REMOTE={deviceId:${JSON.stringify(id)},registerPage:()=>window.SolarCloud.registerPage(${JSON.stringify(id)})};window.fetch=(url,opt)=>window.SolarCloud.fetch(${JSON.stringify(id)},url,opt);window.addEventListener('click',async e=>{const a=e.target.closest?.('a[href^="/api/"]');if(!a)return;e.preventDefault();const tab=window.open('about:blank','_blank');if(tab)tab.opener=null;try{const res=await fetch(a.getAttribute('href'));if(!res.ok)throw Error('Không đọc được API JSON');const url=URL.createObjectURL(new Blob([await res.text()],{type:'application/json;charset=utf-8'}));if(tab)tab.location=url;else{const link=document.createElement('a');link.href=url;link.download='solar-registers.json';link.click()}setTimeout(()=>URL.revokeObjectURL(url),60000)}catch(error){if(tab)tab.document.body.textContent=error.message}});<\/script>`;
 return raw.replace('<head>','<head>'+boot).replace('__TOKEN__','mqtt-transport');
}
function choose(id,userChoice=false){if(!online(devices.get(id)))return;if(userChoice){preferred=id;restoreUntil=0;}else if(!preferred)preferred=id;const old=selected;if(old&&old!==id)clearPending('Đã chuyển thiết bị; dừng đọc máy trước.',job=>job.deviceId===old);selected=id;group=groupFor(devices.get(id));activeView='overview';$('cloudFrame').srcdoc=iframeHtml(devices.get(id).descriptor?.device_type==='smart_switch'?window.SOLAR_SWITCH:window.SOLAR_DASHBOARD,id);$('cloudFrame').hidden=false;$('cloudEmpty').hidden=true;renderDevices();save()}
$('cloudDevice').onchange=()=>{if($('cloudDevice').value)choose($('cloudDevice').value,true)};
function clearPending(reason,predicate=()=>true){for(const [key,job]of pending)if(predicate(job)){pending.delete(key);job.finish();job.reject(Error(reason))}}
function invalidate(entry,forgetNonce=false){entry.clockAt=0;entry.hello=null;entry.epoch++;if(forgetNonce)entry.nonce='';}
function disconnect(reason='Đã ngắt kết nối.',error=false){
 const old=client;client=null;connected=subscribed=sessionOpen=false;sessionNote='';
 config.signedOut=true;save();
 for(const entry of devices.values()){invalidate(entry,true);entry.online=null;}
 clearPending(reason);clearSelection(reason);if(old)old.end(true);
 fillLogin();renderDevices();message(reason,error);noticeFrame();
}
$('cloudDisconnect').onclick=()=>disconnect();
$('cloudForget').onclick=()=>{delete config.username;delete config.password;disconnect('Đã quên tài khoản trên trình duyệt này.');$('cloudUsername').focus()};
function handleMessage(topic,payload,packet){
 if(payload.length>65536||!topic.startsWith(prefix+'/'))return;const chunks=topic.slice(prefix.length+1).split('/'),id=chunks[0];if(!idOk(id))return;
 let data;try{data=JSON.parse(new TextDecoder().decode(payload))}catch{return}if(!data||data.device_id!==id)return;
 if(chunks[1]==='state'&&chunks.length===2){const entry=ensure(id),nonce=data.mqtt?.rpc_nonce;if(typeof nonce!=='string'||!nonce.length)return;if(entry.nonce!==nonce){invalidate(entry);clearPending('Thiết bị đã đổi phiên; đang đồng bộ lại.',job=>job.deviceId===id);entry.nonce=nonce;}entry.descriptor=data;reconcileDevices();return;}
 if(chunks[1]==='availability'&&chunks.length===2){const entry=ensure(id);entry.online=data.online===true;if(!entry.online){invalidate(entry,true);clearPending('Thiết bị tạm offline. Đợi kết nối lại.',job=>job.deviceId===id)}reconcileDevices();return;}
 if(chunks[1]==='rpc'&&chunks[2]==='response'&&chunks[3]===clientId&&chunks.length===4&&!packet.retain){
  const job=pending.get(id+'/'+data.id);if(!job||job.deviceId!==id||!Number.isInteger(data.part)||!Number.isInteger(data.parts)||data.parts<1||data.parts>32||data.part<0||data.part>=data.parts||!Number.isInteger(data.status)||data.status<100||data.status>599||typeof data.data!=='string'||data.data.length>4096||data.encoding!=='base64')return;
  if(job.parts!==null&&(job.parts!==data.parts||job.code!==data.status))return;job.parts=data.parts;job.code=data.status;try{job.chunks[data.part]=Uint8Array.from(atob(data.data),c=>c.charCodeAt(0))}catch{return}
  if(Object.keys(job.chunks).length!==job.parts)return;const bytes=Array.from({length:job.parts},(_,i)=>job.chunks[i]),length=bytes.reduce((n,b)=>n+b.length,0);if(length>65536)return;const merged=new Uint8Array(length);let offset=0;for(const part of bytes){merged.set(part,offset);offset+=part.length}const body=new TextDecoder().decode(merged);
  pending.delete(id+'/'+data.id);job.finish();try{job.resolve(new Response(body,{status:job.code,headers:{'Content-Type':'application/json'}}))}catch{job.reject(Error('Phản hồi không hợp lệ.'))}
 }
}
function request(entry,command,signal){
 if(!active(entry.id))return Promise.reject(Error('Chỉ đọc dữ liệu khi đang mở thiết bị và tab GitHub Pages.'));
 return new Promise((resolve,reject)=>{const key=entry.id+'/'+command.id;let timer;const abort=()=>{if(pending.delete(key)){finish();reject(new DOMException('Aborted','AbortError'))}},finish=()=>{clearTimeout(timer);signal?.removeEventListener('abort',abort)};if(signal?.aborted){reject(new DOMException('Aborted','AbortError'));return}timer=setTimeout(()=>{pending.delete(key);finish();reject(Error('Hết thời gian chờ ESP32. Đọc lại trạng thái trước khi gửi lại cài đặt.'))},25000);pending.set(key,{resolve,reject,finish,deviceId:entry.id,parts:null,chunks:{},code:500});signal?.addEventListener('abort',abort,{once:true});client.publish(prefix+'/'+entry.id+'/rpc/request',JSON.stringify(command),{qos:1,retain:false},error=>{if(error&&pending.delete(key)){finish();reject(Error('Không gửi được yêu cầu.'))}});
 });
}
async function hello(entry){
 if(entry.clockAt&&performance.now()-entry.clockAt<20000)return;
 if(entry.hello)return entry.hello;
 const epoch=entry.epoch;entry.hello=(async()=>{if(!entry.nonce)throw Error('Đang chờ thiết bị kết nối.');if(entry.online===false)throw Error('Thiết bị đang offline.');const expected=entry.nonce,command={id:clientId+'_'+(++counter),client_id:clientId,device_id:entry.id,nonce:expected,kind:'hello'},res=await request(entry,command);if(!res.ok)throw Error('Không đồng bộ được phiên ESP32.');const body=await res.json();if(entry.epoch!==epoch||body.device_id!==entry.id||body.mqtt?.rpc_nonce!==expected||!Number.isInteger(body.uptime_ms)||body.uptime_ms<0)throw Error('Phiên thiết bị đã thay đổi; hãy chờ rồi thử lại.');entry.clockUptime=body.uptime_ms;entry.clockAt=performance.now();entry.online=true;renderDevices()})();const promise=entry.hello;try{return await promise}finally{if(entry.hello===promise)entry.hello=null}
}
function connect(credentials,remembered=false){
 if(!configured||client)return;
 const {username,password}=credentials;
 if(!username||!password){message('Nhập tài khoản và mật khẩu.',true);return;}
 let authenticated=remembered;
 sessionOpen=true;sessionNote='Đang kết nối…';
 clearPending('Đang đổi kết nối.');connected=subscribed=false;
 for(const entry of devices.values()){invalidate(entry,true);entry.online=null;}
 clearSelection('Đang kết nối.');
 $('cloudUsername').value=$('cloudPassword').value='';renderDevices();
 function connectionError(text){
  if(!authenticated){disconnect(text,true);$('cloudUsername').value=username;return;}
  sessionNote=text+' Nhấn Ngắt kết nối nếu muốn đăng nhập lại.';renderDevices();
 }
 let instance;
 try{instance=mqtt.connect(endpoint,{protocolVersion:4,username,password,clientId,clean:true,reconnectPeriod:3000,connectTimeout:15000,keepalive:20,resubscribe:false,queueQoSZero:false});}
 catch{connectionError('Không thể mở kết nối.');return;}
 client=instance;
 instance.on('connect',()=>{
  if(client!==instance)return;connected=true;subscribed=false;restoreUntil=performance.now()+1500;
  for(const entry of devices.values()){invalidate(entry,true);entry.online=null;}
  instance.subscribe([prefix+'/+/state',prefix+'/+/availability',prefix+'/+/rpc/response/'+clientId],{qos:1},(error,granted)=>{
   if(client!==instance)return;
   if(error||granted?.some(g=>g.qos===128)){connectionError('Tài khoản chưa có quyền xem thiết bị.');return;}
   subscribed=authenticated=true;sessionNote='';config.username=username;config.password=password;config.signedOut=false;save();
   reconcileDevices();noticeFrame();
  });
  renderDevices();
 });
 instance.on('message',(topic,payload,packet)=>{if(client===instance)handleMessage(topic,payload,packet)});
 instance.on('error',()=>{if(client===instance)connectionError('Không thể xác thực hoặc kết nối.')});
 instance.on('close',()=>{
  if(client!==instance)return;
  connected=subscribed=false;
  for(const entry of devices.values()){invalidate(entry,true);entry.online=null;}
  clearPending('Mất kết nối. Kiểm tra trạng thái trước khi gửi lại.');clearSelection('Mất kết nối.');
  if(!sessionNote||sessionNote==='Đang kết nối…')sessionNote='Mất kết nối, đang tự nối lại…';
  renderDevices();noticeFrame();
 });
}
$('cloudConnectForm').onsubmit=e=>{e.preventDefault();connect({username:$('cloudUsername').value.trim(),password:$('cloudPassword').value})};
window.SolarCloud={
 active,openGroup,deviceLabel,intervalMs(id){const seconds=Number(devices.get(id)?.descriptor?.mqtt?.interval_seconds);return Number.isInteger(seconds)&&seconds>=1&&seconds<=60?seconds*1000:1000},setView(id,view){if(id===selected&&typeof view==='string')activeView=view},
 registerPage:id=>iframeHtml(window.SOLAR_REGISTERS,id,true),
 async fetch(id,input,options={}){
  const url=new URL(String(input),'https://solar.invalid'),path=url.pathname;if(!path.startsWith('/api/')||path==='/api/firmware/upload')throw Error('API này chỉ có trên ESP32 trong LAN.');
  if(!active(id))throw Error('Tab hoặc thiết bị này chưa được mở để đọc dữ liệu.');const requestedView=activeView,entry=devices.get(id);if(!entry)throw Error('Thiết bị chưa có trong danh sách.');await hello(entry);if(!active(id,requestedView))throw Error('Đã chuyển menu hoặc dừng đọc thiết bị.');
  const method=String(options?.method||'GET').toUpperCase(),requestId=clientId+'_'+(++counter),args=Object.fromEntries(url.searchParams),headers=new Headers(options?.headers||{});let body='';
  if(options?.body){if(typeof options.body==='string'&&headers.get('Content-Type')?.startsWith('application/json'))body=options.body;else if(typeof options.body.entries==='function')for(const [key,value]of options.body.entries())args[key]=String(value);else for(const [key,value]of new URLSearchParams(String(options.body)))args[key]=value;}
  const estimate=(entry.clockUptime+(performance.now()-entry.clockAt)+30000)>>>0,nonce=entry.nonce,command={id:requestId,client_id:clientId,device_id:id,nonce,expires_ms:estimate,method,path,args,body,content_type:body?'application/json':'application/x-www-form-urlencoded'};
  const response=await request(entry,command,options?.signal);if(path==='/api/status'&&method==='GET'&&response.ok){try{const state=await response.clone().json();if(entry.nonce===nonce&&state.device_id===id){entry.state=state;if(Number.isInteger(state.uptime_ms)){entry.clockUptime=state.uptime_ms;entry.clockAt=performance.now()}entry.online=true;renderDevices()}}catch{}}
  return response;
 }
};
document.addEventListener('visibilitychange',()=>{if(!visible())clearPending('Tab đã ẩn; dừng tải dữ liệu MQTT.');noticeFrame()});
window.addEventListener('pagehide',()=>{pageGone=true;clearPending('Đã đóng trang.');noticeFrame();const old=client;client=null;connected=subscribed=false;if(old)old.end(true)});
function restoreSession(){
 if(configured&&config.username&&config.password&&!config.signedOut){connect(config,true);return;}
 sessionOpen=false;fillLogin();renderDevices();
}
window.addEventListener('pageshow',e=>{if(e.persisted){pageGone=false;restoreSession()}});
restoreSession();
})();
