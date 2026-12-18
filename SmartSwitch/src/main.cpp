#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <sys/time.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <mqtt_client.h>
#include <esp_crt_bundle.h>
#include <esp_timer.h>
#include <esp_system.h>
#include <esp_arduino_version.h>
#include <mbedtls/base64.h>
#include <driver/gpio.h>
#include <time.h>
#include <atomic>
#include "schedule.h"
#include "ap_dashboard.h"

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Select ESP32 Dev Module (Classic), not ESP32-S3/C3."
#endif
#if ESP_ARDUINO_VERSION_MAJOR != 3 || ESP_ARDUINO_VERSION_MINOR != 3 || ESP_ARDUINO_VERSION_PATCH != 0
#error "Install ESP32 Arduino core 3.3.0."
#endif
#if ARDUINOJSON_VERSION_MAJOR != 7
#error "Install ArduinoJson 7.4.1."
#endif

constexpr int MAX_RELAYS=8, MAX_EVENTS=8, MAX_PACKET=6144;
constexpr char VERSION[]="0.1.0-dev.7";
struct Relay {
  bool configured=false, activeLow=true, on=false, gpioReady=false;
  uint8_t pin=0, count=0;
  uint64_t lastChangeMs=0;
  bool pendingSchedule=false, pendingOn=false;
  char name[65]={};
  ScheduleEvent events[MAX_EVENTS]={};
};
Relay relays[MAX_RELAYS];
Preferences prefs;
String deviceId, deviceName, wifiSsid, wifiPass, broker, mqttUser, mqttPass, prefix, rootTopic, requestTopic, availabilityTopic, lwt, nonce;
int port=8883;
String networkError;
constexpr char DEFAULT_BROKER[]="kd11e3a5.ala.asia-southeast1.emqxsl.com";
constexpr char DEFAULT_PREFIX[]="luxpower";
esp_mqtt_client_handle_t mqtt=nullptr;
std::atomic<bool> connected{false};
std::atomic<uint32_t> connectionEpoch{0}, subscribedEpoch{0};
uint32_t activeEpoch=0;
bool ready=false, provisioned=false;
QueueHandle_t requests;
int64_t lastMinute=-1;
struct Incoming { uint32_t epoch; char *data; };
struct Seen { String id; uint32_t expiry=0; };
Seen seen[64];
WebServer apServer(80);
bool apMode=false, storageReady=false;
String apToken, apSsid;
uint32_t apRestartAt=0, bootPressedAt=0, wifiLostAt=0;
void startAP();

