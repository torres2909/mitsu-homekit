// Web UI served at "/". Plain HTML/CSS/JS, no build step.
// The only external file is the QR code library (loaded from cdnjs).
const char INDEX_HTML[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#f5f5f7" media="(prefers-color-scheme: light)">
<meta name="theme-color" content="#000000" media="(prefers-color-scheme: dark)">
<title>Aircon</title>
<style>
:root{
  --bg:#f5f5f7;--surface:#fff;--fill:#ececf0;--fg:#1d1d1f;--mut:#86868b;--line:rgba(0,0,0,.08);
  --accent:#0a84ff;--ok:#30d158;--bad:#ff453a;--shadow:0 1px 2px rgba(0,0,0,.04),0 8px 24px rgba(0,0,0,.04);--segon:#fff;
}
@media (prefers-color-scheme:dark){:root{
  --bg:#000;--surface:#1c1c1e;--fill:#2c2c2e;--fg:#f5f5f7;--mut:#8e8e93;--line:rgba(255,255,255,.08);--shadow:none;--segon:#636366;
}}
[data-mode=cool]{--accent:#0a84ff}[data-mode=heat]{--accent:#ff9f0a}[data-mode=auto]{--accent:#30d158}
[data-mode=dry]{--accent:#64d2ff}[data-mode=fan]{--accent:#8e8e93}[data-mode=off]{--accent:#8e8e93}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
html,body{margin:0;background:var(--bg);color:var(--fg)}
body{font:16px/1.4 -apple-system,BlinkMacSystemFont,"SF Pro Text","Segoe UI",Roboto,sans-serif;-webkit-font-smoothing:antialiased}
main{max-width:440px;margin:0 auto;padding:max(16px,env(safe-area-inset-top)) 16px 40px}
button{font:inherit;color:inherit;border:0;background:none;cursor:pointer;padding:0}
button:focus-visible{outline:2px solid var(--accent);outline-offset:2px}
header{display:flex;align-items:center;justify-content:space-between;height:44px;margin-bottom:8px}
.title{font-size:22px;font-weight:700;letter-spacing:-.02em}
.pill{display:inline-flex;align-items:center;gap:6px;font-size:13px;color:var(--mut);margin-left:10px}
.pill i{width:7px;height:7px;border-radius:50%;background:var(--bad)}.pill.ok i{background:var(--ok)}
.icon{width:36px;height:36px;border-radius:50%;display:grid;place-items:center;background:var(--fill)}
.icon svg{width:18px;height:18px;stroke:currentColor;fill:none;stroke-width:2;stroke-linecap:round;stroke-linejoin:round}

.hero{background:var(--surface);border-radius:24px;padding:28px 20px 20px;box-shadow:var(--shadow);text-align:center}
.status{font-size:14px;color:var(--mut);height:20px}
.status b{color:var(--accent);font-weight:600}
.dial{display:flex;align-items:center;justify-content:center;gap:20px;margin:14px 0 6px}
.step{width:52px;height:52px;border-radius:50%;background:var(--fill);font-size:26px;font-weight:300;display:grid;place-items:center}
.step:active{transform:scale(.94)}
.sp{font-size:76px;font-weight:200;letter-spacing:-.04em;line-height:1;min-width:170px;font-variant-numeric:tabular-nums}
.sp small{font-size:34px;vertical-align:top;margin-left:-4px;position:relative;top:6px;color:var(--mut)}
.off .sp,.off .step{opacity:.35}
.room{font-size:14px;color:var(--mut)}
.power{margin-top:20px;width:100%;height:50px;border-radius:14px;font-weight:600;background:var(--accent);color:#fff;transition:background .2s}
.off .power{background:var(--fill);color:var(--fg)}

.group{margin-top:24px}
.label{font-size:13px;color:var(--mut);margin:0 4px 8px;display:flex;justify-content:space-between}
.seg{display:flex;background:var(--fill);border-radius:12px;padding:3px;gap:2px}
.seg button{flex:1;height:36px;border-radius:9px;font-size:14px;font-weight:500;color:var(--mut);transition:background .15s,color .15s}
.seg button.on{background:var(--segon);color:var(--fg);box-shadow:0 1px 3px rgba(0,0,0,.12)}

.list{background:var(--surface);border-radius:16px;box-shadow:var(--shadow);overflow:hidden}
.list>*{padding:13px 16px;border-top:1px solid var(--line)}.list>*:first-child{border-top:0}
.kv{display:flex;justify-content:space-between;gap:12px;font-size:15px}.kv span:last-child{color:var(--mut);text-align:right;word-break:break-all}
.act{display:block;width:100%;text-align:left;font-size:15px;color:var(--accent)}.act.danger{color:var(--bad)}
.pair{display:flex;gap:16px;align-items:center}
#qr{background:#fff;padding:6px;border-radius:10px;line-height:0}
#qr img,#qr canvas{width:104px;height:104px}
.code{font-size:20px;font-weight:600;letter-spacing:.04em;white-space:nowrap;font-variant-numeric:tabular-nums}
.hint{font-size:13px;color:var(--mut);margin-top:4px}
input{font:inherit;color:inherit;background:var(--fill);border:0;border-radius:10px;padding:10px 12px;width:100%}
input[type=file]{padding:8px}
.sheet{position:fixed;inset:0;background:var(--bg);overflow:auto;transform:translateY(100%);transition:transform .3s cubic-bezier(.2,.8,.2,1);z-index:5}
.sheet.open{transform:none}
@media (prefers-reduced-motion:reduce){.sheet,.power,.seg button{transition:none}}
pre{font:11px/1.5 ui-monospace,Menlo,monospace;color:var(--mut);white-space:pre-wrap;word-break:break-all;margin:0;max-height:220px;overflow:auto}
.toast{position:fixed;left:50%;bottom:24px;transform:translateX(-50%);background:var(--fg);color:var(--bg);padding:10px 16px;border-radius:12px;font-size:14px;opacity:0;transition:opacity .2s;pointer-events:none;z-index:9}
.toast.show{opacity:1}
.hidden{display:none!important}
</style></head>
<body data-mode="off">
<main id="home" class="off">
  <header>
    <div><span class="title" id="brand">&nbsp;</span><span class="pill" id="link"><i></i><span>Connecting</span></span></div>
    <button class="icon" id="openSettings" aria-label="Settings"><svg viewBox="0 0 24 24"><circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.7 1.7 0 0 0 .3 1.8l.1.1a2 2 0 1 1-2.8 2.8l-.1-.1a1.7 1.7 0 0 0-1.8-.3 1.7 1.7 0 0 0-1 1.5V21a2 2 0 1 1-4 0v-.1a1.7 1.7 0 0 0-1.1-1.5 1.7 1.7 0 0 0-1.8.3l-.1.1a2 2 0 1 1-2.8-2.8l.1-.1a1.7 1.7 0 0 0 .3-1.8 1.7 1.7 0 0 0-1.5-1H3a2 2 0 1 1 0-4h.1a1.7 1.7 0 0 0 1.5-1.1 1.7 1.7 0 0 0-.3-1.8l-.1-.1a2 2 0 1 1 2.8-2.8l.1.1a1.7 1.7 0 0 0 1.8.3H9a1.7 1.7 0 0 0 1-1.5V3a2 2 0 1 1 4 0v.1a1.7 1.7 0 0 0 1 1.5 1.7 1.7 0 0 0 1.8-.3l.1-.1a2 2 0 1 1 2.8 2.8l-.1.1a1.7 1.7 0 0 0-.3 1.8V9a1.7 1.7 0 0 0 1.5 1H21a2 2 0 1 1 0 4h-.1a1.7 1.7 0 0 0-1.5 1z"/></svg></button>
  </header>

  <section class="hero">
    <div class="status" id="status">&nbsp;</div>
    <div class="dial">
      <button class="step" id="minus" aria-label="Lower temperature">−</button>
      <div class="sp" id="sp">--<small>°</small></div>
      <button class="step" id="plus" aria-label="Raise temperature">+</button>
    </div>
    <div class="room" id="room">Room --</div>
    <button class="power" id="power">Turn on</button>
  </section>

  <div class="group"><div class="label">Mode</div><div class="seg" id="mode"></div></div>
  <div class="group"><div class="label">Fan</div><div class="seg" id="fan"></div></div>
  <div class="group"><div class="label">Vane</div><div class="seg" id="vane"></div></div>

  <div class="group hidden" id="pairCard"><div class="label" id="pairTitle">Add to your home app</div>
    <div class="list"><div class="pair"><div class="qrbox"></div><div>
      <div class="code codeText">---</div>
      <div class="hint" id="pairHint"></div></div></div></div>
  </div>
</main>

<div class="sheet" id="settings" role="dialog" aria-label="Settings"><main>
  <header><span class="title">Settings</span>
    <button class="icon" id="closeSettings" aria-label="Close"><svg viewBox="0 0 24 24"><path d="M18 6 6 18M6 6l12 12"/></svg></button></header>

  <div class="group"><div class="label" id="ecoTitle">Pairing</div><div class="list">
    <div class="pair"><div class="qrbox"></div><div>
      <div class="code codeText">---</div><div class="hint" id="pairedText"></div></div></div>
  </div></div>

  <div class="group"><div class="label">Device</div><div class="list" id="dev"></div></div>

  <div class="group" id="otaGroup"><div class="label">Firmware update</div><div class="list">
    <div><input type="file" id="file" accept=".bin" aria-label="Firmware file"></div>
    <button class="act" id="upload">Install update</button>
  </div></div>

  <div class="group"><div class="label">Maintenance</div><div class="list">
    <button class="act" data-a="restart">Restart</button>
    <button class="act" data-a="unpair" id="unpairBtn">Remove from home app</button>
    <button class="act" data-a="wifi-reset">Forget Wi-Fi</button>
    <button class="act danger" data-a="factory-reset">Factory reset</button>
  </div><div class="hint" style="margin:8px 4px 0">Updates and maintenance ask for the pairing code shown above.</div></div>

  <div class="group"><div class="label">Diagnostics</div><div class="list"><div><pre id="log">No packets yet.</pre></div></div></div>
</main></div>

<div class="toast" id="toast" role="status"></div>

<script src="https://cdnjs.cloudflare.com/ajax/libs/qrcodejs/1.0.0/qrcode.min.js"></script>
<script>
const $=id=>document.getElementById(id);
let st=null,qrFor="",spTimer=null,pendingSp=null,lockUntil=0;
const MODES=[["auto","Auto"],["cool","Cool"],["heat","Heat"],["dry","Dry"],["fan","Fan"]];
const FANS=[["auto","Auto"],["quiet","Quiet"],["1","1"],["2","2"],["3","3"],["4","4"]];
const VANES=[["auto","Auto"],["1","1"],["2","2"],["3","3"],["4","4"],["5","5"],["swing","Swing"]];
const ACT={heat:"Heating",cool:"Cooling",auto:"Auto",dry:"Drying",fan:"Fan"};

function seg(el,items,key){items.forEach(([v,l])=>{const b=document.createElement("button");b.textContent=l;b.dataset.v=v;
  b.onclick=()=>{const p={[key]:v};if(key=="mode")p.power="on";optimistic(p);send(p)};$(el).append(b)})}
seg("mode",MODES,"mode");seg("fan",FANS,"fan");seg("vane",VANES,"vane");

function toast(t){const e=$("toast");e.textContent=t;e.classList.add("show");clearTimeout(e._t);e._t=setTimeout(()=>e.classList.remove("show"),2600)}
async function send(p){lockUntil=Date.now()+1500;try{const r=await fetch("/api/set",{method:"POST",body:new URLSearchParams(p)});
  if(r.ok)render(await r.json(),true);else toast("Couldn't change that setting")}catch(e){toast("Device not reachable")}}
function optimistic(p){if(!st)return;if(p.power)st.power=p.power=="on";if(p.mode)st.mode=p.mode;if(p.fan)st.fan=p.fan;if(p.vane)st.vane=p.vane;if(p.temp)st.setpoint=+p.temp;render(st,true)}

$("power").onclick=()=>{if(!st)return;const p={power:st.power?"off":"on"};optimistic(p);send(p)};
function bump(d){if(!st)return;pendingSp=Math.min(31,Math.max(16,(pendingSp??st.setpoint)+d));st.setpoint=pendingSp;render(st,true);
  clearTimeout(spTimer);spTimer=setTimeout(()=>{send({temp:pendingSp});pendingSp=null},500)}
$("plus").onclick=()=>bump(.5);$("minus").onclick=()=>bump(-.5);

function render(s,force){
  if(!force&&Date.now()<lockUntil)return;st=s;
  const on=s.power,mode=on?s.mode:"off";document.body.dataset.mode=mode;$("home").classList.toggle("off",!on);
  const l=$("link");l.classList.toggle("ok",s.connected);l.lastChild.textContent=s.connected?"Connected":"Not connected";
  const sp=s.setpoint%1?s.setpoint.toFixed(1):s.setpoint.toFixed(0);$("sp").innerHTML=sp+"<small>°</small>";
  $("room").textContent="Room "+(s.room==null?"--":s.room.toFixed(1)+"°");
  $("status").innerHTML=!s.connected?"Waiting for the indoor unit":!on?"Off":
    `<b>${ACT[s.mode]||s.mode}</b>${s.mode=="fan"||s.mode=="dry"?"":s.operating?" · running":" · idle"}`;
  $("power").textContent=on?"Turn off":"Turn on";
  for(const[k,v]of[["mode",on?s.mode:""],["fan",s.fan],["vane",s.vane]])
    $(k).querySelectorAll("button").forEach(b=>b.classList.toggle("on",b.dataset.v==v));
  const hk=s.pairing,eco=hk.platform;document.querySelectorAll(".codeText").forEach(e=>e.textContent=hk.code);
  $("brand").textContent=s.device.brand;document.title=s.device.brand;
  $("pairTitle").textContent="Add to "+eco;$("ecoTitle").textContent=eco;$("pairHint").textContent=hk.hint;
  $("unpairBtn").textContent="Remove from "+eco;$("otaGroup").classList.toggle("hidden",!s.device.ota);
  $("pairedText").textContent=hk.paired?"Added to "+eco:"Not added yet. "+hk.hint;
  $("pairCard").classList.toggle("hidden",hk.paired);
  if(qrFor!=hk.payload&&window.QRCode){document.querySelectorAll(".qrbox").forEach(b=>{b.innerHTML='<div id="qr"></div>';
    new QRCode(b.firstChild,{text:hk.payload,width:208,height:208,correctLevel:QRCode.CorrectLevel.M})});qrFor=hk.payload}
  const d=s.device,up=d.uptime,rows=[["Name",d.name],["Address",d.ip],["Wi-Fi",`${d.ssid} · ${d.rssi} dBm`],
    ["Indoor unit",s.connected?`Connected${s.compressor_hz?" · "+s.compressor_hz+" Hz":""}`:"No reply"],
    ["Firmware",d.firmware],["Uptime",up>86400?Math.floor(up/86400)+"d "+Math.floor(up%86400/3600)+"h":Math.floor(up/3600)+"h "+Math.floor(up%3600/60)+"m"]];
  $("dev").innerHTML=rows.map(([k,v])=>`<div class="kv"><span>${k}</span><span>${String(v).replace(/</g,"&lt;")}</span></div>`).join("");
}
async function poll(){try{render(await(await fetch("/api/state")).json())}catch(e){}}
setInterval(poll,3000);poll();

const sheet=$("settings");let logT=null;
$("openSettings").onclick=()=>{sheet.classList.add("open");pollLog();logT=setInterval(pollLog,3000);$("closeSettings").focus()};
$("closeSettings").onclick=()=>{sheet.classList.remove("open");clearInterval(logT);$("openSettings").focus()};
document.addEventListener("keydown",e=>{if(e.key=="Escape"&&sheet.classList.contains("open"))$("closeSettings").click()});
async function pollLog(){try{const t=await(await fetch("/api/log")).text();$("log").textContent=t||"No packets yet."}catch(e){}}

function askCode(){const c=prompt("Enter the pairing code");return c&&c.replace(/\D/g,"")}
document.querySelectorAll("[data-a]").forEach(b=>b.onclick=async()=>{
  const code=askCode();if(!code)return;
  const r=await fetch("/api/system",{method:"POST",body:new URLSearchParams({action:b.dataset.a,code})});
  toast(r.ok?b.textContent+": done":(await r.json()).error)});
$("upload").onclick=async()=>{const f=$("file").files[0];if(!f)return toast("Choose a .bin file first");
  const code=askCode();if(!code)return;const fd=new FormData();fd.append("code",code);fd.append("firmware",f);
  toast("Installing… keep this page open");try{const r=await fetch("/update",{method:"POST",body:fd});toast((await r.text()).trim())}catch(e){toast("Upload failed")}};
</script></body></html>)HTML";
