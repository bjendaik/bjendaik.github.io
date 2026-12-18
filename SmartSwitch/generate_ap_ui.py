"""Generate local relay UI from the exact Solar Cloud Smart Switch dashboard."""
from pathlib import Path

root=Path(__file__).resolve().parent
html=(root.parent/'smart-switch.html').read_text(encoding='utf-8')
bar='''<nav class="bar" style="margin-bottom:14px"><span class="muted">AP · điều khiển trực tiếp</span><a href="/settings" style="color:#e9c16c">Cài Wi-Fi / MQTT</a><button type="button" id="syncClock">Đồng bộ giờ điện thoại</button></nav>
<p class="muted" style="margin-bottom:12px">Nếu ESP32 mất nguồn và chưa đồng bộ NTP, bấm đồng bộ giờ để chạy lịch. Không cần Internet.</p>'''
assert html.count('<body><main>')==1
html=html.replace('<body><main>','<body><main>'+bar,1)
html=html.replace("function updateButtons(){", "function updateButtons(){$('syncClock').disabled=busy||!loaded||editId!==null;",1)
# Show the actual digital voltage level at the ESP32 pad, not contact feedback.
marker="  const box=el('div',undefined,'schedule-summary');"
assert marker in html
html=html.replace(marker,"""  if(r.gpio_ready===false)card.append(el('p','Lỗi khởi tạo GPIO; xem Serial Monitor.','muted'));
  else if(r.gpio_level===0||r.gpio_level===1)card.append(el('p','Đọc chân GPIO: '+(r.gpio_level===1?'HIGH (≈3,3 V)':'LOW (≈0 V)')+(r.gpio_ok?'':' · Mức đọc không khớp lệnh!'),'muted'));
"""+marker,1)
html=html.replace("read();plan();", """
$('syncClock').onclick=()=>write('/api/time',{epoch:Math.floor(Date.now()/1000)},'Đã đồng bộ giờ điện thoại.');
read();plan();
""",1)
assert "$('syncClock').onclick" in html and "$('syncClock').disabled" in html and ')SSAPHTML"' not in html
(root/'src/ap_dashboard.h').write_text('#pragma once\n// Generated from smart-switch.html by generate_ap_ui.py.\nstatic const char AP_DASHBOARD_HTML[] PROGMEM = R"SSAPHTML('+html+')SSAPHTML";\n',encoding='utf-8')
