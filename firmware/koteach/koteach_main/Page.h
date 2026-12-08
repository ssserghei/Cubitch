// The cat's web page (http://<address>/): brightness, volume, battery, Wi-Fi, Claude Code sessions, hook settings.
// It reads /api/status every 2 s and changes settings through /api/set; nothing is built on the device.
#pragma once
#include <Arduino.h>

static const char PAGE_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang=ru><head><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1">
<title>Koteach</title>
<style>
body{font-family:system-ui,sans-serif;background:#111;color:#eee;margin:0;padding:16px;max-width:560px;margin:auto}
h1{font-size:22px;margin:4px 0 16px}h2{font-size:15px;color:#999;margin:0 0 10px;font-weight:600;text-transform:uppercase;letter-spacing:.05em}
.card{background:#1c1c1c;border-radius:12px;padding:14px 16px;margin-bottom:12px}
.row{display:flex;align-items:center;gap:12px;margin:8px 0}.row label{width:90px;color:#bbb}
input[type=range]{flex:1;accent-color:#5fe7f8}.val{width:48px;text-align:right;font-variant-numeric:tabular-nums}
.bat{display:flex;align-items:center;gap:14px;font-size:20px}.cell{width:64px;height:28px;border:2px solid #eee;border-radius:5px;position:relative}
.cell:after{content:"";position:absolute;right:-7px;top:8px;width:4px;height:10px;background:inherit;border-radius:0 2px 2px 0}
.fill{height:100%;border-radius:2px}.muted{color:#888;font-size:14px}
.s{display:flex;gap:10px;align-items:center;padding:6px 0;border-top:1px solid #2a2a2a}.s:first-child{border-top:0}
.dot{width:10px;height:10px;border-radius:50%;flex:none}.grow{flex:1;min-width:0}.grow div{white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
button{background:#2b2b2b;color:#eee;border:0;border-radius:8px;padding:8px 12px;margin:3px;font-size:14px;cursor:pointer}button:hover{background:#383838}
button.red{background:#5a1f1f}pre{background:#0b0b0b;padding:10px;border-radius:8px;overflow:auto;font-size:13px}
</style></head><body>
<h1>🐱 Koteach · Claude Code</h1>
<div class=card><h2>Экран и звук</h2>
<div class=row><label>Яркость</label><input id=bright type=range min=0 max=100 step=5><span class=val id=brightV></span></div>
<div class=row><label>Громкость</label><input id=vol type=range min=0 max=100 step=5><span class=val id=volV></span></div>
</div>
<div class=card><h2>Батарея</h2><div class=bat><div class=cell id=cell><div class=fill id=fill></div></div><span id=soc>—</span><span id=chg class=muted></span></div>
<div class=muted id=batx style="margin-top:6px"></div>
<label class=row style="cursor:pointer"><input type=checkbox id=saver onchange="fetch('/api/set?saver='+(this.checked?1:0),{method:'POST'}).then(refresh)">
<span>Бережный режим: заряд до 80 %, выключение при 10 %</span></label></div>
<div class=card><h2>Сессии Claude Code</h2><div id=sessions class=muted>—</div>
<button onclick="fetch('/api/clear',{method:'POST'}).then(refresh)">сбросить все</button></div>
<div class=card><h2>Проверка</h2>
<button onclick="test('waiting')">NEEDS YOU</button><button onclick="test('done')">DONE</button>
<button onclick="test('error')">ERROR</button><button onclick="test('remind')">напоминание</button><button onclick="test('clear')">очистить</button>
<button class=red onclick="off()">Выключить</button></div>
<div class=card><h2>Прошивка MAIN по Wi-Fi</h2>
<input type=file id=fw accept=".bin"> <button onclick="ota()">Прошить</button> <span id=otaS class=muted></span></div>
<div class=card><h2>Хуки</h2><div class=muted>В <code>tools/claude-hooks/cubitch-hook.conf</code> репозитория Cubitch:</div><pre id=conf></pre>
<div class=muted id=net></div></div>
<script>
const $=id=>document.getElementById(id);
const colors={waiting:'#ff8c00',error:'#f33',done:'#3c3',working:'#5fe7f8',idle:'#777'};
const chargeName=['от батареи','предзаряд','заряжается','заряжена'];
let typing={};
function age(s){return s<3600?Math.floor(s/60)+':'+String(s%60).padStart(2,'0'):Math.floor(s/3600)+'ч'+String(Math.floor(s/60)%60).padStart(2,'0')}
function esc(t){return String(t).replace(/[&<>]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;'}[c]))}
async function refresh(){
  try{
    const d=await (await fetch('/api/status')).json();
    for(const k of ['bright','vol']){const v=k=='vol'?d.volume:d.brightness;if(!typing[k])$(k).value=v;$(k+'V').textContent=$(k).value+'%'}
    const b=d.battery;$('saver').checked=b.saver;
    if(b.soc<0){$('soc').textContent='нет данных';$('fill').style.width='0'}
    else{
      const chg=b.charge==1||b.charge==2,col=chg?'#5fe7f8':b.charge==3||b.usb?'#3c3':b.soc<=15?'#f33':b.soc<=30?'#fd0':'#eee';
      $('fill').style.width=b.soc+'%';$('fill').style.background=col;$('cell').style.borderColor=col;
      $('soc').textContent=(chg?'⚡ ':'')+b.soc+'%';$('chg').textContent=chargeName[b.charge]+(b.usb&&!chg&&b.charge!=3?', USB':'');
      $('batx').textContent=(b.mv/1000).toFixed(2)+' В, '+b.ma+' мА'+(b.held?' · зарядка остановлена на 80 %':'');
    }
    const ss=d.claude.sessions;
    $('sessions').innerHTML=ss.length?ss.map(s=>`<div class=s><span class=dot style="background:${colors[s.state]}"></span><div class=grow><div><b>${esc(s.project)}</b> · ${s.state}</div><div class=muted>${esc(s.state=='working'?s.tool:s.note)}</div></div><span class=muted>${age(s.secs)}</span></div>`).join(''):'нет активных сессий';
    tok=d.token;$('conf').textContent='url=http://'+d.ip+'\ntoken='+d.token;
    $('net').textContent='Wi-Fi '+d.ssid+', '+d.rssi+' dBm · событий: '+d.claude.events;
  }catch(e){}
}
for(const k of ['bright','vol']){
  const el=$(k);let t;
  el.oninput=()=>{typing[k]=1;$(k+'V').textContent=el.value+'%';clearTimeout(t);t=setTimeout(()=>fetch('/api/set?'+k+'='+el.value,{method:'POST'}),120)};
  el.onchange=()=>{fetch('/api/set?'+k+'='+el.value,{method:'POST'});setTimeout(()=>typing[k]=0,1500)};
}
function test(e){fetch('/api/test?event='+e,{method:'POST'}).then(refresh)}
let tok='';
async function ota(){const f=$('fw').files[0];if(!f)return;const fd=new FormData();fd.append('firmware',f);
  $('otaS').textContent='загрузка...';
  try{const r=await fetch('/update?token='+tok,{method:'POST',body:fd});$('otaS').textContent=await r.text()}catch(e){$('otaS').textContent='ошибка'}}
function off(){if(confirm('Выключить кота? Включается кнопкой ON.'))fetch('/api/off',{method:'POST'})}
refresh();setInterval(refresh,2000);
</script></body></html>)HTML";
