"""Browser regression for the generated Solar Cloud page using an in-memory MQTT mock.
Run: python -m pip install playwright; python -m playwright install chromium;
     python SmartSwitch/test/cloud_mock_test.py
Set CHROMIUM_EXECUTABLE if using a system Chromium. No real network/broker access.
"""
import os
from pathlib import Path
from playwright.sync_api import sync_playwright, expect

ROOT = Path(__file__).resolve().parents[2]
html = (ROOT / "index.html").read_text(encoding="utf-8")
start = html.index("<script>/* MQTT.js")
end = html.index("</script>", start) + len("</script>")
MOCK = r"""<script>
(() => {
 const prefix = 'mock/lab', encoder = new TextEncoder(), relays = [];
 const dev = {
   switch_test:{device_id:'switch_test',device_type:'smart_switch',device_name:'Công tắc thử',version:'0.1.0-dev.7',mqtt:{rpc_nonce:'test_switch_nonce',interval_seconds:3}},
   lux_test:{device_id:'lux_test',device_name:'LuxPower thử',mqtt:{rpc_nonce:'test_lux_nonce',interval_seconds:3}}
 };
 const calls = []; window.__mock = {calls,relays};
 function state(id) {
   return {...dev[id], uptime_ms:Math.floor(performance.now()+5000),time_valid:true,timezone:'Asia/Ho_Chi_Minh',
     ...(id==='switch_test'?{relays:relays.map(r=>({...r,gpio_ready:true,gpio_level:Number(r.on!==r.active_low),gpio_expected:Number(r.on!==r.active_low),gpio_ok:true,cooldown_ms:r.changedAt===undefined?0:Math.max(0,Math.min(1000,r.changedAt+1000-performance.now()))}))}:{})};
 }
 window.mqtt={connect(url, options){
  const events={}, emit=(k,...args)=>events[k]?.(...args);
  const message=(topic,data,retain=false)=>emit('message',topic,encoder.encode(JSON.stringify(data)),{retain});
  const client={
    on(k,f){events[k]=f;return client},
    subscribe(topics,opts,cb){setTimeout(()=>{
      cb(null,topics.map(topic=>({topic,qos:1})));
      for(const id of Object.keys(dev)){
        message(prefix+'/'+id+'/state',dev[id],true);
        message(prefix+'/'+id+'/availability',{device_id:id,online:true},true);
      }
    },0)},
    publish(topic,payload,opts,cb){
      const c=JSON.parse(payload),id=c.device_id; calls.push({topic,...c});
      cb?.(null);
      let data, code=200;
      if(!dev[id]||topic!==prefix+'/'+id+'/rpc/request'||c.nonce!==dev[id].mqtt.rpc_nonce){
        code=400;data={error:'invalid mock transport'};
      }else if(c.kind==='hello'){
        data={device_id:id,uptime_ms:Math.floor(performance.now()+5000),mqtt:dev[id].mqtt};
      }else if(c.path==='/api/status'&&c.method==='GET'){data=state(id)}
      else if(id==='switch_test'&&c.method==='POST'){
        const b=JSON.parse(c.body);
        const i=relays.findIndex(r=>r.id===b.id);
        if(c.path==='/api/switch/config'){
          const next={...b,on:i>=0?relays[i].on:false};if(i<0)relays.push(next);else relays[i]=next;
        }else if(c.path==='/api/switch/set'&&i>=0){if(relays[i].on!==b.on&&relays[i].changedAt!==undefined&&performance.now()-relays[i].changedAt<1000)code=429;else if(relays[i].on!==b.on){relays[i].on=b.on;relays[i].changedAt=performance.now();}}
        else if(c.path==='/api/switch/remove'&&i>=0)relays.splice(i,1);
        else code=400;
        data=code===200?state(id):{error:'invalid mock operation'};
      }else{code=404;data={error:'unsupported mock operation'}}
      const raw=encoder.encode(JSON.stringify(data)),parts=Math.ceil(raw.length/1500);
      setTimeout(()=>{for(let part=0;part<parts;part++){
        const encoded=btoa(String.fromCharCode(...raw.slice(part*1500,(part+1)*1500)));
        message(prefix+'/'+id+'/rpc/response/'+options.clientId,{device_id:id,id:c.id,part,parts,status:code,encoding:'base64',data:encoded});
      }},10);
    },
    end(){setTimeout(()=>emit('close'),0)}
  };
  setTimeout(()=>emit('connect'),0); return client;
 }};
})();
</script>"""
html = html[:start] + MOCK + html[end:]

