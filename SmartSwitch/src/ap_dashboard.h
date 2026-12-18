#pragma once
// Generated from smart-switch.html by generate_ap_ui.py.
static const char AP_DASHBOARD_HTML[] PROGMEM = R"SSAPHTML(<!doctype html>
<html lang="vi"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Smart Switch</title>
<style>
:root{color-scheme:dark;--bg:#0c131a;--card:#14212a;--line:#30444e;--muted:#9fb3b8;--accent:#e9c16c;--green:#62d7a0}
*{box-sizing:border-box}body{margin:0;color:#e8f0f3;background:var(--bg);font:14px/1.45 system-ui,sans-serif}main{max-width:1100px;margin:auto;padding:20px}h1{font-size:22px;margin:0}h2{font-size:17px;margin:0}p{margin:6px 0}button,input,select{font:inherit;color:inherit}button,input,select{background:#0e1920;border:1px solid var(--line);border-radius:8px;padding:9px 12px}button{cursor:pointer}button:disabled{opacity:.5;cursor:wait}button.primary{background:var(--accent);border-color:var(--accent);color:#172026;font-weight:700}button.danger{color:#ffacac}button.power{min-width:88px;font-weight:700}button.power.on{color:#062719;background:var(--green);border-color:var(--green)}button:focus-visible,input:focus-visible,select:focus-visible{outline:2px solid var(--accent);outline-offset:2px}.bar,.row{display:flex;align-items:center;justify-content:space-between;gap:10px;flex-wrap:wrap}.muted,small{color:var(--muted)}.status{min-height:24px;color:var(--muted);margin:12px 0}.status[data-error=true]{color:#ffb4b4}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(270px,1fr));gap:14px}.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:16px;min-width:0}.state{font-size:21px;font-weight:bold}.state.on{color:var(--green)}.relay-name{overflow-wrap:anywhere}.schedule-summary{padding:10px 0;border-top:1px solid var(--line);margin-top:12px}.eventline{display:flex;gap:8px;align-items:center;margin:6px 0;font-size:13px}.eventline span:last-child{margin-left:auto;color:var(--muted);text-align:right}.empty{padding:30px;text-align:center;border:1px dashed var(--line);border-radius:14px}.editor{background:var(--card);padding:16px;border-radius:14px;border:1px solid var(--line);margin-top:14px}.fields{display:grid;grid-template-columns:2fr 1fr 1fr;gap:10px;margin:14px 0}.field{display:flex;flex-direction:column;gap:6px;min-width:0}.field input,.field select{width:100%;min-width:0}.schedule{border:1px solid var(--line);border-radius:10px;padding:12px;margin:8px 0}.days{display:flex;gap:5px;flex-wrap:wrap;margin-top:8px}.days label{padding:5px 8px;background:#0c131a;border:1px solid var(--line);border-radius:7px;display:flex;align-items:center;gap:4px}.days input{accent-color:var(--accent)}.schedule .row{justify-content:flex-start}.schedule .remove{margin-left:auto}.actions{display:flex;gap:8px;justify-content:flex-end;flex-wrap:wrap;margin-top:15px}button[hidden],section[hidden],div[hidden]{display:none!important}@media(max-width:600px){main{padding:12px}.fields{grid-template-columns:1fr 1fr}.field:first-child{grid-column:1/-1}.grid{grid-template-columns:1fr}.bar h1{font-size:20px}}
</style></head>
<body><main><nav class="bar" style="margin-bottom:14px"><span class="muted">AP · điều khiển trực tiếp</span><a href="/settings" style="color:#e9c16c">Cài Wi-Fi / MQTT</a><button type="button" id="syncClock">Đồng bộ giờ điện thoại</button></nav>
<p class="muted" style="margin-bottom:12px">Nếu ESP32 mất nguồn và chưa đồng bộ NTP, bấm đồng bộ giờ để chạy lịch. Không cần Internet.</p>
<div class="bar"><div><h1>Công tắc thông minh</h1><p class="muted" id="deviceInfo">ESP32 Classic</p></div><button class="primary" id="add" disabled>+ Thêm relay</button></div>
<div id="status" class="status" role="status" aria-live="polite">Đang đọc thiết bị…</div>
<section id="editor" class="editor" hidden><form id="form"><div class="bar"><h2 id="editorTitle">Cài đặt relay</h2><button type="button" id="cancel">Đóng</button></div>
<div class="fields"><label class="field">Tên relay<input id="name" maxlength="40" required placeholder="Ví dụ: Đèn sân"></label><label class="field">GPIO<select id="gpio" required></select></label><label class="field">Mức kích<select id="polarity"><option value="low">LOW</option><option value="high">HIGH</option></select></label></div>
<p class="muted">Thay GPIO hoặc mức kích sẽ đặt relay về TẮT. Ngắt tải khi cấu hình phần cứng.</p>
<div class="bar"><h2>Lịch bật/tắt</h2><button type="button" id="addEvent">+ Thêm mốc giờ</button></div>
<p class="muted">Tối đa 8 mốc/relay, giờ Việt Nam (UTC+7). Lệnh thủ công giữ đến mốc tiếp theo.</p><div id="events"></div>
<div class="actions"><button type="button" class="danger" id="delete" hidden>Xóa relay</button><button type="submit" class="primary" id="save">Lưu cài đặt</button></div></form></section>
<div class="grid" id="relays"></div>
<div class="empty muted" id="empty" hidden>Chưa có relay. Chọn “Thêm relay” để khai báo GPIO và lịch.</div>
</main>
<script>
(()=>{'use strict';
const $=id=>document.getElementById(id), id=window.LUX_REMOTE.deviceId, pins=[13,14,18,19,21,22,23,25,26,27,32,33],days=['CN','T2','T3','T4','T5','T6','T7'];
let relays=[],editId=null,loaded=false,busy=false,reading=false,timer=null,cooldownTimer=null,alive=true;
const el=(tag,text,cls)=>{const n=document.createElement(tag);if(text!==undefined)n.textContent=text;if(cls)n.className=cls;return n};
function showStatus(text,error=false){$('status').textContent=text;$('status').dataset.error=String(error)}
const timeText=n=>String(Math.floor(n/60)).padStart(2,'0')+':'+String(n%60).padStart(2,'0');
const daysText=m=>m===127?'Hằng ngày':days.filter((_,i)=>m&(1<<i)).join(' · ');
function updateButtons(){$('syncClock').disabled=busy||!loaded||editId!==null;clearTimeout(cooldownTimer);$('add').disabled=busy||!loaded||relays.length>=8||editId!==null;$('save').disabled=busy;$('delete').disabled=busy;$('cancel').disabled=busy;$('addEvent').disabled=busy||$('events').children.length>=8;let next=Infinity;const now=performance.now();for(const b of $('relays').querySelectorAll('button')){const r=b.dataset.relay!==undefined?relays.find(r=>String(r.id)===b.dataset.relay):null;const remaining=r?Math.max(0,(r.cooldownUntil||0)-now):0;b.disabled=busy||editId!==null||remaining>0;if(remaining>0)next=Math.min(next,remaining);}if(Number.isFinite(next))cooldownTimer=setTimeout(updateButtons,Math.ceil(next)+5);}

function render(){
 const f=document.createDocumentFragment();
 for(const r of relays){
  const card=el('article',undefined,'card'),head=el('div',undefined,'row'),left=el('div');
  left.append(el('h2',r.name,'relay-name'),el('small','GPIO '+r.gpio+' · Kích '+(r.active_low?'LOW':'HIGH')));
  const power=el('button',r.on?'Tắt':'Bật','power'+(r.on?' on':''));power.type='button';power.dataset.relay=String(r.id);power.setAttribute('aria-label',(r.on?'Tắt ':'Bật ')+r.name);power.onclick=()=>write('/api/switch/set',{id:r.id,on:!r.on},'Đã cập nhật relay.');head.append(left,power);card.append(head,el('div',r.on?'ĐANG BẬT':'ĐANG TẮT','state'+(r.on?' on':'')));
  if(r.gpio_ready===false)card.append(el('p','Lỗi khởi tạo GPIO; xem Serial Monitor.','muted'));
  else if(r.gpio_level===0||r.gpio_level===1)card.append(el('p','Đọc chân GPIO: '+(r.gpio_level===1?'HIGH (≈3,3 V)':'LOW (≈0 V)')+(r.gpio_ok?'':' · Mức đọc không khớp lệnh!'),'muted'));
  const box=el('div',undefined,'schedule-summary');box.append(el('small','Lịch hẹn giờ'));
  for(const s of r.schedules){const line=el('div',undefined,'eventline');line.append(el('strong',timeText(s.minute)),el('span',s.on?'Bật':'Tắt'),el('span',daysText(s.days)+(s.enabled?'':' · Tạm dừng')));box.append(line)}
  if(!r.schedules.length)box.append(el('p','Chưa có lịch','muted'));
  const edit=el('button','Cài đặt');edit.type='button';edit.onclick=()=>openEditor(r.id);box.append(edit);card.append(box);f.append(card);
 }
 $('relays').replaceChildren(f);$('empty').hidden=!loaded||relays.length>0;updateButtons();
}
function apply(s){if(s.device_id!==id||s.device_type!=='smart_switch'||!Array.isArray(s.relays))throw Error('Phản hồi sai thiết bị.');relays=s.relays.map(r=>({...r,cooldownUntil:performance.now()+Math.max(0,Math.min(1000,Number(r.cooldown_ms)||0))})).sort((a,b)=>a.id-b.id);loaded=true;$('deviceInfo').textContent=(s.device_name||'ESP32 Classic')+' · '+(s.version||'')+' · '+(s.time_valid?'Đã đồng bộ giờ':'Chưa đồng bộ giờ; lịch chưa chạy');render();}
async function api(path,body){const r=await fetch(path,body===undefined?{}:{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});if(r.status===429)throw Error('Thao tác quá nhanh. Chờ ít nhất 1 giây giữa hai lần đóng/ngắt.');if(!r.ok){throw Error('Thiết bị từ chối yêu cầu ('+r.status+'). Kiểm tra GPIO, dữ liệu hoặc lịch trùng.')}return r.json()}
async function read(quiet=false){
 if(!alive||busy||reading||!parent.SolarCloud.active(id))return;
 reading=true;try{apply(await api('/api/status'));if(!quiet)showStatus('Đã kết nối · chỉ đọc thiết bị đang mở.');}
 catch(e){if(alive)showStatus(e.message,true)}finally{reading=false}
}
function plan(){clearInterval(timer);if(alive)timer=setInterval(()=>read(true),3000)}
async function write(path,body,note){
 if(busy||reading){showStatus('Đang đọc dữ liệu, thử lại sau giây lát.',true);return}
 if(!parent.SolarCloud.active(id)){showStatus('Thiết bị không còn online.',true);return}
 busy=true;updateButtons();showStatus('Đang gửi yêu cầu…');
 try{apply(await api(path,body));closeEditor();showStatus(note);}
 catch(e){showStatus(e.message+' Đọc lại trạng thái trước khi thử lại.',true);}
 finally{busy=false;updateButtons();await read(true)}
}
function closeEditor(){editId=null;$('editor').hidden=true;$('events').replaceChildren();render()}
function openEditor(slot){
 const existing=relays.find(r=>r.id===slot);editId=slot;$('editor').hidden=false;$('editorTitle').textContent=existing?'Cài đặt '+existing.name:'Thêm relay mới';$('name').value=existing?.name||('Relay '+(slot+1));$('polarity').value=existing?.active_low===false?'high':'low';$('gpio').replaceChildren(...pins.filter(p=>!relays.some(r=>r.id!==slot&&r.gpio===p)).map(p=>new Option('GPIO '+p,String(p))));if(existing)$('gpio').value=String(existing.gpio);$('delete').hidden=!existing;$('events').replaceChildren();for(const e of existing?.schedules||[])addEvent(e);updateButtons();$('editor').scrollIntoView?.({behavior:'smooth',block:'nearest'});
}
function addEvent(s={enabled:true,days:127,minute:360,on:true}){
 if($('events').children.length>=8)return;
 const box=el('div',undefined,'schedule'),row=el('div',undefined,'row'),enabled=el('input');enabled.type='checkbox';enabled.checked=s.enabled;enabled.className='enabled';const lab=el('label',' Hoạt động');lab.prepend(enabled);
 const time=el('input');time.type='time';time.required=true;time.value=timeText(s.minute);time.className='time';time.setAttribute('aria-label','Giờ thực hiện');
 const action=el('select');action.className='action';action.append(new Option('Bật','on'),new Option('Tắt','off'));action.value=s.on?'on':'off';action.setAttribute('aria-label','Hành động');
 const remove=el('button','Xóa','remove danger');remove.type='button';remove.onclick=()=>{box.remove();updateButtons()};row.append(lab,time,action,remove);
 const group=el('div',undefined,'days');days.forEach((d,i)=>{const l=el('label',d),c=el('input');c.type='checkbox';c.checked=Boolean(s.days&(1<<i));c.value=String(i);l.prepend(c);group.append(l)});box.append(row,group);$('events').append(box);updateButtons()
}
$('add').onclick=()=>{const n=Array.from({length:8},(_,i)=>i).find(i=>!relays.some(r=>r.id===i));if(n!==undefined)openEditor(n)};
$('cancel').onclick=closeEditor;$('addEvent').onclick=()=>addEvent();
$('delete').onclick=()=>{if(editId!==null&&confirm('Xóa relay này? Relay sẽ được tắt và bỏ GPIO.'))write('/api/switch/remove',{id:editId},'Đã xóa relay.')};
$('form').onsubmit=e=>{
 e.preventDefault();if(editId===null||busy)return;
 const name=$('name').value.trim();if(!name||new TextEncoder().encode(name).length>64){showStatus('Tên relay phải có 1–64 byte UTF-8.',true);return}
 const schedules=[...$('events').children].map(box=>{const [h,m]=box.querySelector('.time').value.split(':').map(Number);return{enabled:box.querySelector('.enabled').checked,minute:h*60+m,on:box.querySelector('.action').value==='on',days:[...box.querySelectorAll('.days input:checked')].reduce((mask,c)=>mask|(1<<Number(c.value)),0)}});
 if(schedules.some(s=>!s.days||!Number.isInteger(s.minute)||s.minute<0||s.minute>1439)){showStatus('Mỗi mốc cần giờ và ít nhất một ngày.',true);return}
 if(schedules.some((s,i)=>s.enabled&&schedules.slice(0,i).some(a=>a.enabled&&a.minute===s.minute&&(a.days&s.days)))){showStatus('Hai mốc hoạt động trùng giờ và ngày.',true);return}
 write('/api/switch/config',{id:editId,name,gpio:Number($('gpio').value),active_low:$('polarity').value==='low',schedules},'Đã lưu cài đặt relay.')
};
window.addEventListener('solarcloud:visibility',()=>{if(parent.SolarCloud.active(id))read(true);});
window.addEventListener('pagehide',()=>{alive=false;clearInterval(timer);clearTimeout(cooldownTimer)});

$('syncClock').onclick=()=>write('/api/time',{epoch:Math.floor(Date.now()/1000)},'Đã đồng bộ giờ điện thoại.');
read();plan();

})();
</script></body></html>
)SSAPHTML";
