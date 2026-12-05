#pragma once
#include <pgmspace.h>
const char home_html[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Laser Car Counter</title><style>
body{font-family:system-ui,sans-serif;background:#161b22;color:#e6edf3;margin:0;min-height:100vh;display:flex;flex-direction:column;align-items:center;justify-content:center;text-align:center}
#free{font-size:min(50vw,50vh);font-weight:bold;line-height:1}.green{color:#3fb950}.orange{color:#f0883e}.red{color:#f85149}
a{font:inherit;padding:10px 20px;border-radius:5px;background:#263241;color:#fff;border:1px solid #586574;text-decoration:none;margin-top:24px}
</style></head><body>
<p>Free parking spaces (Laser Counter)</p><div id="free" role="status">–</div><a href="/settings">Settings</a>
<script>
async function poll(){
  try{const r=await fetch('/api/count',{cache:'no-store',signal:AbortSignal.timeout(3000)});const s=await r.json();
    const el=document.getElementById('free');el.textContent=s.free;el.className=s.free>2?'green':s.free>0?'orange':'red';
  }catch(e){}
  setTimeout(poll,2000);
}
poll();
</script></body></html>)HTML";

const char settings_html[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Laser Car Counter settings</title><style>
body{font-family:system-ui,sans-serif;background:#161b22;color:#e6edf3;max-width:1100px;margin:auto;padding:20px}
a{color:#67d5ec}button,input,select{font:inherit;padding:8px;border-radius:5px;margin:4px;background:#263241;color:#fff;border:1px solid #586574}
button{cursor:pointer}button:disabled{opacity:.5;cursor:wait}section,details{background:#202832;padding:16px;border-radius:8px;margin:16px 0}
pre{white-space:pre-wrap;overflow:auto;max-height:320px;font-size:13px}#free{font-size:5em;font-weight:bold;margin:0 16px;min-width:1.5em;display:inline-block;text-align:center}#free.green{color:#3fb950}#free.orange{color:#f0883e}#free.red{color:#f85149}
#message{min-height:1.5em;color:#67d5ec}summary{cursor:pointer;font-size:1.2em}
.sensor-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:12px;margin:12px 0}
.sensor-card{background:#161b22;border:1px solid #394552;border-radius:6px;padding:12px}
.sensor-card.occ{border-color:#f0883e}.sensor-card.off{border-color:#f85149}
.sensor-val{font-size:1.6em;font-weight:bold;margin:6px 0}
#laser-form,#wifi-form,#upload-form{display:grid;gap:12px;max-width:680px}
#laser-form label{display:grid;grid-template-columns:minmax(0,1fr) 140px;align-items:center;gap:16px}
#wifi-form label,#upload-form label{display:grid;grid-template-columns:100px minmax(0,1fr);align-items:center;gap:16px;min-width:0}
#laser-form input,#laser-form select,#wifi-form input,#wifi-form select,#upload-form input{box-sizing:border-box;width:100%;min-width:0;margin:0}
#laser-form button,#wifi-form button,#upload-form button{justify-self:start;margin:0}
@media(max-width:480px){#laser-form label,#wifi-form label,#upload-form label{grid-template-columns:1fr;gap:6px}}
</style></head><body>
<h1>Laser Car Counter settings <small id="info"></small></h1>
<p><a href="/">Home</a></p>
<p id="message" role="status"></p>
<details open><summary>TOF400 Laser Sensors (2 m gate)</summary>
<p id="gate-state">Gate: –</p>
<div class="sensor-grid">
  <div class="sensor-card" id="card-a"><strong>Sensor A (0x30)</strong><div class="sensor-val" id="val-a">–</div><small id="meta-a">–</small></div>
  <div class="sensor-card" id="card-b"><strong>Sensor B (0x31)</strong><div class="sensor-val" id="val-b">–</div><small id="meta-b">–</small></div>
</div>
<form id="laser-form">
  <label>Detection distance threshold (mm) <input id="threshold_mm" type="number" min="200" max="4000" required></label>
  <label>Minimum valid distance (mm) <input id="min_dist_mm" type="number" min="0" max="1000" required></label>
  <label>Release hysteresis (mm) <input id="hysteresis_mm" type="number" min="0" max="1000" required></label>
  <label>Min simultaneous overlap for car (ms) <input id="min_overlap_ms" type="number" min="20" max="5000" required></label>
  <label>Sensor clear hold time (ms) <input id="clear_ms" type="number" min="0" max="2000" required></label>
  <label>Crossing timeout (ms) <input id="timeout_ms" type="number" min="2000" max="120000" required></label>
  <label>Direction <select id="invert"><option value="0">A → B enters (−1), B → A leaves (+1)</option><option value="1">B → A enters (−1), A → B leaves (+1)</option></select></label>
  <button type="submit">Save sensor settings</button>
</form>
</details>
<details><summary>Free parking spaces</summary>
<div><button id="count-down" type="button" aria-label="One less free space">−</button><span id="free" role="status">–</span><button id="count-up" type="button" aria-label="One more free space">+</button></div>
<p><label>Number of spaces <input id="capacity" type="number" min="1" max="99" step="1"></label><button id="set-capacity" type="button">Set and reset count</button></p>
<p>LED colors (saved when changed): <label>More than 2 free <input id="color0" type="color"></label> <label>2 or 1 free <input id="color1" type="color"></label> <label>Full <input id="color2" type="color"></label><br><small id="color-values"></small></p></details>
<details><summary>Firmware</summary><button id="check-ota">Check firmware</button>
<p id="firmware-status" role="status" aria-live="polite"></p></details>
<details><summary>Wi-Fi</summary><p id="wifi-status"></p><p id="clock"></p>
<form id="wifi-form"><label>Mode <select id="wifi-mode"><option value="station">Station + setup AP</option><option value="station_only">Station only (setup AP after 5 min offline)</option><option value="ap">Access point only</option></select></label>
<label>SSID <input id="wifi-ssid" maxlength="32" autocomplete="off"></label>
<label>Password <input id="wifi-pass" type="password" maxlength="63" autocomplete="new-password"></label>
<button type="submit">Save Wi-Fi settings</button></form>
<p><button id="wifi-scan" type="button">Scan networks</button></p><ul id="wifi-list"></ul></details>
<details><summary>Website upload</summary><p id="upload-status"></p>
<form id="upload-form"><label>URL <input id="upload-url" maxlength="200" placeholder="empty disables upload"></label>
<label>Token <input id="upload-token" type="password" maxlength="100" autocomplete="new-password"></label>
<button type="submit">Save upload settings</button></form></details>
<section><h2>Device log</h2><pre id="logs"></pre></section>
<script>
const $=id=>document.getElementById(id);
const message=text=>{$('message').textContent=text;};
async function request(path,options={}) {
  const response=await fetch(path,{...options,signal:AbortSignal.timeout(15000)});
  const body=await response.text();
  if(!response.ok)throw new Error(body||String(response.status));
  return body;
}
const laserKeys=['threshold_mm','min_dist_mm','hysteresis_mm','min_overlap_ms','clear_ms','timeout_ms','invert'];
function renderSensors(s){
  $('gate-state').textContent='Gate state: '+s.state;
  for(const k of ['a','b']){
    const ok=s[k+'_ok'],occ=s[k+'_occ'],mm=s[k+'_mm'],st=s[k+'_status'];
    $('card-'+k).className='sensor-card'+(ok?(occ?' occ':''):' off');
    $('val-'+k).textContent=!ok?'Offline':(st===4||st===2)?'Clear (>4 m)':mm+' mm';
    $('meta-'+k).textContent=!ok?'Sensor not responding':(occ?'OCCUPIED':'Clear')+' · status '+st;
  }
  for(const key of laserKeys){
    const el=$(key);
    if(document.activeElement!==el)el.value=s[key];
  }
}
async function loadSensors(){try{renderSensors(JSON.parse(await request('/api/sensors')));}catch(e){}}
$('laser-form').onsubmit=async event=>{
  event.preventDefault();
  const payload={};
  for(const key of laserKeys)payload[key]=Number($(key).value);
  try{renderSensors(JSON.parse(await request('/api/sensors',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(payload)})));
    message('Sensor settings saved');}
  catch(e){message(e.message);}
};
const firmware={failures:0,phase:'idle',found:0,version:null,started:null,offline:false,installing:false,posting:false,reloading:false};
function renderFirmwareStatus(){
  const labels={idle:'',waiting:'Waiting for network time…',checking:'Checking firmware…',installing:'Installing firmware; the device will restart…',up_to_date:'Firmware is up to date.',invalid:'The discovered version is marked invalid; update skipped.',retry:'Update attempt failed; automatic retry in about a minute. See device log.',failed:'Firmware update failed. See device log.',time_unavailable:'Network time unavailable; firmware check stopped.'};
  const elapsed=firmware.started===null?'':' · '+Math.floor((Date.now()-firmware.started)/1000)+'s elapsed';
  const found=firmware.found?'Found V'+firmware.found+' · ':'';
  if(firmware.offline){
    const dots='.'.repeat(1+Math.floor((Date.now()-firmware.started)/1000)%20);
    $('firmware-status').textContent=found+'Device offline; waiting for it to return'+elapsed+' '+dots;
  }else $('firmware-status').textContent=found+(labels[firmware.phase]||'Checking firmware…')+(['waiting','checking','installing','retry'].includes(firmware.phase)?elapsed:'');
}
async function checkFirmwareStatus(){
  if(firmware.reloading)return;
  try{
    const response=await fetch('/api/info',{cache:'no-store',signal:AbortSignal.timeout(5000)});
    if(!response.ok)throw new Error('HTTP '+response.status);
    const info=await response.json();
    if(!Number.isInteger(info.version))throw new Error('Invalid firmware status');
    if((firmware.version!==null&&info.version!==firmware.version)||
       ((firmware.offline||firmware.installing)&&!info.ota_busy&&info.ota_status!=='installing')){
      firmware.reloading=true;
      $('firmware-status').textContent='Device is back on V'+info.version+'. Reloading…';
      location.reload();return;
    }
    firmware.version=info.version;
    firmware.failures=0;
    firmware.offline=false;
    firmware.found=info.ota_found_version||firmware.found;
    firmware.phase=info.ota_status||'idle';
    if(info.ota_pending&&['idle','up_to_date','failed','invalid','time_unavailable'].includes(firmware.phase))firmware.phase='waiting';
    if(firmware.phase==='installing')firmware.installing=true;
    const active=!!(info.ota_busy||info.ota_pending);
    if(active&&firmware.started===null)firmware.started=Date.now();
    $('check-ota').disabled=active||firmware.posting;
    $('info').textContent='V'+info.version+(info.invalid_version?' — invalid target V'+info.invalid_version:'')+' · '+info.sensor;
    $('clock').textContent='Device clock: '+(info.time==='not set'?'not set (waiting for network time)':info.time+' UTC');
  }catch(e){
    if(++firmware.failures>=3){
      firmware.offline=true;
      if(firmware.started===null)firmware.started=Date.now();
      $('check-ota').disabled=true;
    }
  }finally{
    if(!firmware.reloading){renderFirmwareStatus();setTimeout(checkFirmwareStatus,firmware.offline?5000:1000);}
  }
}
setInterval(()=>{if(!firmware.reloading)renderFirmwareStatus();},1000);
$('check-ota').onclick=async()=>{
  firmware.started=Date.now();firmware.found=0;firmware.phase='waiting';firmware.posting=true;
  $('check-ota').disabled=true;renderFirmwareStatus();
  try{message(await request('/api/ota',{method:'POST'}));}
  catch(e){message('Firmware check request: '+e.message);}
  finally{firmware.posting=false;}
};
$('wifi-form').onsubmit=async event=>{
  event.preventDefault();
  try{message(await request('/api/wifi',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({mode:$('wifi-mode').value,ssid:$('wifi-ssid').value,password:$('wifi-pass').value})}));$('wifi-pass').value='';}
  catch(e){message(e.message);}
};
function showWifi(state){$('wifi-status').textContent=(state.connected?'Connected at '+state.ip+' · signal '+state.rssi+' dBm ('+(state.rssi>=-67?'good':state.rssi>=-75?'fair':'weak')+')':'Setup AP '+state.ap_ssid+' at '+state.ap_ip);}
$('wifi-scan').onclick=async()=>{
  $('wifi-scan').disabled=true;
  try{const list=JSON.parse(await request('/api/wifi/scan')).sort((a,b)=>b.rssi-a.rssi);
    $('wifi-list').replaceChildren(...list.map(n=>{const li=document.createElement('li');
      li.textContent=(n.ssid||'(hidden)')+' · '+n.rssi+' dBm · channel '+n.channel+(n.open?' · open':'');return li;}));
    if(!list.length)message('No networks found.');
  }catch(e){message(e.message);}finally{$('wifi-scan').disabled=false;}
};
async function loadWifi(){try{const state=JSON.parse(await request('/api/wifi'));
  $('wifi-mode').value=state.mode;$('wifi-ssid').value=state.ssid;
  showWifi(state);
}catch(e){message(e.message);}}
function showUpload(s){
  $('upload-token').placeholder=s.token_set?'saved; leave empty to keep':'not set';
  $('upload-status').textContent=!s.url||!s.token_set?'Upload off (needs URL and token).':
    s.failed?'Last upload failed (status '+s.status+'); see device log.':
    s.last_ok_s<0?'Waiting for the first upload.':'Last upload OK '+s.last_ok_s+' s ago.';}
async function loadUpload(){try{const s=JSON.parse(await request('/api/upload'));
  if(document.activeElement!==$('upload-url'))$('upload-url').value=s.url;showUpload(s);}catch(e){message(e.message);}}
$('upload-form').onsubmit=async event=>{
  event.preventDefault();
  try{showUpload(JSON.parse(await request('/api/upload',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({url:$('upload-url').value.trim(),token:$('upload-token').value})})));
    $('upload-token').value='';message('Upload settings saved');}
  catch(e){message(e.message);}
};
function showCount(state){const el=$('free');el.textContent=state.free;
  el.className=state.free>2?'green':state.free>0?'orange':'red';
  if(document.activeElement!==$('capacity'))$('capacity').value=state.capacity;
  const hex=v=>v.toString(16).padStart(6,'0');
  state.colors.forEach((v,i)=>{if(document.activeElement!==$('color'+i))$('color'+i).value='#'+hex(v);});
  $('color-values').textContent='config.h: '+state.colors.map(v=>'0x'+hex(v).toUpperCase()).join(', ');}
async function loadCount(){try{showCount(JSON.parse(await request('/api/count')));}catch(e){message(e.message);}}
async function postCount(body){try{showCount(JSON.parse(await request('/api/count',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)})));}catch(e){message(e.message);}}
$('count-down').onclick=()=>postCount({delta:-1});
$('count-up').onclick=()=>postCount({delta:1});
for(let i=0;i<3;i++)$('color'+i).onchange=e=>postCount({color:i,rgb:parseInt(e.target.value.slice(1),16)});
$('set-capacity').onclick=()=>{const v=Number($('capacity').value);
  if(!Number.isInteger(v)||v<1||v>99){message('Spaces must be 1-99');return;}postCount({capacity:v});};
let offline=false;
async function poll(){
  if(firmware.offline||firmware.phase==='installing'){setTimeout(poll,2000);return;}
  try{const text=await request('/api/logs');if($('logs').textContent!==text){$('logs').textContent=text;$('logs').scrollTop=$('logs').scrollHeight;}
    showWifi(JSON.parse(await request('/api/wifi')));
    showCount(JSON.parse(await request('/api/count')));
    showUpload(JSON.parse(await request('/api/upload')));
    if(offline)loadWifi();
    offline=false;
  }catch(e){offline=true;}
  setTimeout(poll,2000);
}
async function pollSensors(){
  if(!firmware.offline&&firmware.phase!=='installing')await loadSensors();
  setTimeout(pollSensors,500);
}
checkFirmwareStatus();loadWifi();loadCount();loadUpload();poll();pollSensors();
</script></body></html>)HTML";