with sync_playwright() as pw:
    browser = pw.chromium.launch(executable_path=os.environ.get("CHROMIUM_EXECUTABLE") or None,
                                 args=["--no-sandbox"])
    page = browser.new_page()
    errors = []
    page.on("pageerror", lambda error: errors.append(str(error)))
    def route(r):
        if r.request.url == "http://localhost:8765/index.html":
            r.fulfill(status=200, content_type="text/html; charset=utf-8", body=html)
        elif r.request.url == "http://localhost:8765/config.js":
            r.fulfill(status=200,content_type="application/javascript",
                      body="window.SOLAR_CLOUD_CONFIG={wssUrl:'wss://mock.invalid/mqtt',topicPrefix:'mock/lab'};")
        else:
            r.abort()
    page.route("**/*", route)
    page.goto("http://localhost:8765/index.html")
    page.locator("#cloudUsername").fill("mock-user")
    page.locator("#cloudPassword").fill("mock-password")
    page.locator("#cloudConnect").click()
    expect(page.locator("#cloudDevice option[value='switch_test']")).to_have_text("Công tắc · Công tắc thử")
    expect(page.locator("#cloudSwitch")).to_have_attribute("aria-current","page")
    expect(page.locator("#cloudDevice option[value='lux_test']")).to_have_count(0)
    page.locator("#cloudDevice").select_option("switch_test")
    frame=page.frame_locator("#cloudFrame")
    expect(frame.locator("h1")).to_have_text("Công tắc thông minh")
    expect(frame.locator("#add")).to_be_enabled()
    frame.locator("#add").click()
    frame.locator("#name").fill("Đèn thử")
    frame.locator("#gpio").select_option("23")
    frame.locator("#polarity").select_option("high")
    frame.locator("#addEvent").click()
    frame.locator(".time").fill("07:30")
    frame.locator("#save").click()
    expect(frame.locator(".relay-name")).to_have_text("Đèn thử")
    expect(frame.locator(".eventline")).to_contain_text("07:30")
    expect(frame.locator(".card")).to_contain_text("Đọc chân GPIO: LOW")
    page.wait_for_timeout(120)
    frame.get_by_role("button", name="Bật Đèn thử").click()
    expect(frame.locator(".state")).to_have_text("ĐANG BẬT")
    expect(frame.get_by_role("button",name="Tắt Đèn thử")).to_be_disabled()
    expect(frame.get_by_role("button",name="Tắt Đèn thử")).to_be_enabled(timeout=2000)
    expect(frame.locator(".card")).to_contain_text("Đọc chân GPIO: HIGH")
    page.wait_for_timeout(120)
    frame.get_by_role("button", name="Tắt Đèn thử").click()
    expect(frame.locator(".state")).to_have_text("ĐANG TẮT")
    expect(frame.get_by_role("button",name="Bật Đèn thử")).to_be_disabled()
    expect(frame.get_by_role("button",name="Bật Đèn thử")).to_be_enabled(timeout=2000)
    expect(frame.locator(".card")).to_contain_text("Đọc chân GPIO: LOW")
    page.wait_for_timeout(120)
    frame.get_by_role("button", name="Cài đặt", exact=True).click()
    frame.locator(".time").fill("08:30")
    frame.locator("#save").click()
    expect(frame.locator(".eventline")).to_contain_text("08:30")
    page.wait_for_timeout(120)
    page.locator("#cloudLux").click()
    expect(page.locator("#cloudDevice option[value='lux_test']")).to_have_text("LuxPower thử")
    expect(page.locator("#cloudDevice option[value='switch_test']")).to_have_count(0)
    page.locator("#cloudDevice").select_option("lux_test")
    assert page.locator("#cloudFrame").get_attribute("srcdoc").find("Công tắc thông minh") == -1, "Wrong dashboard for inverter"
    assert page.evaluate("window.SolarCloud.active('lux_test')")
    assert not page.evaluate("window.SolarCloud.active('switch_test')")
    frame.locator("a[href='#smart-switch']").click()
    expect(page.locator("#cloudSwitch")).to_have_attribute("aria-current","page")
    expect(frame.locator(".eventline")).to_contain_text("08:30")
    page.wait_for_timeout(120)
    expect(frame.locator(".relay-name")).to_have_text("Đèn thử")
    frame.get_by_role("button", name="Cài đặt", exact=True).click()
    page.once("dialog", lambda d: d.accept())
    frame.locator("#delete").click()
    expect(frame.locator("#empty")).to_be_visible()
    calls=page.evaluate("window.__mock.calls")
    writes=[c for c in calls if c.get("path","").startswith("/api/switch/")]
    assert [c["path"] for c in writes]==["/api/switch/config","/api/switch/set","/api/switch/set","/api/switch/config","/api/switch/remove"], writes
    assert all(c["device_id"]=="switch_test" and c["topic"]=="mock/lab/switch_test/rpc/request" for c in writes)
    assert not errors, errors
    browser.close()
    print("PASS: device picker, GPIO configuration, weekly schedules, HIGH/LOW, ON/OFF, switch device, delete, isolated MQTT writes.")
