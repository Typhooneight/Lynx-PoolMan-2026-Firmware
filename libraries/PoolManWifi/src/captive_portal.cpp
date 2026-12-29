#include "captive_portal.h"

#include <DNSServer.h>
#include <WebServer.h>
#include <WiFi.h>
#include "poolman_sync.h"

namespace lynx {
namespace portal {
namespace {

DNSServer g_dns;
WebServer g_http(80);
bool g_active = false;
bool g_routesBound = false;
IPAddress g_apIp(192, 168, 4, 1);

JoinState g_join = JoinState::Idle;
String g_joinMsg;
String g_pendingSsid;
String g_pendingPass;
bool g_exitReq = false;
bool g_saveReq = false;
uint32_t g_joinStartedMs = 0;

// Lynx Devices–style dark chrome: Lynx red / white x / muted POOL MAN.
static const char kPortalHtml[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8"/>
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover"/>
<meta name="color-scheme" content="dark"/>
<title>Pool Man — Wi‑Fi</title>
<style>
:root{
  --bg:#0a0a0a;--panel:#141414;--line:#2a2a2a;--text:#f2f2f2;--muted:#9a9a9a;
  --lyn:#e10600;--x:#ffffff;--pool:#b0b0b0;--ok:#3dd68c;--bad:#ff5c5c;--accent:#e10600;
  --radius:10px;--font:ui-sans-serif,system-ui,-apple-system,"Segoe UI",Roboto,Helvetica,Arial,sans-serif;
}
*{box-sizing:border-box}
body{margin:0;min-height:100vh;background:radial-gradient(1200px 600px at 50% -10%,#1a0a0a 0%,var(--bg) 55%);
  color:var(--text);font:16px/1.45 var(--font);padding:24px 16px 48px}
.wrap{max-width:420px;margin:0 auto}
.logo{display:flex;flex-direction:column;align-items:flex-start;gap:2px;margin:8px 0 28px}
.logo .lynx{font-weight:800;font-size:42px;letter-spacing:-.04em;line-height:1}
.logo .lynx .r{color:var(--lyn)}.logo .lynx .x{color:var(--x)}
.logo .pm{color:var(--pool);font-weight:700;font-size:13px;letter-spacing:.28em;margin-left:2px}
h1{font-size:1.15rem;font-weight:650;margin:0 0 6px}
.sub{color:var(--muted);font-size:.92rem;margin:0 0 20px}
.card{background:var(--panel);border:1px solid var(--line);border-radius:var(--radius);padding:16px;margin:0 0 14px}
label{display:block;font-size:.78rem;color:var(--muted);margin:0 0 6px;letter-spacing:.04em;text-transform:uppercase}
select,input[type=password],input[type=text]{
  width:100%;padding:12px 12px;border-radius:8px;border:1px solid var(--line);
  background:#0e0e0e;color:var(--text);font:inherit;margin:0 0 12px}
select:focus,input:focus{outline:2px solid color-mix(in srgb,var(--accent) 55%,transparent);border-color:var(--accent)}
.row{display:flex;gap:10px;flex-wrap:wrap}
button{
  appearance:none;border:0;border-radius:8px;padding:12px 16px;font:inherit;font-weight:650;
  cursor:pointer;background:var(--accent);color:#fff}
button.secondary{background:transparent;color:var(--text);border:1px solid var(--line)}
button:disabled{opacity:.45;cursor:not-allowed}
.status{min-height:1.3em;font-size:.9rem;color:var(--muted);margin:4px 0 0}
.status.ok{color:var(--ok)}.status.bad{color:var(--bad)}
.hint{font-size:.8rem;color:var(--muted);margin-top:18px}
.list{max-height:220px;overflow:auto;border:1px solid var(--line);border-radius:8px;margin:0 0 12px}
.ap{display:flex;justify-content:space-between;gap:8px;padding:10px 12px;border-bottom:1px solid var(--line);cursor:pointer}
.ap:last-child{border-bottom:0}.ap:hover,.ap.sel{background:#1c1c1c}
.ap .ssid{font-weight:600}.ap .meta{color:var(--muted);font-size:.8rem;white-space:nowrap}
</style>
</head>
<body>
<div class="wrap">
  <div class="logo" aria-label="Lynx Pool Man">
    <div class="lynx"><span class="r">Lyn</span><span class="x">x</span></div>
    <div class="pm">POOL MAN</div>
  </div>
  <h1>Connect to Wi‑Fi</h1>
  <p class="sub">Choose a network, enter the password, then save or exit. Exit turns off this setup network.</p>

  <div class="card">
    <label>Available networks</label>
    <div id="list" class="list"><div class="ap"><span class="ssid">Scanning…</span></div></div>
    <div class="row">
      <button type="button" class="secondary" id="rescan">Rescan</button>
    </div>
  </div>

  <div class="card">
    <label for="ssid">SSID</label>
    <input id="ssid" type="text" autocomplete="off" autocapitalize="none" spellcheck="false" placeholder="Network name"/>
    <label for="pass">Password</label>
    <input id="pass" type="password" autocomplete="current-password" placeholder="Wi‑Fi password"/>
    <div class="row">
      <button type="button" id="connect">Connect</button>
      <button type="button" class="secondary" id="save" disabled>Save connection</button>
      <button type="button" class="secondary" id="exit">Exit</button>
    </div>
    <p id="status" class="status" role="status"></p>
  </div>
  <p class="hint">Lynx Devices · Pool Man setup · SoftAP captive portal</p>
</div>
<script>
const list=document.getElementById('list');
const ssidEl=document.getElementById('ssid');
const passEl=document.getElementById('pass');
const statusEl=document.getElementById('status');
const saveBtn=document.getElementById('save');
let pollTimer=null;

function setStatus(msg,cls){statusEl.textContent=msg||'';statusEl.className='status'+(cls?' '+cls:'');}
function pick(ssid){ssidEl.value=ssid; [...list.querySelectorAll('.ap')].forEach(el=>el.classList.toggle('sel',el.dataset.ssid===ssid));}

async function scan(){
  setStatus('Scanning…');
  try{
    const r=await fetch('/scan'); const data=await r.json();
    list.innerHTML='';
    (data.networks||[]).forEach(n=>{
      const el=document.createElement('div'); el.className='ap'; el.dataset.ssid=n.ssid;
      el.innerHTML='<span class="ssid"></span><span class="meta"></span>';
      el.querySelector('.ssid').textContent=n.ssid||'(hidden)';
      el.querySelector('.meta').textContent=(n.rssi+' dBm')+(n.secure?' · locked':' · open');
      el.onclick=()=>pick(n.ssid); list.appendChild(el);
    });
    if(!(data.networks||[]).length){list.innerHTML='<div class="ap"><span class="ssid">No networks found</span></div>';}
    setStatus('Select a network');
  }catch(e){setStatus('Scan failed','bad');}
}

async function connect(){
  const ssid=ssidEl.value.trim(); const pass=passEl.value;
  if(!ssid){setStatus('Enter an SSID','bad');return;}
  saveBtn.disabled=true; setStatus('Connecting…');
  try{
    const r=await fetch('/connect',{method:'POST',headers:{'Content-Type':'application/json'},
      body:JSON.stringify({ssid,password:pass})});
    const data=await r.json();
    if(!data.ok){setStatus(data.message||'Connect failed','bad');return;}
    if(pollTimer) clearInterval(pollTimer);
    pollTimer=setInterval(pollStatus,800); pollStatus();
  }catch(e){setStatus('Connect request failed','bad');}
}

async function pollStatus(){
  try{
    const r=await fetch('/status'); const data=await r.json();
    if(data.state==='ok'){setStatus('Connected to '+data.ssid+(data.ip?' ('+data.ip+')':''),'ok'); saveBtn.disabled=false; if(pollTimer){clearInterval(pollTimer);pollTimer=null;}}
    else if(data.state==='fail'){setStatus(data.message||'Failed','bad'); saveBtn.disabled=true; if(pollTimer){clearInterval(pollTimer);pollTimer=null;}}
    else if(data.state==='joining'){setStatus('Connecting…');}
  }catch(e){}
}

async function save(){
  try{
    const r=await fetch('/save',{method:'POST'}); const data=await r.json();
    setStatus(data.ok?'Saved. You can Exit when ready.':(data.message||'Save failed'), data.ok?'ok':'bad');
  }catch(e){setStatus('Save failed','bad');}
}

async function exitPortal(){
  setStatus('Closing setup network…');
  try{await fetch('/exit',{method:'POST'});}catch(e){}
  setStatus('Setup network closed. You may disconnect.','ok');
}

document.getElementById('rescan').onclick=scan;
document.getElementById('connect').onclick=connect;
document.getElementById('save').onclick=save;
document.getElementById('exit').onclick=exitPortal;
scan();
</script>
</body>
</html>
)HTML";

void sendPortalPage() {
  lynx::sync::AppLock _poolmanLock;
  g_http.sendHeader(F("Cache-Control"), F("no-cache, no-store, must-revalidate"));
  g_http.send_P(200, "text/html", kPortalHtml);
}

void sendRedirectRoot() {
  lynx::sync::AppLock _poolmanLock;
  g_http.sendHeader(F("Location"), String(F("http://")) + g_apIp.toString() + F("/"), true);
  g_http.send(302, "text/plain", "");
}

void handleRoot() { sendPortalPage(); }

void handleCaptive() { sendPortalPage(); }

void handleScan() {
  lynx::sync::AppLock _poolmanLock;
  // Blocking scan briefly pauses SoftAP traffic — OK for setup.
  int16_t n = 0;
  {
    lynx::sync::UnlockGuard _poolmanIo;
    n = WiFi.scanNetworks(/*async=*/false, /*show_hidden=*/true);
  }
  String json = F("{\"networks\":[");
  bool first = true;
  for (int16_t i = 0; i < n; ++i) {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0) {
      continue;
    }
    // Escape for JSON
    ssid.replace("\\", "\\\\");
    ssid.replace("\"", "\\\"");
    if (!first) {
      json += ',';
    }
    first = false;
    json += F("{\"ssid\":\"");
    json += ssid;
    json += F("\",\"rssi\":");
    json += String(WiFi.RSSI(i));
    json += F(",\"secure\":");
    json += (WiFi.encryptionType(i) == WIFI_AUTH_OPEN) ? F("false") : F("true");
    json += '}';
  }
  WiFi.scanDelete();
  json += F("]}");
  g_http.sendHeader(F("Cache-Control"), F("no-store"));
  g_http.send(200, "application/json", json);
}

bool readJsonBody(String& ssid, String& pass) {
  lynx::sync::AppLock _poolmanLock;
  if (!g_http.hasArg("plain")) {
    // Also accept form-encoded.
    ssid = g_http.arg("ssid");
    pass = g_http.arg("password");
    if (ssid.length() == 0) {
      ssid = g_http.arg("wifi_ssid");
      pass = g_http.arg("wifi_password");
    }
    return ssid.length() > 0;
  }
  const String body = g_http.arg("plain");
  // Minimal parse without ArduinoJson dependency here — look for "ssid"/"password".
  auto extract = [](const String& src, const char* key) -> String {
    const String needle = String("\"") + key + "\"";
    int idx = src.indexOf(needle);
    if (idx < 0) {
      return String();
    }
    idx = src.indexOf(':', idx);
    if (idx < 0) {
      return String();
    }
    idx = src.indexOf('"', idx);
    if (idx < 0) {
      return String();
    }
    const int start = idx + 1;
    int end = start;
    while (end < (int)src.length()) {
      if (src.charAt(end) == '\\' && end + 1 < (int)src.length()) {
        end += 2;
        continue;
      }
      if (src.charAt(end) == '"') {
        break;
      }
      ++end;
    }
    String out = src.substring(start, end);
    out.replace("\\\"", "\"");
    out.replace("\\\\", "\\");
    return out;
  };
  ssid = extract(body, "ssid");
  if (ssid.length() == 0) {
    ssid = extract(body, "wifi_ssid");
  }
  pass = extract(body, "password");
  if (pass.length() == 0) {
    pass = extract(body, "wifi_password");
  }
  return ssid.length() > 0;
}

void handleConnect() {
  lynx::sync::AppLock _poolmanLock;
  String ssid;
  String pass;
  if (!readJsonBody(ssid, pass)) {
    g_http.send(400, "application/json", F("{\"ok\":false,\"message\":\"missing ssid\"}"));
    return;
  }
  g_pendingSsid = ssid;
  g_pendingPass = pass;
  g_join = JoinState::Joining;
  g_joinMsg = F("joining");
  g_joinStartedMs = millis();
  g_saveReq = false;

  // Keep SoftAP up while joining home AP.
  WiFi.mode(WIFI_AP_STA);
  WiFi.disconnect(false, false);
  delay(50);
  WiFi.begin(ssid.c_str(), pass.c_str());
  Serial.printf("[portal] join attempt ssid=%s\n", ssid.c_str());
  g_http.send(200, "application/json", F("{\"ok\":true,\"state\":\"joining\"}"));
}

void handleStatus() {
  lynx::sync::AppLock _poolmanLock;
  if (g_join == JoinState::Joining) {
    if (WiFi.status() == WL_CONNECTED) {
      g_join = JoinState::Ok;
      g_joinMsg = F("connected");
      Serial.printf("[portal] joined ip=%s\n", WiFi.localIP().toString().c_str());
    } else if (millis() - g_joinStartedMs > 20000) {
      g_join = JoinState::Fail;
      g_joinMsg = F("connect timed out");
      Serial.println(F("[portal] join timeout"));
    }
  }

  String json = F("{\"state\":\"");
  switch (g_join) {
    case JoinState::Idle:
      json += F("idle");
      break;
    case JoinState::Joining:
      json += F("joining");
      break;
    case JoinState::Ok:
      json += F("ok");
      break;
    case JoinState::Fail:
      json += F("fail");
      break;
  }
  json += F("\",\"message\":\"");
  json += g_joinMsg;
  json += F("\",\"ssid\":\"");
  json += g_pendingSsid;
  json += F("\"");
  if (WiFi.status() == WL_CONNECTED) {
    json += F(",\"ip\":\"");
    json += WiFi.localIP().toString();
    json += F("\"");
  }
  json += '}';
  g_http.send(200, "application/json", json);
}

void handleSave() {
  lynx::sync::AppLock _poolmanLock;
  if (g_join != JoinState::Ok || g_pendingSsid.length() == 0) {
    g_http.send(400, "application/json",
                F("{\"ok\":false,\"message\":\"connect successfully before saving\"}"));
    return;
  }
  g_saveReq = true;
  g_http.send(200, "application/json", F("{\"ok\":true}"));
}

void handleExit() {
  lynx::sync::AppLock _poolmanLock;
  g_exitReq = true;
  g_http.send(200, "application/json", F("{\"ok\":true}"));
}

void handleNotFound() {
  lynx::sync::AppLock _poolmanLock;
  // Captive portal: any unknown path → portal page (or redirect).
  if (g_http.method() == HTTP_GET) {
    sendPortalPage();
  } else {
    g_http.send(404, "text/plain", F("not found"));
  }
}

}  // namespace

bool begin(const IPAddress& apIp) {
  lynx::sync::AppLock _poolmanLock;
  g_apIp = apIp;
  g_join = JoinState::Idle;
  g_joinMsg = "";
  g_exitReq = false;
  g_saveReq = false;
  g_pendingSsid = "";
  g_pendingPass = "";

  if (g_active) {
    end();
  }

  g_dns.setErrorReplyCode(DNSReplyCode::NoError);
  g_dns.start(53, "*", g_apIp);

  if (!g_routesBound) {
    g_http.on("/", HTTP_GET, handleRoot);
    g_http.on("/scan", HTTP_GET, handleScan);
    g_http.on("/connect", HTTP_POST, handleConnect);
    g_http.on("/status", HTTP_GET, handleStatus);
    g_http.on("/save", HTTP_POST, handleSave);
    g_http.on("/exit", HTTP_POST, handleExit);

    // Common captive-portal detection endpoints → portal HTML.
    g_http.on("/generate_204", HTTP_GET, handleCaptive);
    g_http.on("/gen_204", HTTP_GET, handleCaptive);
    g_http.on("/hotspot-detect.html", HTTP_GET, handleCaptive);
    g_http.on("/library/test/success.html", HTTP_GET, handleCaptive);
    g_http.on("/ncsi.txt", HTTP_GET, handleCaptive);
    g_http.on("/connecttest.txt", HTTP_GET, handleCaptive);
    g_http.on("/canonical.html", HTTP_GET, handleCaptive);
    g_http.on("/fwlink", HTTP_GET, handleCaptive);
    g_http.onNotFound(handleNotFound);
    g_routesBound = true;
  }

  g_http.begin();
  g_active = true;
  Serial.printf("[portal] http+dns on %s\n", g_apIp.toString().c_str());
  return true;
}

void loop() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_active) {
    return;
  }
  g_dns.processNextRequest();
  g_http.handleClient();

  if (g_join == JoinState::Joining && WiFi.status() == WL_CONNECTED) {
    g_join = JoinState::Ok;
    g_joinMsg = F("connected");
  }
}

void end() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_active) {
    return;
  }
  g_http.stop();
  g_dns.stop();
  g_active = false;
  Serial.println(F("[portal] stopped"));
}

bool isActive() { return g_active; }

JoinState joinState() { return g_join; }
String joinMessage() { return g_joinMsg; }
String pendingSsid() { return g_pendingSsid; }
String pendingPass() { return g_pendingPass; }

void clearPending() {
  lynx::sync::AppLock _poolmanLock;
  g_pendingSsid = "";
  g_pendingPass = "";
  g_join = JoinState::Idle;
  g_joinMsg = "";
}

bool exitRequested() { return g_exitReq; }
void clearExitRequest() { g_exitReq = false; }

bool saveRequested() { return g_saveReq; }
void clearSaveRequest() { g_saveReq = false; }

}  // namespace portal
}  // namespace lynx