bool validId(const String &s, size_t max=80) {
  if (!s.length() || s.length()>max) return false;
  for (size_t i=0;i<s.length();i++) {
    char c=s[i]; if (!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-')) return false;
  }
  return true;
}
bool validPrefix(const String &s) {
  if (!s.length() || s.length()>100) return false;
  int start=0;
  for (int i=0;i<=(int)s.length();i++) if(i==(int)s.length()||s[i]=='/') {
    if(!validId(s.substring(start,i),100)) return false;
    start=i+1;
  }
  return true;
}
bool validHost(const String &s) {
  if (!s.length() || s.length()>253) return false;
  for (size_t i=0;i<s.length();i++) {
    char c=s[i]; if (!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='-')) return false;
  }
  return true;
}
bool timeValid(){ return time(nullptr)>=1704067200; }
bool relayCooling(const Relay &r){return relayCooldownMs((uint64_t)(esp_timer_get_time()/1000),r.lastChangeMs)>0;}
bool setRelay(Relay &r, bool on) {
  if(!r.configured||!r.gpioReady)return false;
  const gpio_num_t pin=(gpio_num_t)r.pin;
  const int level=relayOutputLevel(on,r.activeLow);
  esp_err_t err=gpio_set_level(pin,level);
  if(err!=ESP_OK){
    Serial.printf("GPIO %u write error: %d\n",r.pin,(int)err);return false;
  }
  if(r.on!=on)r.lastChangeMs=(uint64_t)(esp_timer_get_time()/1000);
  r.on=on; // Commanded state, not relay-contact feedback.
  delayMicroseconds(30);
  int actual=gpio_get_level(pin);
  Serial.printf("GPIO %u | relay %s | expected %s | read %s%s\n",r.pin,on?"ON":"OFF",level?"HIGH":"LOW",actual?"HIGH":"LOW",actual==level?"":" | MISMATCH");
  return actual==level;
}
bool configurePin(Relay &r) {
  const gpio_num_t pin=(gpio_num_t)r.pin;
  r.gpioReady=false;r.on=false;
  // Disable the driver and preset the OFF latch before switching the IO mux.
  // External pull/driver must also keep the load off at reset and boot.
  if(gpio_set_direction(pin,GPIO_MODE_INPUT)!=ESP_OK||
     gpio_set_level(pin,relayOutputLevel(false,r.activeLow))!=ESP_OK){
    Serial.printf("GPIO %u preset failed\n",r.pin);return false;
  }
  gpio_config_t cfg={};
  cfg.pin_bit_mask=1ULL<<r.pin;
  cfg.mode=GPIO_MODE_INPUT_OUTPUT; // Push-pull output and pad readback.
  cfg.pull_up_en=GPIO_PULLUP_DISABLE;
  cfg.pull_down_en=GPIO_PULLDOWN_DISABLE;
  cfg.intr_type=GPIO_INTR_DISABLE;
  // gpio_config selects the GPIO function in IO MUX, unlike set_direction.
  esp_err_t err=gpio_config(&cfg);
  if(err!=ESP_OK){Serial.printf("GPIO %u config error: %d\n",r.pin,(int)err);return false;}
  r.gpioReady=true;r.lastChangeMs=(uint64_t)(esp_timer_get_time()/1000);
  return setRelay(r,false);
}
void disablePin(Relay &r) {
  if(!r.configured)return;
  if(r.gpioReady)setRelay(r,false);
  gpio_set_direction((gpio_num_t)r.pin,GPIO_MODE_INPUT);
  r.gpioReady=false;
}
bool parseRelay(JsonObjectConst o, Relay &r) {
  if(o.isNull() || !o["gpio"].is<int>() || !o["active_low"].is<bool>() ||
     !o["name"].is<const char*>() || !o["schedules"].is<JsonArrayConst>()) return false;
  int pin=o["gpio"].as<int>(); const char* name=o["name"];
  if(!allowedPin(pin) || !strlen(name) || strlen(name)>64) return false;
  JsonArrayConst a=o["schedules"].as<JsonArrayConst>();
  if(a.size()>MAX_EVENTS) return false;
  r=Relay{}; r.configured=true; r.pin=pin; r.activeLow=o["active_low"]; strlcpy(r.name,name,sizeof(r.name));
  for(JsonObjectConst s:a) {
    if(s.isNull()||!s["enabled"].is<bool>()||!s["days"].is<int>()||!s["minute"].is<int>()||!s["on"].is<bool>())return false;
    int days=s["days"].as<int>(), minute=s["minute"].as<int>();
    if(days<1||days>127||minute<0||minute>1439)return false;
    ScheduleEvent event{ s["enabled"].as<bool>(),(uint8_t)days,(uint16_t)minute,s["on"].as<bool>() };
    for(int i=0;i<r.count;i++)if(overlap(event,r.events[i]))return false;
    r.events[r.count++]=event;
  }
  return true;
}
void relayJson(JsonObject o, int i, const Relay &r, bool runtime) {
  o["id"]=i; o["name"]=r.name; o["gpio"]=r.pin; o["active_low"]=r.activeLow;
  if(runtime){
    o["on"]=r.on;o["gpio_ready"]=r.gpioReady;
    o["cooldown_ms"]=relayCooldownMs((uint64_t)(esp_timer_get_time()/1000),r.lastChangeMs);
    const int expected=relayOutputLevel(r.on,r.activeLow);
    const int actual=r.gpioReady?gpio_get_level((gpio_num_t)r.pin):-1;
    o["gpio_expected"]=expected;o["gpio_level"]=actual;
    o["gpio_ok"]=r.gpioReady&&actual==expected;
  }
  JsonArray a=o["schedules"].to<JsonArray>();
  for(int j=0;j<r.count;j++){auto s=a.add<JsonObject>();s["enabled"]=r.events[j].enabled;s["days"]=r.events[j].days;s["minute"]=r.events[j].minute;s["on"]=r.events[j].on;}
}
String readBlob(const char *key, size_t max) {
  size_t n=prefs.getBytesLength(key);if(!n||n>max)return "";
  char *buf=(char*)malloc(n+1);if(!buf)return "";
  if(prefs.getBytes(key,buf,n)!=n){free(buf);return "";}
  buf[n]=0;String out(buf);free(buf);return out;
}
bool saveRelays(int slot, const Relay &replacement) {
  JsonDocument doc; auto a=doc.to<JsonArray>();
  for(int i=0;i<MAX_RELAYS;i++){const Relay &r=i==slot?replacement:relays[i];if(r.configured)relayJson(a.add<JsonObject>(),i,r,false);}
  String json; if(doc.overflowed()||!serializeJson(doc,json))return false;
  return prefs.putBytes("relays",json.c_str(),json.length())==json.length();
}
void loadRelays(){
  JsonDocument doc; String data=readBlob("relays",16000);if(!data.length())return;
  if(deserializeJson(doc,data)||!doc.is<JsonArray>()){Serial.println("Invalid relay config; all disabled.");return;}
  Relay parsed[MAX_RELAYS]={};
  for(JsonObjectConst o:doc.as<JsonArrayConst>()){
    if(!o["id"].is<int>())return;
    int i=o["id"].as<int>(); if(i<0||i>=MAX_RELAYS||parsed[i].configured||!parseRelay(o,parsed[i]))return;
    for(int j=0;j<MAX_RELAYS;j++)if(j!=i&&parsed[j].configured&&parsed[j].pin==parsed[i].pin)return;
  }
  for(int i=0;i<MAX_RELAYS;i++)if(parsed[i].configured){relays[i]=parsed[i];configurePin(relays[i]);}
}
bool networkFail(const char *message){networkError=message;return false;}
bool loadNetwork(JsonObjectConst o) {
  networkError="";
  if(o.isNull())return networkFail("Cấu hình mạng không tồn tại.");
  if(!o["port"].is<int>())return networkFail("Cổng MQTT không hợp lệ.");
  const char *keys[]={"wifi_ssid","wifi_password","broker","mqtt_username","mqtt_password","topic_prefix","device_name"};
  for(auto k:keys)if(!o[k].is<const char*>())return networkFail("Thiếu trường cấu hình mạng.");
  String ssid=o["wifi_ssid"].as<String>(), pass=o["wifi_password"].as<String>(), host=o["broker"].as<String>(), user=o["mqtt_username"].as<String>(), pw=o["mqtt_password"].as<String>(), pre=o["topic_prefix"].as<String>(), name=o["device_name"].as<String>();
  host.trim();pre.trim();name.trim();
  // Hostname alone is enough. Also accept an accidentally pasted mqtts:// prefix.
  if(host.startsWith("mqtts://"))host.remove(0,8);
  int p=o["port"];
  if(!ssid.length()||ssid.length()>32)return networkFail("Tên Wi-Fi phải có từ 1 đến 32 byte.");
  if(pass.length()>64)return networkFail("Mật khẩu Wi-Fi quá dài.");
  if(!validHost(host))return networkFail("Địa chỉ broker không hợp lệ. Nhập tên miền hoặc IP, cổng nhập riêng.");
  if(p<1||p>65535)return networkFail("Cổng MQTT phải từ 1 đến 65535.");
  if(!validPrefix(pre))return networkFail("Topic prefix không hợp lệ. Kiểm tra ký tự hoặc dấu /.");
  if(!user.length()||user.length()>128)return networkFail("Tên tài khoản MQTT không hợp lệ.");
  if(!pw.length()||pw.length()>256)return networkFail("Cần nhập mật khẩu MQTT hợp lệ.");
  if(!name.length()||name.length()>64)return networkFail("Tên thiết bị phải có từ 1 đến 64 byte.");
  // Older saved configurations may contain ca_pem; no longer required or used.
  wifiSsid=ssid;wifiPass=pass;broker=host;mqttUser=user;mqttPass=pw;prefix=pre;deviceName=name;port=p;return true;
}
void processSerial(){
  static String line; static bool overflow=false;
  while(Serial.available()){
    char c=Serial.read();
    if(c=='\r')continue;
    if(c=='\n'){
      if(!overflow&&line.length()){
        if(line=="INFO"){Serial.printf("ID: %s | %s | MQTT: %s | time: %s\n",deviceId.c_str(),VERSION,ready?"online":"offline",timeValid()?"synced":"unsynced");}
        else if(line=="AP"){startAP();}
        else if(!provisioned){JsonDocument doc;if(!deserializeJson(doc,line)&&loadNetwork(doc.as<JsonObjectConst>())&&prefs.putBytes("network",line.c_str(),line.length())==line.length()){Serial.println("SAVED; rebooting.");delay(100);ESP.restart();}else Serial.println("Invalid configuration or storage failure.");}
        else if(line=="RESET_NETWORK"){for(auto &r:relays)if(r.configured)setRelay(r,false);prefs.remove("network");Serial.println("Network config cleared; rebooting.");delay(100);ESP.restart();}
        else Serial.println("Already provisioned. Use INFO or RESET_NETWORK via USB.");
      }
      line="";overflow=false;
    } else if(!overflow) {if(line.length()<18000)line+=c;else{line="";overflow=true;}}
  }
}
void publish(const String &topic, const String &payload, bool retain=false){
  if(connected.load()&&mqtt)esp_mqtt_client_enqueue(mqtt,topic.c_str(),payload.c_str(),payload.length(),1,retain,true);
}
void announce(){
  JsonDocument d;d["device_id"]=deviceId;d["device_name"]=deviceName;d["device_type"]="smart_switch";d["chip"]="esp32";d["version"]=VERSION;auto m=d["mqtt"].to<JsonObject>();m["rpc_nonce"]=nonce;m["interval_seconds"]=3;
  String s;serializeJson(d,s);publish(rootTopic+"/state",s,true);
  publish(availabilityTopic,"{\"device_id\":\""+deviceId+"\",\"online\":true}",true);
}
void mqttEvent(void *,esp_event_base_t,int32_t ev,void *ptr){
  auto e=(esp_mqtt_event_handle_t)ptr;
  static char *buf=nullptr;
  static int total=0,received=0; static uint32_t epoch=0;
  if(ev==MQTT_EVENT_CONNECTED){
    uint32_t v=connectionEpoch.fetch_add(1)+1; (void)v;
    connected.store(true);
    Serial.println("MQTT connected.");
  } else if(ev==MQTT_EVENT_SUBSCRIBED){
    subscribedEpoch.store(connectionEpoch.load());
  } else if(ev==MQTT_EVENT_DISCONNECTED){
    connected.store(false); connectionEpoch.fetch_add(1);
    free(buf);buf=nullptr;total=received=0;
  } else if(ev==MQTT_EVENT_ERROR){
    if(e->error_handle)Serial.printf("MQTT connection error: type=%d, return_code=%d, TLS=0x%x\n",(int)e->error_handle->error_type,(int)e->error_handle->connect_return_code,(unsigned)e->error_handle->esp_tls_last_esp_err);
  } else if(ev==MQTT_EVENT_DATA){
    if(e->current_data_offset==0){
      free(buf);buf=nullptr;total=received=0;
      if(e->retain||e->total_data_len<1||e->total_data_len>MAX_PACKET||
      e->topic_len!=(int)requestTopic.length()||memcmp(e->topic,requestTopic.c_str(),e->topic_len))return;
      total=e->total_data_len;buf=(char*)malloc(total+1);epoch=connectionEpoch.load();
    }
    if(!buf||epoch!=connectionEpoch.load()||e->current_data_offset!=received||e->data_len<0||received+e->data_len>total){free(buf);buf=nullptr;return;}
    memcpy(buf+received,e->data,e->data_len);received+=e->data_len;
    if(received==total){buf[total]=0;Incoming item{epoch,buf};if(xQueueSend(requests,&item,0)!=pdTRUE)free(buf);buf=nullptr;}
  }
}
void startMqtt(){
  esp_mqtt_client_config_t cfg={};
  // ESP32 Arduino 3.3.0 / ESP-IDF 5.x MQTT configuration.
  cfg.broker.address.hostname=broker.c_str();
  cfg.broker.address.port=port;
  cfg.broker.address.transport=MQTT_TRANSPORT_OVER_SSL;
  // Verify publicly trusted certificates and hostnames using the ESP-IDF root bundle.
  cfg.broker.verification.crt_bundle_attach=esp_crt_bundle_attach;
  cfg.credentials.client_id=deviceId.c_str();
  cfg.credentials.username=mqttUser.c_str();
  cfg.credentials.authentication.password=mqttPass.c_str();
  cfg.session.last_will.topic=availabilityTopic.c_str();
  cfg.session.last_will.msg=lwt.c_str();
  cfg.session.last_will.msg_len=lwt.length();
  cfg.session.last_will.qos=1;
  cfg.session.last_will.retain=true;
  cfg.session.keepalive=20;
  cfg.buffer.size=8192;
  cfg.network.timeout_ms=5000;
  mqtt=esp_mqtt_client_init(&cfg);
  if(mqtt){esp_mqtt_client_register_event(mqtt,MQTT_EVENT_ANY,mqttEvent,nullptr);if(esp_mqtt_client_start(mqtt)!=ESP_OK){esp_mqtt_client_destroy(mqtt);mqtt=nullptr;}}
}
void response(const String &client,const String &id,int status, const String &body){
  constexpr size_t CHUNK=1500; size_t parts=(body.length()+CHUNK-1)/CHUNK;if(!parts||parts>32)return;
  for(size_t i=0;i<parts;i++){
    unsigned char out[2048];size_t n=0,len=min(CHUNK,body.length()-i*CHUNK);
    if(mbedtls_base64_encode(out,sizeof(out),&n,(const unsigned char*)body.c_str()+i*CHUNK,len)!=0)return;
    out[n]=0;JsonDocument doc;doc["device_id"]=deviceId;doc["id"]=id;doc["part"]=i;doc["parts"]=parts;doc["status"]=status;doc["encoding"]="base64";doc["data"]=(char*)out;
    String payload;serializeJson(doc,payload);publish(rootTopic+"/rpc/response/"+client,payload);
  }
}
String statusJson(){
  JsonDocument d;d["device_id"]=deviceId;d["device_name"]=deviceName.length()?deviceName:"Smart Switch";d["device_type"]="smart_switch";d["version"]=VERSION;d["uptime_ms"]=millis();d["time_valid"]=timeValid();d["timezone"]="Asia/Ho_Chi_Minh";auto a=d["relays"].to<JsonArray>();
  for(int i=0;i<MAX_RELAYS;i++)if(relays[i].configured)relayJson(a.add<JsonObject>(),i,relays[i],true);
  String s;serializeJson(d,s);return s;
}
bool reserveRequest(const String &id,uint32_t exp){
  uint32_t now=millis();
  for(auto &v:seen)if(v.id.length()&&(int32_t)(v.expiry-now)<=0)v.id="";
  for(auto &v:seen)if(v.id==id)return false;
  for(auto &v:seen)if(!v.id.length()){v.id=id;v.expiry=exp;return true;}
  return false;
}
String relayAction(const String &path,const char *body,int &code){
  if(path!="/api/switch/set"&&path!="/api/switch/config"&&path!="/api/switch/remove"){code=404;return "{\"error\":\"Unsupported API\"}";}
  JsonDocument b;
  if(deserializeJson(b,body)||!b["id"].is<int>()){code=400;return "{\"error\":\"Invalid payload\"}";}
  int i=b["id"];if(i<0||i>=MAX_RELAYS){code=400;return "{\"error\":\"Invalid relay ID\"}";}
  if(path=="/api/switch/set"){
    if(!relays[i].configured||!b["on"].is<bool>()){code=400;return "{\"error\":\"Invalid relay or action\"}";}
    const bool on=b["on"].as<bool>();
    if(relays[i].on!=on&&relayCooling(relays[i])){code=429;return "{\"error\":\"Relay cooldown: wait 1 second\"}";}
    relays[i].pendingSchedule=false;
    if(!setRelay(relays[i],on)){code=500;return "{\"error\":\"GPIO write or readback mismatch; inspect wiring and Serial log\"}";}
  }else{
    Relay next;
    if(path=="/api/switch/config"){
      if(!parseRelay(b.as<JsonObjectConst>(),next)){code=400;return "{\"error\":\"Invalid GPIO/name/schedules or conflicting schedule\"}";}
      for(int j=0;j<MAX_RELAYS;j++)if(j!=i&&relays[j].configured&&relays[j].pin==next.pin){code=409;return "{\"error\":\"GPIO already assigned\"}";}
    }
    if(relays[i].configured&&relays[i].on&&next.configured&&(next.pin!=relays[i].pin||next.activeLow!=relays[i].activeLow)){code=409;return "{\"error\":\"Turn relay off before changing GPIO or polarity\"}";}
    if(!saveRelays(i,next)){Serial.printf("Relay save failed; NVS free entries: %u\n",(unsigned)prefs.freeEntries());code=500;return "{\"error\":\"Storage failed\"}";}
    bool samePin=relays[i].configured&&next.configured&&relays[i].pin==next.pin&&relays[i].activeLow==next.activeLow;
    if(samePin){next.on=relays[i].on;next.gpioReady=relays[i].gpioReady;next.lastChangeMs=relays[i].lastChangeMs;}
    else if(relays[i].configured)disablePin(relays[i]);
    relays[i]=next;
    if(next.configured&&(!samePin||!next.gpioReady)&&!configurePin(relays[i])){
      code=500;return "{\"error\":\"Configuration saved but GPIO init/readback failed\"}";
    }
  }
  code=200;return statusJson();
}
void processRequest(const char *payload){
  JsonDocument d;if(deserializeJson(d,payload))return;
  String id=d["id"]|"", client=d["client_id"]|"", target=d["device_id"]|"", n=d["nonce"]|"";
  if(!validId(id,128)||!validId(client)||target!=deviceId||n!=nonce)return;
  if(String(d["kind"]|"")=="hello"){JsonDocument h;h["device_id"]=deviceId;h["uptime_ms"]=millis();h["mqtt"].to<JsonObject>()["rpc_nonce"]=nonce;String body;serializeJson(h,body);response(client,id,200,body);return;}
  if(!d["expires_ms"].is<uint32_t>())return;
  uint32_t exp=d["expires_ms"];int32_t left=(int32_t)(exp-millis());
  if(left<=0||left>35000)return;
  String path=d["path"]|"", method=d["method"]|"";
  if(method=="GET"&&path=="/api/status"){response(client,id,200,statusJson());return;}
  if(method!="POST"||(path!="/api/switch/set"&&path!="/api/switch/config"&&path!="/api/switch/remove")){response(client,id,404,"{\"error\":\"Unsupported API\"}");return;}
  if(!reserveRequest(client+"_"+id,exp)){response(client,id,409,"{\"error\":\"Duplicate or busy; read state again\"}");return;}
  int code=500;String result=relayAction(path,d["body"]|"",code);
  response(client,id,code,result);
}

