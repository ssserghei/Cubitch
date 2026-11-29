// Web page "Focus": pomodoro statistics with charts, the tamagotchi, timer routine and do-not-disturb settings.
//   GET /focus        the page (linked from the main page)
//   GET /api/focus    JSON {stats, focus, pet, faces}; changes go through /api/cmd as console commands
#pragma once
#include <WebServer.h>

static const char FOCUS_PAGE[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1"><title>Cubitch focus</title><style>
:root{--bg:#f4f5f7;--card:#fff;--fg:#1c1e21;--mut:#6b7280;--acc:#e5484d;--ok:#2f9e63;--line:#d9dce1;--pink:#e0608a;--c0:#e8eaee;--c1:#f7c1b8;--c2:#f08a78;--c3:#e5484d;--c4:#a8282d}
@media(prefers-color-scheme:dark){:root{--bg:#111316;--card:#1b1e22;--fg:#e8eaed;--mut:#9aa1ab;--line:#2c3036;--c0:#24282e;--c1:#5a2a28;--c2:#8e3a33;--c3:#d4473f;--c4:#ff7a6e}}
*{box-sizing:border-box}body{font:15px/1.45 system-ui,sans-serif;background:var(--bg);color:var(--fg);margin:0;padding:16px}
main{max-width:720px;margin:0 auto;display:grid;gap:12px}h1{font-size:20px;margin:0}h2{font-size:15px;margin:0 0 10px}a{color:var(--acc)}
section{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:14px;min-width:0}
.row{display:flex;flex-wrap:wrap;gap:8px;align-items:center}.mut{color:var(--mut);font-size:13px}
button,input,select{font:inherit;color:inherit;background:transparent;border:1px solid var(--line);border-radius:8px;padding:6px 10px}
button{cursor:pointer}button.p{background:var(--acc);border-color:var(--acc);color:#fff}input[type=number]{width:4.5em}
.tiles{display:grid;grid-template-columns:repeat(5,1fr);gap:8px}@media(max-width:560px){.tiles{grid-template-columns:repeat(3,1fr)}}
.tile{border:1px solid var(--line);border-radius:10px;padding:8px}.tile b{display:block;font-size:26px;font-variant-numeric:tabular-nums;line-height:1.1}
.chart{display:flex;align-items:flex-end;gap:4px;height:130px;margin-top:10px}.chart div{flex:1;display:flex;flex-direction:column;align-items:center;justify-content:flex-end;height:100%;min-width:0}
.chart i{display:block;width:100%;background:var(--acc);border-radius:4px 4px 0 0;min-height:2px}.chart span{font-size:11px;color:var(--mut);white-space:nowrap}
.chart em{font-style:normal;font-size:11px}.heat{display:grid;grid-auto-flow:column;grid-template-rows:repeat(7,12px);gap:3px;margin-top:10px;overflow-x:auto}
.heat i{width:12px;height:12px;border-radius:3px;background:var(--c0)}.bar{height:8px;border-radius:4px;background:var(--line);overflow:hidden;margin:4px 0 8px}
.bar i{display:block;height:100%}table{border-collapse:collapse;width:100%}td{padding:3px 6px}td.n{text-align:right;font-variant-numeric:tabular-nums}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:12px}@media(max-width:560px){.grid{grid-template-columns:1fr}}label{white-space:nowrap}
</style></head><body><main>
<div class=row style="justify-content:space-between"><div><h1>Focus &amp; pet</h1><div class=mut><a href=/>← back to Cubitch</a></div></div>
<img id=scr width=96 height=96 alt="screen" style="border-radius:50%;border:1px solid var(--line);background:#000"></div>
<section><h2>Pomodoros</h2><div class=tiles><div class=tile><span class=mut>Today</span><b id=today>0</b></div>
<div class=tile><span class=mut>This week</span><b id=week>0</b></div><div class=tile><span class=mut>Streak, days</span><b id=streak>0</b></div>
<div class=tile><span class=mut>Best streak</span><b id=best>0</b></div><div class=tile><span class=mut>Total</span><b id=total>0</b></div></div>
<div class=chart id=chart></div><div class=mut id=chartNote style="margin-top:6px"></div>
<div class=heat id=heat title="last 12 weeks"></div><div class=mut style="margin-top:6px">Last 12 weeks, one square per day, Monday on top.</div></section>
<div class=grid>
<section><h2>Pet <span class=mut id=pstage></span></h2><div style="font-size:18px;font-weight:600" id=pname></div><div id=psay class=mut></div>
<div class=mut style="margin-top:8px">Food</div><div class=bar><i id=pfood style="background:var(--acc)"></i></div>
<div class=mut>Joy</div><div class=bar><i id=pjoy style="background:var(--pink)"></i></div>
<div class=mut>Experience <span id=pxp></span></div><div class=bar><i id=pxpb style="background:var(--ok)"></i></div>
<div class=mut id=pmore></div>
<div class=row style="margin-top:8px"><button class=p onclick="cmd('pet show')">Show on the cube</button><button onclick="cmd('pet pat')">Pat</button><button onclick="cmd('pet feed')">Give a cookie</button></div>
<div class=row style="margin-top:8px"><input id=pnm style="flex:1" placeholder=name><button onclick="cmd('pet name '+pnm.value)">Rename</button></div>
<div class=row style="margin-top:8px">Hat <select id=phat onchange="cmd('pet hat '+this.value)"></select></div>
<div class=mut style="margin-top:8px">A finished focus timer feeds it, a break cheers it up, a finished Claude Code task brings a cookie.
On the idle screen the button opens it: shake to pat, button again to give a cookie. Hats for days in a row: bow 2, cap 3, party 5, top hat 7, crown 14.</div></section>
<section><h2>This week's tasks</h2><table id=tasks></table>
<div class=row style="margin-top:10px"><input id=task style="flex:1" placeholder="what are you working on?"><button class=p onclick="cmd('task '+(task.value||'-'))">Set task</button></div>
<div class=mut style="margin-top:6px">Shown on the timer and logged with every finished focus timer. Empty = no task.</div></section>
</div>
<section><h2>Timer routine</h2><div class=row><button onclick="cmd('preset 25')">Preset 25 / 5</button><button onclick="cmd('preset 50')">Preset 50 / 10</button>
<span class=mut id=faces></span></div>
<div class=row style="margin-top:8px">Long break of <input type=number id=lmin min=1 max=90> min after every <input type=number id=lnum min=0 max=12> focus timers
<button onclick="cmd('focus long '+lnum.value+' '+lmin.value)">Save</button></div>
<div class=row style="margin-top:8px">A timer up to <input type=number id=bmax min=1 max=30> min is a break <button onclick="cmd('focus break '+bmax.value)">Save</button>
<label><input type=checkbox id=rem onchange="cmd('focus remind '+(this.checked?'on':'off'))"> water and stretch reminders in breaks</label></div>
<div class=row style="margin-top:8px"><button onclick="cmd('start 25')">Start focus</button><button onclick="cmd('start 5')">Start break</button><button onclick="cmd('focus cycle')">New cycle</button>
<span class=mut id=cyc></span></div></section>
<section><h2>Do not disturb <span class=mut id=dst></span></h2>
<div class=row>Screen down <select id=dnd onchange="cmd('focus dnd '+this.value)"><option value=off>is just sleep<option value=mute>mutes the cube<option value=timer>mutes and starts a focus timer</select>
of <input type=number id=dmin min=1 max=180> min <button onclick="cmd('focus dndmin '+dmin.value)">Save</button></div>
<div class=row style="margin-top:8px">only between <input type=number id=hf min=0 max=24> and <input type=number id=ht min=0 max=24> h
<button onclick="cmd('focus hours '+hf.value+' '+ht.value)">Save</button></div>
<div class=row style="margin-top:8px">Post my status <select id=ntf onchange="cmd('focus notify '+this.value)"><option value=off>never<option value=dnd>only when the cube lies screen-down<option value=all>for every focus timer</select></div>
<div class=row style="margin-top:8px"><input id=hook style="flex:1" placeholder="webhook URL (Slack incoming webhook, Discord, n8n...)"><button onclick="cmd('focus hook '+(hook.value||'-'))">Save</button></div>
<div class=row style="margin-top:6px"><input id=slk style="flex:1" placeholder="Slack user token xoxp-... (sets status and pauses notifications)"><button onclick="cmd('focus slack '+(slk.value||'-'))">Save</button></div>
<div class=row style="margin-top:6px"><input id=tgt style="flex:1" placeholder="Telegram bot token"><input id=tgc placeholder="chat id" style="width:9em">
<button onclick="cmd(tgt.value?'focus telegram '+tgt.value+' '+tgc.value:'focus telegram -')">Save</button></div>
<div class=row style="margin-top:8px"><button onclick="cmd('focus test')">Send a test</button><span class=mut id=last></span></div>
<div class=mut style="margin-top:6px">Saved secrets are not shown again; leave a field empty and press Save to remove it.
The Slack token needs the users.profile:write and dnd:write scopes. For Telegram, create a bot with @BotFather and send it a message first.</div></section>
<pre id=log class=mut style="white-space:pre-wrap"></pre>
</main><script>
const $=i=>document.getElementById(i);let built=false;
async function cmd(c){const r=await fetch('/api/cmd',{method:'POST',body:new URLSearchParams({c})});$('log').textContent='> '+c.replace(/(xoxp-|bot)?[0-9]{6,}:?[A-Za-z0-9_-]{10,}/g,'***')+'\n'+await r.text();poll()}
function day(d){const t=new Date(d+'T12:00');return t}
async function poll(){try{const j=await(await fetch('/api/focus')).json(),s=j.stats,f=j.focus,p=j.pet;
for(const k of['today','week','streak','best','total'])$(k).textContent=s[k];
const last=s.days.slice(-14),mx=Math.max(4,...last.map(d=>d[1]));
$('chart').innerHTML=last.map(d=>{const t=day(d[0]);return`<div title="${d[0]}: ${d[1]} pomodoros, ${d[2]} min, ${d[3]} breaks"><em>${d[1]||''}</em><i style="height:${100*d[1]/mx}%"></i><span>${['Su','Mo','Tu','We','Th','Fr','Sa'][t.getDay()]} ${t.getDate()}</span></div>`}).join('');
$('chartNote').textContent=s.clock?'Last 14 days: '+last.reduce((a,d)=>a+d[2],0)+' focus minutes, '+last.reduce((a,d)=>a+d[3],0)+' breaks.':'The cube has no clock yet (Wi-Fi), results wait in memory.';
let h='';if(s.days.length){const first=day(s.days[0][0]),pad=(first.getDay()+6)%7;for(let i=0;i<pad;i++)h+='<i style="visibility:hidden"></i>';
for(const d of s.days){const n=d[1],c=n==0?0:n<3?1:n<6?2:n<9?3:4;h+=`<i title="${d[0]}: ${n}" style="background:var(--c${c})"></i>`}}$('heat').innerHTML=h;
$('tasks').innerHTML=s.tasks.length?s.tasks.map(t=>`<tr><td>${t[0].replace(/</g,'&lt;')}<td class=n>${t[2]} × <td class=n>${Math.floor(t[1]/60)}h ${t[1]%60}m`).join(''):'<tr><td class=mut>No finished focus timers in the last 7 days.';
$('pname').textContent=p.name;$('pstage').textContent=p.stage+' · '+p.mood;$('psay').textContent=p.say;$('pfood').style.width=p.food+'%';$('pjoy').style.width=p.joy+'%';
$('pxp').textContent=p.xp+(p.next?' / '+p.next:'');$('pxpb').style.width=(p.next?100*p.xp/p.next:100)+'%';
$('pmore').textContent='cookies '+p.cookies+' · meals '+p.meals+' · pats '+p.pats+' · wearing: '+p.hat;
$('cyc').textContent='now: '+f.kind+(f.running?' running':'')+', '+f.cycle+' of '+f.longEvery+' before the long break'+(f.noBreak>=3?' · '+f.noBreak+' in a row without a break!':'');
$('faces').textContent='sides A/B/C/D: '+j.faces.join(' / ')+' min';$('dst').textContent=f.dndOn?'on now':'';
$('last').textContent='webhook '+(f.hook?'set':'-')+' · Slack '+(f.slack?'set':'-')+' · Telegram '+(f.tg?'set':'-')+' · last post: '+f.last;
if(!built){built=true;$('pnm').value=p.name;$('phat').innerHTML=['auto',...p.unlocked].map(x=>`<option ${x==p.hatSel?'selected':''}>${x}`).join('');
$('task').value=f.task;$('lmin').value=f.longMin;$('lnum').value=f.longEvery;$('bmax').value=f.breakMax;$('rem').checked=f.remind;
$('dnd').value=['off','mute','timer'][f.dnd];$('dmin').value=f.dndMin;$('hf').value=f.from;$('ht').value=f.to;$('ntf').value=['off','dnd','all'][f.notify]}
$('scr').src='/screen.bmp?'+Date.now()}catch(e){$('log').textContent='cube not reachable'}}
poll();setInterval(poll,4000);
</script></body></html>)HTML";

static inline void focusPageRoutes(WebServer &srv, String (*json)()) {
  static WebServer *s = nullptr;
  static String (*js)() = nullptr;
  s = &srv;
  js = json;
  srv.on("/focus", HTTP_GET, [] { s->send_P(200, "text/html", FOCUS_PAGE); });
  srv.on("/api/focus", HTTP_GET, [] { s->send(200, "application/json", js ? js() : "{}"); });
}
