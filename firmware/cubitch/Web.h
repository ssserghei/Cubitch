// Web interface. One page (embedded below) + a small API. No authentication: home LAN only.
//   GET  /                       the page
//   GET  /api/status             JSON with everything the page shows
//   POST /api/cmd   c=<line>     runs a console command, returns its text output
//   POST /api/wifi  ssid=&pass=  stores Wi-Fi and reconnects
//   GET  /api/memes              JSON: event folders and files
//   POST /upload?event=<name>    multipart .cba upload into /emmc/memes/<name>/
//   GET  /delete?event=&file=    remove a meme
//   GET  /api/sounds             JSON: voice phrase folders and files (/emmc/sounds)
//   POST /upload?kind=sound&event=<name>   .wav upload into /emmc/sounds/<name>/ (same for /delete)
//   POST /update                 firmware update (.bin from arduino-cli), then reboot
// While the cube has no working Wi-Fi it opens the access point "Cubitch-Setup" (see Weather.h) and
// answers every DNS name, so a phone shows the page as a captive portal at 192.168.4.1.
#pragma once
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include "Memes.h"
#include "Sound.h"

static const char WEB_PAGE[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1"><title>Cubitch</title><style>
:root{--bg:#f4f5f7;--card:#fff;--fg:#1c1e21;--mut:#6b7280;--acc:#e5484d;--ok:#2f9e63;--line:#d9dce1}
@media(prefers-color-scheme:dark){:root{--bg:#111316;--card:#1b1e22;--fg:#e8eaed;--mut:#9aa1ab;--line:#2c3036}}
*{box-sizing:border-box}body{font:15px/1.45 system-ui,sans-serif;background:var(--bg);color:var(--fg);margin:0;padding:16px}
main{max-width:720px;margin:0 auto;display:grid;gap:12px}h1{font-size:20px;margin:0 0 4px}h2{font-size:15px;margin:0 0 10px}
section{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:14px;min-width:0}
.big{font-size:44px;font-weight:600;font-variant-numeric:tabular-nums;line-height:1.1}.mut{color:var(--mut);font-size:13px}
.row{display:flex;flex-wrap:wrap;gap:8px;align-items:center}.grid{display:grid;grid-template-columns:1fr 1fr;gap:12px}
@media(max-width:560px){.grid{grid-template-columns:1fr}}
button,input,select{font:inherit;color:inherit;background:transparent;border:1px solid var(--line);border-radius:8px;padding:6px 10px}
button{cursor:pointer}button.p{background:var(--acc);border-color:var(--acc);color:#fff}input[type=number]{width:5.5em}
input[type=range]{padding:0;flex:1;min-width:120px}table{border-collapse:collapse;width:100%}td,th{padding:4px 6px;text-align:left;font-weight:400}
th{color:var(--mut);font-size:13px}.bar{height:8px;border-radius:4px;background:var(--line);overflow:hidden;margin:8px 0}
.bar i{display:block;height:100%;background:var(--acc)}pre{white-space:pre-wrap;word-break:break-word;font-size:12px;margin:8px 0 0;max-height:220px;overflow:auto}
.tag{font-size:12px;border:1px solid var(--line);border-radius:6px;padding:1px 6px;color:var(--mut)}ul{margin:4px 0 10px;padding-left:18px}
</style></head><body><main>
<div class=row style="justify-content:space-between"><div><h1>Cubitch <a href=/focus style="font-size:14px;font-weight:400">· stats &amp; pet</a></h1><div class=mut id=sub>connecting...</div></div>
<img id=scr width=96 height=96 alt="screen" style="border-radius:50%;border:1px solid var(--line);background:#000"></div>
<div class=grid>
<section><h2>Timer <span class=tag id=tstate></span></h2><div class=big id=tleft>--:--</div><div class=bar><i id=tbar style="width:0"></i></div>
<div class=row><button class=p onclick="cmd('start 25')">25</button><button onclick="cmd('start 5')">5</button><button onclick="cmd('start 15')">15</button>
<button onclick="cmd('start 45')">45</button><input type=number id=tmin min=1 max=600 value=30><button onclick="cmd('start '+tmin.value)">Start</button></div>
<div class=row style="margin-top:8px"><button onclick="cmd('pause')">Pause / resume</button><button onclick="cmd('stop')">Stop</button></div>
<div class=mut style="margin-top:8px">Finished timers: <span id=pomo>0</span></div></section>
<section><h2>Weather <span class=tag id=clock></span></h2><div class=big id=wtemp>--</div><div id=wtext></div><div class=mut id=wmore></div>
<div class=row style="margin-top:10px"><input type=number id=lat step=0.01><input type=number id=lon step=0.01>
<button onclick="cmd('loc '+lat.value+' '+lon.value)">Set location</button><button onclick="cmd('weather')">Refresh</button></div></section>
</div>
<section><h2>Faces <span class=tag id=face></span></h2><table><thead><tr><th>Face<th>Minutes<th>Screen rotation<th></tr></thead><tbody id=faces></tbody></table>
<div class=mut>0 minutes = no timer on that face. Accelerometer: <span id=imu></span></div>
<div class=row style="margin-top:8px"><button onclick="cmd('calibrate')">Calibrate</button><button onclick="cmd('rotswap')">Swap upside-down sides</button>
<button onclick="cmd('imu')">Read sensor</button></div></section>
<section><h2>Sound and screen</h2><div class=row>Volume <input type=range id=vol min=0 max=100 onchange="cmd('vol '+this.value)">
Brightness <input type=range id=bl min=0 max=100 onchange="cmd('bl '+this.value)"></div>
<div class=row style="margin-top:8px"><button onclick="cmd('beep')">Beep</button><button onclick="cmd('alarm')">Alarm melody</button><button onclick="cmd('mic')">Mic level</button><button onclick="cmd('voice')">Voice commands</button></div></section>
<section><h2>Memes <span class=tag id=emmc></span></h2><div id=memes class=mut>loading...</div>
<div class=row><input id=ev list=evs value=timer_peek><datalist id=evs><option>boot<option>wake<option>timer_start<option>break_start<option>timer_peek
<option>timer_pause<option>timer_done<option>weather_clear<option>weather_cloudy<option>weather_fog<option>weather_rain<option>weather_snow<option>weather_storm<option>8ball_yes<option>8ball_maybe<option>8ball_no<option>dice_1<option>dice_6<option>voice_wake<option>voice_meme</datalist>
<input type=file id=mf accept=".cba,image/*,video/*"><button onclick=upMeme()>Convert and upload</button><label><input type=checkbox id=men onchange="cmd('memes '+(this.checked?'on':'off'))"> enabled</label></div>
<div class=row style="margin-top:8px">size <input type=number id=csz min=16 max=240 value=240> fps <input type=number id=cfps min=1 max=30 value=12>
from <input type=number id=cst min=0 step=0.1 value=0> s, take <input type=number id=cdur min=0.1 step=0.1 value=4> s</div>
<div class=mut style="margin-top:6px">Pick a GIF, picture or video: it is cropped to a square, converted in the browser and uploaded.
A size below 240 makes a smaller pop-up. Ready .cba files upload as they are.</div></section>
<section><h2>Voice phrases</h2><div id=snds class=mut>loading...</div>
<div class=row><input id=sev list=sevs value=timer_done><datalist id=sevs><option>boot<option>wake<option>sleep<option>timer_start<option>break_start
<option>timer_pause<option>timer_resume<option>timer_stop<option>timer_peek<option>timer_done<option>timer_remind<option>8ball_yes<option>8ball_maybe<option>8ball_no
<option>dice<option>dice_1<option>dice_6<option>claude_waiting<option>claude_remind<option>claude_done<option>claude_error<option>voice_wake
<option>weather_clear<option>weather_rain<option>weather_snow</datalist>
<input type=file id=sf accept="audio/*,.wav,.mp3,.m4a,.ogg"><button onclick=upSnd()>Convert and upload</button><label><input type=checkbox id=sen onchange="cmd('phrases '+(this.checked?'on':'off'))"> enabled</label></div>
<div class=row style="margin-top:8px">from <input type=number id=sst min=0 step=0.1 value=0> s, take <input type=number id=sdur min=0 step=0.1 value=0> s (0 = to the end)
<label><input type=checkbox id=strim checked> trim silence</label></div>
<div class=mut style="margin-top:6px">Any audio file (mp3, m4a, ogg, wav): the browser cuts it, trims the silence, levels it and makes a 16 kHz mono WAV.
An event with phrases speaks a random one instead of its melody; events without phrases keep the melody.</div></section>
<section><h2>Claude Code <span class=tag id=cst></span></h2><div id=csess class=mut>no sessions yet</div>
<div class=row style="margin-top:8px">Hide projects <input id=cign style="flex:1" placeholder="folder names, comma separated"><button onclick="cmd('claude ignore '+cign.value)">Save</button></div>
<div class=row style="margin-top:6px">Rename <input id=cali style="flex:1" placeholder="folder=Name, other=Other name"><button onclick="cmd('claude alias '+cali.value)">Save</button></div>
<div class=mut style="margin-top:8px">Hooks for Claude Code settings (this cube, with its token). Paste into <code>~/.claude/settings.json</code> or a project's <code>.claude/settings.local.json</code>:</div>
<textarea id=chook rows=6 readonly style="width:100%;margin-top:6px;font:12px/1.35 ui-monospace,monospace;color:inherit;background:transparent;border:1px solid var(--line);border-radius:8px;padding:8px"></textarea>
<div class=row style="margin-top:6px"><button onclick="navigator.clipboard&&navigator.clipboard.writeText($('chook').value);$('chook').select()">Select for copying</button>
<button onclick="cmd('claude clear')">Forget sessions</button></div>
<div class=row style="margin-top:8px"><button onclick="cmd('talk')">Talk to Claude</button><button onclick="cmd('talk stop')">Stop</button>
<span class=mut>voice bridge on the PC: <code>tools/voice-bridge</code>; on the cube hold the button after a reply or on NEEDS YOU</span></div></section>
<section><h2>Magic 8 Ball</h2><div class=row>Shake the cube to ask. Language <select id=lng onchange="ballLang(this.value)"><option value=ru>Русский<option value=en>English</select>
<button onclick="cmd('8ball')">Shake now</button><button onclick="cmd('dice')">Roll the dice</button></div>
<textarea id=ball rows=8 style="width:100%;margin-top:8px;font:13px/1.4 system-ui;color:inherit;background:transparent;border:1px solid var(--line);border-radius:8px;padding:8px"></textarea>
<div class=row style="margin-top:6px"><button onclick=ballSave()>Save answers</button><button onclick="$('ball').value='';ballSave()">Restore the classic 20</button></div>
<div class=mut style="margin-top:6px">One answer per line. First character: + yes, ? maybe, - no. Memes for the three kinds go into the events 8ball_yes, 8ball_maybe, 8ball_no.</div></section>
<div class=grid>
<section><h2>New Year &amp; demo <span class=tag id=xst></span></h2>
<div class=row><button class=p onclick="cmd('xmas')">Play the New Year intro</button><button onclick="cmd('xmas stop')">Stop it</button>
plays on the next <input type=number id=xleft min=0 max=20 style="width:4em"> power-ons <button onclick="cmd('xmas left '+xleft.value)">Set</button></div>
<div class=row style="margin-top:6px">Greeting <input id=x1 placeholder="С Новым годом!"><input id=x2 placeholder="2027"><button onclick="cmd('xmas text '+x1.value+'|'+x2.value)">Save</button></div>
<div class=row style="margin-top:6px"><button onclick="cmd('demo')">Start demo</button><button onclick="cmd('demo off')">Stop demo</button>
<label><input type=checkbox id=dx onchange="cmd('demo intro '+(this.checked?'on':'off'))"> after the intro</label>
and by itself after <input type=number id=didle min=0 max=1440 style="width:4em"> min idle <button onclick="cmd('demo idle '+didle.value)">Set</button><span class=mut>0 = never</span></div></section>
<section><h2>Wi-Fi <span class=tag id=wst></span></h2><div class=row><input id=ssid placeholder=network><input id=pass type=password placeholder=password>
<button onclick=setWifi()>Save and connect</button></div><div class=mut id=wifi style="margin-top:6px"></div></section>
<section><h2>System <span class=tag id=ver></span></h2><div class=mut id=sys></div>
<div class=mut style="margin-top:6px">Firmware is updated over USB.</div></section>
</div>
<section><h2>Console</h2><div class=row><input id=cin style="flex:1" placeholder="help" onkeydown="if(event.key=='Enter'){cmd(this.value);this.value=''}">
<button onclick="cmd(cin.value);cin.value=''">Send</button></div><pre id=log></pre></section>
</main><script>
const $=i=>document.getElementById(i),mm=s=>String(Math.floor(s/60)).padStart(2,'0')+':'+String(s%60).padStart(2,'0');
let built=false,busy=false;
function say(t){$('log').textContent=t}
async function cmd(c){if(!c)return;const r=await fetch('/api/cmd',{method:'POST',body:new URLSearchParams({c})});say('> '+c+'\n'+await r.text());poll()}
async function poll(){if(busy)return;try{const s=await(await fetch('/api/status')).json();
$('sub').textContent=(s.wifi.online?s.wifi.ssid+' · '+s.wifi.ip+' · '+s.wifi.rssi+' dBm':'setup access point')+' · up '+Math.floor(s.uptime/60)+' min';
$('tstate').textContent=s.timer.state;$('tleft').textContent=s.timer.total?mm(s.timer.left):'--:--';
$('tbar').style.width=(s.timer.total?100*s.timer.left/s.timer.total:0)+'%';$('pomo').textContent=s.pomodoros;
$('clock').textContent=s.time||'no time yet';const w=s.weather;$('wtemp').textContent=w.valid?Math.round(w.temp)+'°':'--';
$('wtext').textContent=w.valid?w.text:s.wifi.state;$('wmore').textContent=w.valid?'feels '+Math.round(w.feels)+'° · humidity '+w.hum+'% · wind '+Math.round(w.wind)+
' km/h · '+Math.round(w.tmin)+'..'+Math.round(w.tmax)+'° · rain '+w.rain+'% · '+Math.floor(w.age/60)+' min ago':'';
$('face').textContent='now: '+s.faceName;$('imu').textContent=s.imu;$('ver').textContent='v'+s.ver;$('wst').textContent=s.wifi.state;
$('wifi').textContent=s.wifi.ap?'Access point Cubitch-Setup is on (192.168.4.1)':'';$('sys').textContent='free heap '+Math.round(s.heap/1024)+' KB';
$('emmc').textContent=s.emmc.ok?s.emmc.free.toFixed(2)+' GB free of '+s.emmc.total.toFixed(2):'eMMC not mounted';
$('xst').textContent=(s.xmas.on?'intro playing · ':'')+(s.demo.on?'demo: '+s.demo.scene:'demo off');
if(document.activeElement!=xleft)xleft.value=s.xmas.left;
const cl=s.claude;$('cst').textContent=cl.events+' events';$('csess').innerHTML=cl.sessions.length?cl.sessions.map(q=>`<div><b>${q.project}</b> · ${q.state}${q.tool?' · '+q.tool:''}${q.note?' · '+q.note:''} <span class=mut>${Math.floor(q.secs/60)}:${String(q.secs%60).padStart(2,'0')}</span></div>`).join(''):'no sessions yet';
if(!built){$('cign').value=cl.ignore;$('cali').value=cl.alias;const ev=['SessionStart','UserPromptSubmit','PreToolUse','PostToolUse','PostToolUseFailure','PermissionRequest','Notification','Stop','StopFailure','SessionEnd'],
h={type:'command',command:'curl',args:['-s','-m','2','-o',navigator.platform.startsWith('Win')?'NUL':'/dev/null','-H','X-Cubitch-Token: '+cl.token,'-H','Content-Type: application/json','--data-binary','@-','http://'+location.host+'/api/claude'],async:true,timeout:5},
o={hooks:{}};ev.forEach(e=>o.hooks[e]=[{hooks:[h]}]);$('chook').value=JSON.stringify(o,null,1);
built=true;$('lat').value=s.lat;$('lon').value=s.lon;$('vol').value=s.vol;$('bl').value=s.bl;$('ssid').value=s.wifi.ssid;$('men').checked=s.memes;$('sen').checked=s.phrases;$('x1').value=s.xmas.l1;$('x2').value=s.xmas.l2;$('dx').checked=s.demo.intro;$('didle').value=s.demo.idle;$('lng').value=s.lang;ballLoad();
$('faces').innerHTML=s.faces.map((f,i)=>`<tr><td>${f.name}<td><input type=number min=0 max=600 value=${f.min} onchange="cmd('min ${i} '+this.value)">
<td><select onchange="cmd('rot ${i} '+this.value)">${[0,1,2,3].map(r=>`<option value=${r} ${r==f.rot?'selected':''}>${r*90}°`).join('')}</select>
<td><button onclick="cmd('face ${i}')">Flip here</button>`).join('')}}catch(e){$('sub').textContent='cube not reachable'}}
async function memes(){try{const m=await(await fetch('/api/memes')).json();$('memes').innerHTML=m.length?m.map(e=>`<b>${e.event}</b>
<button onclick="cmd('play ${e.event}${e.event=='timer_peek'||e.event=='timer_pause'?' pop':''}')">Play</button><ul>`+e.files.map(f=>`<li>${f.name} <span class=mut>${f.kb} KB</span>
<button onclick="delMeme('${e.event}','${f.name}')">Delete</button>`).join('')+'</ul>').join(''):'No memes on the cube yet.'}catch(e){}}
async function snds(){try{const m=await(await fetch('/api/sounds')).json();$('snds').innerHTML=m.length?m.map(e=>`<b>${e.event}</b>
<button onclick="cmd('say ${e.event}')">Say</button><ul>`+e.files.map(f=>`<li>${f.name} <span class=mut>${f.kb} KB</span>
<button onclick="cmd('say ${e.event} ${f.name}')">Play</button> <button onclick="delSnd('${e.event}','${f.name}')">Delete</button>`).join('')+'</ul>').join(''):'No phrases on the cube yet.'}catch(e){}}
async function delSnd(e,f){await fetch('/delete?kind=sound&event='+encodeURIComponent(e)+'&file='+encodeURIComponent(f));snds()}
async function toWav(file,st,dur,trim){const ac=new(window.AudioContext||window.webkitAudioContext)(),src=await ac.decodeAudioData(await file.arrayBuffer());ac.close&&ac.close();
const R=16000,a=Math.min(src.duration,Math.max(0,st)),b=dur>0?Math.min(src.duration,a+dur):src.duration;if(b-a<0.05)throw new Error('nothing in that time range');
const oc=new OfflineAudioContext(1,Math.ceil((b-a)*R),R),bs=oc.createBufferSource();bs.buffer=src;bs.connect(oc.destination);bs.start(0,a,b-a);
let x=(await oc.startRendering()).getChannelData(0),pk=0;for(const v of x)pk=Math.max(pk,Math.abs(v));if(pk<1e-4)throw new Error('the clip is silent');
if(trim){const th=pk*0.06,w=160;let s=0,e=x.length;while(s<e&&Math.abs(x[s])<th)s++;while(e>s&&Math.abs(x[e-1])<th)e--;
s=Math.max(0,s-w*10);e=Math.min(x.length,e+w*15);x=x.slice(s,e)}
const g=0.89/pk,n=x.length,o=new DataView(new ArrayBuffer(44+n*2)),str=(p,t)=>[...t].forEach((c,i)=>o.setUint8(p+i,c.charCodeAt(0)));
str(0,'RIFF');o.setUint32(4,36+n*2,true);str(8,'WAVEfmt ');o.setUint32(16,16,true);o.setUint16(20,1,true);o.setUint16(22,1,true);
o.setUint32(24,R,true);o.setUint32(28,R*2,true);o.setUint16(32,2,true);o.setUint16(34,16,true);str(36,'data');o.setUint32(40,n*2,true);
const f=Math.min(n,R/100);for(let i=0;i<n;i++){let v=x[i]*g;if(i<f)v*=i/f;if(n-i<f)v*=(n-i)/f;o.setInt16(44+i*2,Math.max(-32767,Math.min(32767,Math.round(v*32767))),true)}
let nm=file.name.replace(/\.[^.]*$/,'').replace(/[^A-Za-z0-9_-]+/g,'_').replace(/^_+|_+$/g,'').slice(0,32);
if(nm.replace(/_/g,'').length<3)nm='phrase_'+Date.now().toString(36);return new File([o.buffer],nm+'.wav')}
async function upSnd(){let f=$('sf').files[0];if(!f)return;try{busy=true;say('converting '+f.name+'...');f=await toWav(f,+$('sst').value||0,+$('sdur').value||0,$('strim').checked);
send('/upload?kind=sound&event='+encodeURIComponent($('sev').value),f,snds)}catch(e){busy=false;say('conversion failed: '+e.message)}}
async function delMeme(e,f){await fetch('/delete?event='+encodeURIComponent(e)+'&file='+encodeURIComponent(f));memes()}
function send(url,file,done){busy=true;const x=new XMLHttpRequest(),d=new FormData();d.append('f',file);x.open('POST',url);
x.upload.onprogress=e=>say('uploading '+file.name+': '+Math.round(100*e.loaded/e.total)+'%');x.onloadend=()=>{busy=false;say(file.name+': '+(x.status==200?'done':'failed '+x.status)+' '+x.responseText);done&&done()};x.send(d)}
function lzw(min,data,n){const out=new Uint8Array(n),clear=1<<min,eoi=clear+1,pre=new Uint16Array(4096),suf=new Uint8Array(4096),stk=new Uint8Array(4097);
let size=min+1,avail=clear+2,old=-1,bits=0,cur=0,op=0,ip=0,first=0,sp=0;for(let i=0;i<clear;i++)suf[i]=i;
while(op<n){while(bits<size){if(ip>=data.length)return out;cur|=data[ip++]<<bits;bits+=8}
let code=cur&((1<<size)-1);cur>>=size;bits-=size;if(code==clear){size=min+1;avail=clear+2;old=-1;continue}if(code==eoi)break;
if(old==-1){out[op++]=suf[code];old=code;first=code;continue}const inc=code;if(code>=avail){stk[sp++]=first;code=old}
while(code>=clear){stk[sp++]=suf[code];code=pre[code]}first=suf[code];stk[sp++]=first;
if(avail<4096){pre[avail]=old;suf[avail]=first;avail++;if((avail&((1<<size)-1))==0&&avail<4096)size++}
old=inc;while(sp&&op<n)out[op++]=stk[--sp];sp=0}return out}
function gifFrames(buf){const d=new Uint8Array(buf),W=d[6]|d[7]<<8,H=d[8]|d[9]<<8,cv=new Uint8ClampedArray(W*H*4),out=[];let p=13,gct=null;
if(d[10]&128){const n=3<<((d[10]&7)+1);gct=d.subarray(p,p+n);p+=n}let delay=100,trans=-1,disp=0,last=null;
while(p<d.length){const b=d[p++];if(b==0x3B)break;
if(b==0x21){const l=d[p++];if(l==0xF9){const f=d[p+1];delay=(d[p+2]|d[p+3]<<8)*10||100;trans=f&1?d[p+4]:-1;disp=f>>2&7;p+=d[p]+2}else{while(d[p])p+=d[p]+1;p++}}
else if(b==0x2C){const x=d[p]|d[p+1]<<8,y=d[p+2]|d[p+3]<<8,w=d[p+4]|d[p+5]<<8,h=d[p+6]|d[p+7]<<8,lf=d[p+8];p+=9;let ct=gct;
if(lf&128){const n=3<<((lf&7)+1);ct=d.subarray(p,p+n);p+=n}const min=d[p++];let len=0,q=p;while(d[q]){len+=d[q];q+=d[q]+1}
const data=new Uint8Array(len);let o=0;while(d[p]){data.set(d.subarray(p+1,p+1+d[p]),o);o+=d[p];p+=d[p]+1}p++;
if(last){if(last.disp==2)for(let r=last.y;r<last.y+last.h&&r<H;r++)cv.fill(0,(r*W+last.x)*4,(r*W+Math.min(W,last.x+last.w))*4);else if(last.disp==3&&last.save)cv.set(last.save)}
const save=disp==3?cv.slice():null,px=lzw(min,data,w*h),rows=[];
if(lf&64){for(const[s0,st]of[[0,8],[4,8],[2,4],[1,2]])for(let r=s0;r<h;r+=st)rows.push(r)}else for(let r=0;r<h;r++)rows.push(r);
for(let i=0;i<h;i++){const r=rows[i]+y;if(r>=H)continue;for(let c=0;c<w&&c+x<W;c++){const k=px[i*w+c];if(k==trans)continue;const t=(r*W+c+x)*4;cv[t]=ct[k*3];cv[t+1]=ct[k*3+1];cv[t+2]=ct[k*3+2];cv[t+3]=255}}
out.push({img:new ImageData(cv.slice(),W,H),ms:delay});last={disp,x,y,w,h,save};delay=100;trans=-1;disp=0}}return out}
function fit(src,w,h,ctx,n){const q=Math.min(w,h);ctx.drawImage(src,(w-q)/2,(h-q)/2,q,q,0,0,n,n);const d=ctx.getImageData(0,0,n,n).data,o=new Uint8Array(n*n*2);
for(let i=0,j=0;i<d.length;i+=4,j+=2){o[j]=(d[i]&0xF8)|(d[i+1]>>5);o[j+1]=((d[i+1]&0x1C)<<3)|(d[i+2]>>3)}return o}
async function toCba(file,n,fps,st,dur){const cv=document.createElement('canvas');cv.width=cv.height=n;const ctx=cv.getContext('2d',{willReadFrequently:true});
let fr=[],ms=Math.round(1000/fps);const max=600;
if(file.type.startsWith('video')){const v=document.createElement('video');v.muted=true;v.playsInline=true;v.src=URL.createObjectURL(file);
await new Promise((ok,no)=>{v.onloadeddata=ok;v.onerror=()=>no(new Error('this browser cannot play the video'))});
const end=Math.min(v.duration,st+dur);for(let t=st;t<end&&fr.length<max;t+=1/fps){await new Promise(ok=>{v.onseeked=ok;v.currentTime=t});
fr.push(fit(v,v.videoWidth,v.videoHeight,ctx,n));say('converting: frame '+fr.length)}URL.revokeObjectURL(v.src)}
else if(file.type=='image/gif'){const gf=gifFrames(await file.arrayBuffer()),tc=document.createElement('canvas');let t=0,sum=0;
if(gf.length){tc.width=gf[0].img.width;tc.height=gf[0].img.height;const tx=tc.getContext('2d');
for(const q of gf){if(t>=st*1000&&t<(st+dur)*1000&&fr.length<max){tx.putImageData(q.img,0,0);fr.push(fit(tc,tc.width,tc.height,ctx,n));sum+=q.ms}t+=q.ms}
if(fr.length)ms=Math.round(sum/fr.length)}}
else{const im=await createImageBitmap(file);fr.push(fit(im,im.width,im.height,ctx,n));ms=1000}
if(!fr.length)throw new Error('no frames in that time range');
const h=new DataView(new ArrayBuffer(16));[67,66,65,49].forEach((c,i)=>h.setUint8(i,c));h.setUint16(4,n,true);h.setUint16(6,n,true);h.setUint16(8,fr.length,true);h.setUint16(10,Math.max(20,ms),true);
return new File([h.buffer,...fr],file.name.replace(/\.[^.]*$/,'')+'.cba')}
async function upMeme(){let f=$('mf').files[0];if(!f)return;try{if(!/\.cba$/i.test(f.name)){busy=true;say('converting '+f.name+'...');
f=await toCba(f,Math.min(240,Math.max(16,+$('csz').value||240)),+$('cfps').value||12,+$('cst').value||0,+$('cdur').value||4)}
send('/upload?event='+encodeURIComponent($('ev').value),f,memes)}catch(e){busy=false;say('conversion failed: '+e.message)}}
async function ballLoad(){$('ball').value=await(await fetch('/api/8ball')).text()}
async function ballSave(){const r=await fetch('/api/8ball',{method:'POST',body:new URLSearchParams({text:$('ball').value})});say(await r.text());ballLoad()}
async function ballLang(v){await cmd('lang '+v);ballLoad()}
async function setWifi(){const r=await fetch('/api/wifi',{method:'POST',body:new URLSearchParams({ssid:$('ssid').value,pass:$('pass').value})});say(await r.text())}
poll();memes();snds();setInterval(poll,2000);setInterval(()=>{if(!busy)$('scr').src='/screen.bmp?'+Date.now()},3000);$('scr').src='/screen.bmp';
</script></body></html>)HTML";

class Web {
 public:
  explicit Web(Memes &m) : memes(m) {}
  // Hooks set by the app.
  String (*status)() = nullptr;                                 // JSON for /api/status
  String (*command)(const String &line) = nullptr;              // console command -> text
  void (*wifi)(const String &ssid, const String &pass) = nullptr;
  String (*ballGet)() = nullptr;                                // Magic 8 Ball answers of the current language
  bool (*ballSet)(const String &text) = nullptr;
  // Claude Code hook event. Returns an HTTP status: 200, or 401 when the token is wrong.
  // 'from' = the sender's address (the voice bridge announces itself this way).
  int (*claude)(const String &body, const String &token, const String &project, IPAddress from) = nullptr;
  const uint16_t *(*frame)() = nullptr;                         // UI frame buffer for /screen.bmp
  void (*soundStop)() = nullptr;                                 // stops a phrase before its file is replaced or deleted
  void (*extra)(WebServer &) = nullptr;                         // more routes (FocusPage.h)

  void loop() {
    bool ap = WiFi.getMode() & WIFI_AP, sta = WiFi.status() == WL_CONNECTED;
    if (!ap && !sta) return;
    if (!started) begin();
    if (ap != dnsOn) {
      dnsOn = ap;
      if (ap) dns.start(53, "*", WiFi.softAPIP()); else dns.stop();
    }
    if (sta && !mdnsOn) { mdnsOn = MDNS.begin("cubitch"); if (mdnsOn) MDNS.addService("http", "tcp", 80); }
    if (dnsOn) dns.processNextRequest();
    server.handleClient();
    if (rebootAt && (int32_t)(millis() - rebootAt) >= 0) ESP.restart();
  }

 private:
  WebServer server{80};
  DNSServer dns;
  Memes &memes;
  bool started = false, dnsOn = false, mdnsOn = false, upOk = false;
  int upFd = -1;
  String upDir, upName, upNote;
  uint32_t rebootAt = 0;

  void begin() {
    started = true;
    server.on("/", HTTP_GET, [this] { server.send_P(200, "text/html", WEB_PAGE); });
    server.on("/api/status", HTTP_GET, [this] { server.send(200, "application/json", status ? status() : "{}"); });
    server.on("/api/cmd", HTTP_POST, [this] { server.send(200, "text/plain", command ? command(server.arg("c")) : ""); });
    server.on("/api/wifi", HTTP_POST, [this] {
      if (!wifi || server.arg("ssid").isEmpty()) { server.send(400, "text/plain", "network name is empty\n"); return; }
      server.send(200, "text/plain", "Saved. The cube is joining '" + server.arg("ssid") + "'; open http://cubitch.local/ on that network.\n");
      delay(200);
      wifi(server.arg("ssid"), server.arg("pass"));
    });
    server.on("/screen.bmp", HTTP_GET, [this] { screenshot(); });
    server.on("/api/memes", HTTP_GET, [this] { server.send(200, "application/json", memesJson(MEME_ROOT)); });
    server.on("/api/sounds", HTTP_GET, [this] { server.send(200, "application/json", memesJson(SOUND_ROOT)); });
    server.on("/delete", HTTP_GET, [this] {
      String p = String(root()) + "/" + clean(server.arg("event")) + "/" + clean(server.arg("file"));
      memes.stop();
      if (soundStop) soundStop();
      bool ok = unlink(p.c_str()) == 0;
      server.send(ok ? 200 : 404, "text/plain", ok ? "deleted\n" : "not found\n");
    });
    server.on("/upload", HTTP_POST,
      [this] { server.send(upOk ? 200 : 500, "text/plain", upOk ? upNote + "\n" : "upload failed\n"); },
      [this] { memeUpload(); });
    server.on("/api/claude", HTTP_POST, [this] {
      String token = server.hasHeader("X-Cubitch-Token") ? server.header("X-Cubitch-Token") : server.arg("token");
      String project = server.hasHeader("X-Cubitch-Project") ? server.header("X-Cubitch-Project") : server.arg("project");
      int rc = claude ? claude(server.arg("plain"), token, project, server.client().remoteIP()) : 404;
      server.send(rc, "text/plain", rc == 200 ? "ok\n" : rc == 401 ? "wrong token\n" : "not available\n");
    });
    server.on("/api/8ball", HTTP_GET, [this] { server.send(200, "text/plain; charset=utf-8", ballGet ? ballGet() : ""); });
    server.on("/api/8ball", HTTP_POST, [this] {
      bool ok = ballSet && ballSet(server.arg("text"));
      server.send(ok ? 200 : 500, "text/plain", ok ? "saved\n" : "could not save (eMMC?)\n");
    });
    if (extra) extra(server);
    server.onNotFound([this] {  // captive portal: any other URL lands on the page
      server.sendHeader("Location", String("http://") + server.client().localIP().toString() + "/");
      server.send(302, "text/plain", "");
    });
    static const char *wanted[] = {"X-Cubitch-Token", "X-Cubitch-Project"};
    server.collectHeaders(wanted, 2);
    server.begin();
  }

  // The UI frame as a 24-bit BMP (the screen as drawn, before rotation; memes are not included).
  void screenshot() {
    const uint16_t *fb = frame ? frame() : nullptr;
    if (!fb) { server.send(404, "text/plain", "no frame buffer (PSRAM is off)\n"); return; }
    const int W = 240, H = 240, ROW = W * 3;
    uint8_t hdr[54] = {'B', 'M'};
    uint32_t size = 54 + ROW * H, off = 54, dib = 40, planesBpp = 1 | (24 << 16), img = ROW * H;
    int32_t wd = W, ht = H;
    memcpy(hdr + 2, &size, 4); memcpy(hdr + 10, &off, 4); memcpy(hdr + 14, &dib, 4);
    memcpy(hdr + 18, &wd, 4); memcpy(hdr + 22, &ht, 4); memcpy(hdr + 26, &planesBpp, 4); memcpy(hdr + 34, &img, 4);
    server.sendHeader("Cache-Control", "no-store");
    server.setContentLength(size);
    server.send(200, "image/bmp", "");
    server.sendContent((const char *)hdr, 54);
    uint8_t *row = (uint8_t *)ps_malloc(ROW * 8);
    if (!row) return;
    for (int y = H - 1; y >= 0;) {  // BMP rows go bottom-up
      int n = 0;
      for (; n < 8 && y >= 0; n++, y--) {
        const uint16_t *src = fb + y * W;
        uint8_t *dst = row + n * ROW;
        for (int x = 0; x < W; x++) {
          uint16_t c = src[x];
          *dst++ = (c & 0x1F) << 3; *dst++ = (c >> 5 & 0x3F) << 2; *dst++ = (c >> 11) << 3;
        }
      }
      server.sendContent((const char *)row, n * ROW);
    }
    free(row);
  }

  // Folder tree of the request: kind=sound -> voice phrases, otherwise memes.
  const char *root() { return server.arg("kind") == "sound" ? SOUND_ROOT : MEME_ROOT; }
  // Keeps letters, digits, '_', '-', '.'; no path separators, no leading dot.
  static String clean(const String &s) {
    String o;
    for (char c : s)
      if (isalnum((unsigned char)c) || c == '_' || c == '-' || (c == '.' && o.length())) o += c;
    return o.substring(0, 48);
  }
  void memeUpload() {
    HTTPUpload &up = server.upload();
    if (up.status == UPLOAD_FILE_START) {
      upOk = false;
      String ev = clean(server.arg("event")), name = clean(up.filename);
      if (!memes.ok() || ev.isEmpty() || name.isEmpty()) return;
      String dir = String(root()) + "/" + ev;
      mkdir(dir.c_str(), 0777);
      memes.stop();
      if (soundStop) soundStop();
      upDir = dir;
      upName = name;
      upFd = ::open((dir + "/" + name).c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
      upOk = upFd >= 0;
    } else if (up.status == UPLOAD_FILE_WRITE) {
      if (upFd >= 0 && write(upFd, up.buf, up.currentSize) != (int)up.currentSize) upOk = false;
    } else {  // END or ABORTED
      if (upFd >= 0) close(upFd);
      upFd = -1;
      if (up.status != UPLOAD_FILE_END) upOk = false;
      upNote = "ok";
      if (upOk) {
        String twin = duplicateOf(upDir, upName);
        if (twin.length()) { unlink((upDir + "/" + upName).c_str()); upNote = "duplicate of " + twin + ", not stored"; }
      }
    }
  }
  // Name of another file in dir with exactly the same content as 'name', or "".
  static String duplicateOf(const String &dir, const String &name) {
    struct stat me, other;
    String mine = dir + "/" + name;
    if (stat(mine.c_str(), &me)) return "";
    DIR *d = opendir(dir.c_str());
    if (!d) return "";
    String found;
    const size_t N = 16384;
    uint8_t *a = (uint8_t *)ps_malloc(N * 2), *b = a + N;
    if (!a) { closedir(d); return ""; }
    while (dirent *e = readdir(d)) {
      String path = dir + "/" + e->d_name;
      if (!strcasecmp(e->d_name, name.c_str()) || stat(path.c_str(), &other) || other.st_size != me.st_size) continue;
      int f1 = ::open(mine.c_str(), O_RDONLY), f2 = ::open(path.c_str(), O_RDONLY);
      bool same = f1 >= 0 && f2 >= 0;
      while (same) {
        int n1 = read(f1, a, N), n2 = read(f2, b, N);
        if (n1 != n2 || memcmp(a, b, n1 > 0 ? n1 : 0)) same = false;
        if (n1 <= 0) break;
      }
      if (f1 >= 0) close(f1);
      if (f2 >= 0) close(f2);
      if (same) { found = e->d_name; break; }
    }
    closedir(d);
    free(a);
    return found;
  }
  String memesJson(const char *rootDir) {
    String out = "[";
    DIR *d = memes.ok() ? opendir(rootDir) : nullptr;
    if (!d) return "[]";
    bool firstEv = true;
    while (dirent *e = readdir(d)) {
      if (e->d_type != DT_DIR) continue;
      String dir = String(rootDir) + "/" + e->d_name;
      DIR *s = opendir(dir.c_str());
      if (!s) continue;
      out += String(firstEv ? "" : ",") + "{\"event\":\"" + e->d_name + "\",\"files\":[";
      firstEv = false;
      bool first = true;
      while (dirent *f = readdir(s)) {
        struct stat st;
        if (stat((dir + "/" + f->d_name).c_str(), &st)) continue;
        out += String(first ? "" : ",") + "{\"name\":\"" + f->d_name + "\",\"kb\":" + String((long)(st.st_size / 1024)) + "}";
        first = false;
      }
      closedir(s);
      out += "]}";
    }
    closedir(d);
    return out + "]";
  }
};