void runSchedules(){
  // A schedule that lands during the one-second cooldown waits, rather than being dropped.
  for(auto &r:relays)if(r.configured&&r.pendingSchedule&&!relayCooling(r)){
    r.pendingSchedule=false;setRelay(r,r.pendingOn);
  }
  if(!timeValid())return;
  time_t t=time(nullptr);if(!advanceMinute(lastMinute,(int64_t)t/60))return;
  tm local;localtime_r(&t,&local);
  for(auto &r:relays)if(r.configured)for(int i=0;i<r.count;i++)if(matchesSchedule(r.events[i],local.tm_wday,local.tm_hour*60+local.tm_min)){
    bool on=r.events[i].on;
    if(r.on!=on&&relayCooling(r)){r.pendingSchedule=true;r.pendingOn=on;}
    else {r.pendingSchedule=false;setRelay(r,on);}
  }
}
String randomToken(){
  char n[33];snprintf(n,sizeof(n),"%08lx%08lx%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random(),(unsigned long)esp_random(),(unsigned long)esp_random());return String(n);
}
String escapeHtml(const String &value){
  String out=value;out.replace("&","&amp;");out.replace("<","&lt;");out.replace(">","&gt;");out.replace("\"","&quot;");out.replace("'","&#39;");return out;
}
void apSend(int code,const char *type,const String &body){
  apServer.sendHeader("Cache-Control","no-store");
  apServer.sendHeader("X-Frame-Options","DENY");
  apServer.sendHeader("X-Content-Type-Options","nosniff");
  apServer.sendHeader("Referrer-Policy","no-referrer");
  apServer.send(code,type,body);
}
bool apAuthorized(){
  if(apServer.header("X-SmartSwitch-Token")==apToken)return true;
  apSend(403,"application/json","{\"error\":\"Invalid AP token; reload the page\"}");return false;
}
String settingsPage(){
  String h=R"SSSET(<!doctype html><html lang="vi"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>Cài đặt Smart Switch</title><style>
  *{box-sizing:border-box}body{font:16px system-ui;background:#10151a;color:#e5edf4;margin:0}main{max-width:580px;margin:auto;padding:20px}a{color:#efc979}form{background:#1b232d;border-radius:14px;padding:18px;margin:16px 0}label{display:block;margin-top:14px}input,textarea,button{font:inherit;width:100%;background:#10151a;color:#e5edf4;border:1px solid #516075;border-radius:8px;padding:10px;margin:6px 0}textarea{min-height:100px}button{background:#efc979;color:#10151a;font-weight:bold;cursor:pointer}input[type=checkbox]{width:auto}p,small{color:#b5c0cd}h1{font-size:25px}
  </style><main><a href="/">← Điều khiển relay</a><h1>Cài Wi-Fi và MQTT</h1><p>Không bắt buộc. Bạn có thể dùng đầy đủ relay và lịch ngay ở AP. Lưu mạng sẽ khởi động lại ESP32 và tắt các relay.</p><form method="post" action="/settings/save">)SSSET";
  h+="<input type='hidden' name='token' value='"+apToken+"'>";
  h+="<label>Tên thiết bị<input name='device_name' maxlength='64' required value='"+escapeHtml(deviceName.length()?deviceName:"Smart Switch")+"'></label>";
  h+="<label>Wi-Fi SSID<input name='wifi_ssid' maxlength='32' required value='"+escapeHtml(wifiSsid)+"'></label>";
  h+="<label>Mật khẩu Wi-Fi<input name='wifi_password' type='password' maxlength='64' autocomplete='new-password'></label><label><input name='open_wifi' type='checkbox' value='1'> Wi-Fi không mật khẩu</label>";
  h+="<label>MQTT Broker<input name='broker' required maxlength='253' value='"+escapeHtml(broker.length()?broker:DEFAULT_BROKER)+"'></label>";
  h+="<label>Cổng MQTT<input name='port' type='number' min='1' max='65535' required value='"+String(port)+"'></label>";
  h+="<label>Topic prefix<input name='topic_prefix' required maxlength='100' value='"+escapeHtml(prefix.length()?prefix:DEFAULT_PREFIX)+"'></label>";
  h+="<label>MQTT username<input name='mqtt_username' required maxlength='128' value='"+escapeHtml(mqttUser)+"'></label>";
  h+="<label>MQTT password<input name='mqtt_password' type='password' maxlength='256' autocomplete='new-password'></label>";
  h+="<small>Mật khẩu để trống sẽ giữ cấu hình đã lưu; Wi-Fi mở chọn ô bên trên. Lần đầu nhập mật khẩu MQTT.</small><button type='submit'>Lưu và chuyển sang Wi-Fi</button></form>";
  if(provisioned)h+="<form method='post' action='/settings/restart'><input type='hidden' name='token' value='"+apToken+"'><button>Thoát AP, dùng cấu hình đã lưu</button></form>";
  return h+"</main></html>";
}
void saveAPNetwork(){
  if(apServer.arg("token")!=apToken){apSend(403,"text/plain","Invalid AP token");return;}
  if(apRestartAt){apSend(409,"text/plain","Restart pending");return;}
  JsonDocument d;
  d["wifi_ssid"]=apServer.arg("wifi_ssid");
  d["wifi_password"]=apServer.hasArg("open_wifi")?String(""):(apServer.arg("wifi_password").length()?apServer.arg("wifi_password"):wifiPass);
  d["broker"]=apServer.arg("broker");d["port"]=apServer.arg("port").toInt();
  d["mqtt_username"]=apServer.arg("mqtt_username");
  d["mqtt_password"]=apServer.arg("mqtt_password").length()?apServer.arg("mqtt_password"):mqttPass;
  d["topic_prefix"]=apServer.arg("topic_prefix");d["device_name"]=apServer.arg("device_name");
  String json;
  if(d.overflowed()||!serializeJson(d,json)||json.length()>18000){apSend(400,"text/plain","Invalid configuration size");return;}
  String previous=readBlob("network",18000);
  if(!loadNetwork(d.as<JsonObjectConst>())){apSend(400,"text/html; charset=utf-8",String("<meta charset='utf-8'>")+escapeHtml(networkError)+" <a href='/settings'>Quay lại</a>");return;}
  if(prefs.putBytes("network",json.c_str(),json.length())!=json.length()){
    d.clear();
    if(previous.length()&&!deserializeJson(d,previous))loadNetwork(d.as<JsonObjectConst>());
    else {wifiSsid="";wifiPass="";broker="";mqttUser="";mqttPass="";prefix="";deviceName="";port=8883;}
    Serial.printf("Network save failed; NVS free entries: %u\n",(unsigned)prefs.freeEntries());
    apSend(500,"text/plain; charset=utf-8","Không lưu được cấu hình mạng. Kiểm tra bộ nhớ NVS.");return;
  }
  apSend(200,"text/html; charset=utf-8","<meta charset='utf-8'>Đã lưu. ESP32 sẽ khởi động lại, relay về OFF và thử kết nối Wi-Fi.");apRestartAt=millis()+1500;
}
void handleAPAction(){
  if(!apAuthorized())return;
  if(apRestartAt){apSend(409,"application/json","{\"error\":\"Restart pending\"}");return;}
  String body=apServer.arg("plain");
  if(body.length()>MAX_PACKET){apSend(413,"application/json","{\"error\":\"Payload too large\"}");return;}
  int code=500;String result=relayAction(apServer.uri(),body.c_str(),code);apSend(code,"application/json",result);
}
void handleAPTime(){
  if(!apAuthorized())return;
  JsonDocument d;String body=apServer.arg("plain");
  if(body.length()>128||deserializeJson(d,body)||!d["epoch"].is<uint32_t>()){apSend(400,"application/json","{\"error\":\"Invalid time\"}");return;}
  uint32_t epoch=d["epoch"];
  if(epoch<1704067200UL||epoch>2147483647UL){apSend(400,"application/json","{\"error\":\"Invalid time\"}");return;}
  timeval tv={};tv.tv_sec=(time_t)epoch;
  if(settimeofday(&tv,nullptr)!=0){apSend(500,"application/json","{\"error\":\"Clock failed\"}");return;}
  // Keep prior high-water mark on backward corrections to avoid duplicate events.
  if(lastMinute<(int64_t)epoch/60)lastMinute=(int64_t)epoch/60;
  apSend(200,"application/json",statusJson());
}
void startAP(){
  if(apMode)return;
  apMode=true;
  if(mqtt){
    if(connected.load())esp_mqtt_client_publish(mqtt,availabilityTopic.c_str(),lwt.c_str(),lwt.length(),1,true);
    esp_mqtt_client_stop(mqtt);esp_mqtt_client_destroy(mqtt);mqtt=nullptr;
  }
  connected.store(false);ready=false;
  Incoming item;while(requests&&xQueueReceive(requests,&item,0)==pdTRUE)free(item.data);
  WiFi.persistent(false);WiFi.disconnect(true,false);WiFi.mode(WIFI_AP);
  apSsid="SmartSwitch-"+deviceId.substring(deviceId.length()-6);
  String password=prefs.getString("ap_pass","");
  if(password.length()<8||password.length()>63){
    password=randomToken().substring(0,12);
    if(prefs.putString("ap_pass",password)!=password.length()){Serial.println("AP password storage failed; AP not started.");return;}
  }
  apToken=randomToken();
  IPAddress ip(192,168,4,1),mask(255,255,255,0);
  if(!WiFi.softAPConfig(ip,ip,mask)||!WiFi.softAP(apSsid.c_str(),password.c_str(),1,0,2)){
    Serial.println("Unable to start AP.");return;
  }
  static const char *headers[]={"X-SmartSwitch-Token"};apServer.collectHeaders(headers,1);
  apServer.on("/",HTTP_GET,[](){
    String html(AP_DASHBOARD_HTML);
    html.replace("<head>","<head><script>window.LUX_REMOTE={deviceId:'"+deviceId+"'};window.SolarCloud={active:()=>true};const originalFetch=window.fetch.bind(window);window.fetch=(path,opt={})=>{const headers=new Headers(opt.headers||{});headers.set('X-SmartSwitch-Token','"+apToken+"');return originalFetch(path,{...opt,headers});};</script>");
    apSend(200,"text/html; charset=utf-8",html);
  });
  apServer.on("/api/status",HTTP_GET,[](){if(apAuthorized())apSend(200,"application/json",statusJson());});
  apServer.on("/api/switch/set",HTTP_POST,handleAPAction);
  apServer.on("/api/switch/config",HTTP_POST,handleAPAction);
  apServer.on("/api/switch/remove",HTTP_POST,handleAPAction);
  apServer.on("/api/time",HTTP_POST,handleAPTime);
  apServer.on("/settings",HTTP_GET,[](){apSend(200,"text/html; charset=utf-8",settingsPage());});
  apServer.on("/settings/save",HTTP_POST,saveAPNetwork);
  apServer.on("/settings/restart",HTTP_POST,[](){
    if(apServer.arg("token")!=apToken||!provisioned){apSend(403,"text/plain","Invalid request");return;}
    apSend(200,"text/html; charset=utf-8","<meta charset='utf-8'>Đang khởi động lại, relay về OFF.");apRestartAt=millis()+1500;
  });
  apServer.onNotFound([](){apSend(404,"text/plain","Open http://192.168.4.1/");});
  apServer.begin();
  Serial.printf("\nAP Wi-Fi: %s\nAP password: %s\nOpen http://192.168.4.1/\n",apSsid.c_str(),password.c_str());
}

void setup(){
  Serial.begin(115200);pinMode(0,INPUT_PULLUP);setenv("TZ","ICT-7",1);tzset();requests=xQueueCreate(6,sizeof(Incoming));
  uint64_t mac=ESP.getEfuseMac();char id[32];snprintf(id,sizeof(id),"switch_%012llx",(unsigned long long)(mac&0xffffffffffffULL));deviceId=id;
  if(!requests){Serial.println("ERROR: MQTT request queue allocation failed.");return;}
  // Use the stock ESP32 NVS partition. A custom partitions.csv is not required.
  if(!prefs.begin("switch",false)){Serial.println("ERROR: Default NVS open failed. Check flash/partition settings; do not erase without backup.");return;}
  Serial.printf("Storage: default NVS (free entries: %u)\n",(unsigned)prefs.freeEntries());
  storageReady=true;loadRelays();String network=readBlob("network",18000);
  JsonDocument d;provisioned=network.length()&&!deserializeJson(d,network)&&loadNetwork(d.as<JsonObjectConst>());
  Serial.printf("Smart Switch %s | %s\n",VERSION,deviceId.c_str());
  if(!provisioned){startAP();return;}
  rootTopic=prefix+"/"+deviceId;requestTopic=rootTopic+"/rpc/request";availabilityTopic=rootTopic+"/availability";lwt="{\"device_id\":\""+deviceId+"\",\"online\":false}";
  WiFi.persistent(false);WiFi.mode(WIFI_STA);WiFi.setAutoReconnect(true);WiFi.begin(wifiSsid.c_str(),wifiPass.c_str());
  configTzTime("ICT-7","pool.ntp.org","time.google.com");
}
void loop(){
  if(!storageReady){delay(100);return;}
  processSerial();runSchedules();
  if(apMode){
    apServer.handleClient();
    if(apRestartAt&&(int32_t)(millis()-apRestartAt)>=0)ESP.restart();
    delay(5);return;
  }
  if(digitalRead(0)==LOW){if(!bootPressedAt)bootPressedAt=millis();else if(millis()-bootPressedAt>=5000){startAP();return;}}
  else bootPressedAt=0;
  if(WiFi.status()!=WL_CONNECTED){
    if(!wifiLostAt)wifiLostAt=millis();
    else if(millis()-wifiLostAt>=30000){startAP();return;}
  }else wifiLostAt=0;
  if(provisioned){
    static uint32_t lastTry=0;
    if(!mqtt&&WiFi.status()==WL_CONNECTED&&timeValid()&&(lastTry==0||millis()-lastTry>=5000)){lastTry=millis();startMqtt();}
    uint32_t epoch=connectionEpoch.load();
    if(!connected.load())ready=false;
    else if(epoch!=activeEpoch){
      activeEpoch=epoch;char n[33];snprintf(n,sizeof(n),"%08lx%08lx%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random(),(unsigned long)esp_random(),(unsigned long)esp_random());nonce=n;
      for(auto &s:seen)s.id="";
      ready=false;esp_mqtt_client_subscribe(mqtt,requestTopic.c_str(),1);
    }
    if(connected.load()&&!ready&&activeEpoch==subscribedEpoch.load()&&activeEpoch!=0){ready=true;announce();
    }
    Incoming item;
    while(requests&&xQueueReceive(requests,&item,0)==pdTRUE){if(ready&&connected.load()&&item.epoch==activeEpoch&&item.epoch==connectionEpoch.load())processRequest(item.data);free(item.data);runSchedules();}
  }
  delay(10);
}
