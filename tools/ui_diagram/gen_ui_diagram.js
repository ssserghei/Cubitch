// Draws docs/images/ui_state_diagram.svg (nRF24L01-datasheet style state diagram of the cube screens).
// Edit the node table N (position, circle kind, text) and the edge table E (from, to, label, bold, bend, label dx, dy, label position 0..1, two-way).
// Run: node tools/ui_diagram/gen_ui_diagram.js docs/images/ui_state_diagram.svg   (open the SVG in a browser to export a PNG)
const fs = require('fs');
// kind: rec (bold circle), pos (thin circle), tr (dashed), cloud
const N = {
  off:   {x:720, y:90,  r:0,  kind:'cloud', t:['Нет питания']},
  boot:  {x:720, y:245, r:46, kind:'tr',  t:['Загрузка','~1 с']},
  xmas:  {x:965, y:205, r:46, kind:'tr',  t:['Ёлка','~1 мин']},
  demo:  {x:1200,y:150, r:48, kind:'pos', t:['Демо','9 сцен']},
  W:     {x:720, y:440, r:64, kind:'rec', t:['Погода','и часы']},
  T:     {x:1085,y:530, r:62, kind:'rec', t:['Таймер','идёт']},
  P:     {x:1345,y:470, r:48, kind:'pos', t:['Пауза']},
  D:     {x:1265,y:770, r:62, kind:'rec', t:['Готово!','+1']},
  S:     {x:370, y:570, r:64, kind:'rec', t:['Сон','или DND']},
  pet:   {x:470, y:300, r:50, kind:'pos', t:['Питомец','30 с']},
  ball:  {x:430, y:850, r:46, kind:'tr',  t:['8 Ball','~10 с']},
  dice:  {x:600, y:930, r:46, kind:'tr',  t:['Кость','8 с']},
  dev:   {x:790, y:945, r:46, kind:'tr',  t:['Статус','15 с']},
  yes:   {x:965, y:900, r:46, kind:'tr',  t:['YES?','7 с']},
  cl:    {x:1330,y:300, r:50, kind:'tr',  t:['Claude','Code']},
};
// [from,to,label lines,bold,bend,labelDx,labelDy]
const E = [
  ['off','boot',['USB 5 В'],1,0,40,0],
  ['boot','W',['xmasLeft = 0'],1,0,50,0],
  ['boot','xmas',['xmasLeft > 0'],0,-20,0,-8],
  ['xmas','demo',['конец песни','или btn'],0,-15,0,-16],
  ['demo','W',['btn / переворот /','встряска / Claude'],0,40,55,10,0.42],
  ['W','demo',['простой ≥ N мин','(N = 0: выкл.)'],0,40,40,0,0.8],
  ['W','T',['face = A/B/C/D','25/5/15/45 мин'],1,-30,0,-18],
  ['T','W',['face = UP'],1,-30,0,8],
  ['T','P',['btn'],0,-25,0,-6],
  ['P','T',['btn'],0,-25,0,10],
  ['T','D',['осталось 0 с'],1,-25,40,0],
  ['D','W',['btn'],1,-60,-10,0],
  ['D','T',['face = другой бок'],0,-25,-60,12],
  ['W','pet',['btn или','питомец голоден'],0,-25,-30,10],
  ['pet','W',['30 с /','btn, если сыт'],0,-25,40,-10],
  ['W','S',['face = DOWN'],1,-25,0,-10],
  ['S','W',['face = UP'],1,-25,10,14],
  ['S','T',['face = A..D'],0,150,0,-12,0.5],
  ['T','S',['face = DOWN'],0,-190,-10,14,0.25],
  ['W','ball',['встряска','⇄ конец'],0,0,-45,0,0.85,1],
  ['W','dice',['перекат, бросок','⇄ 8 с'],0,0,-50,0,0.7,1],
  ['W','dev',['btn ≥ 0,7 с','⇄ 15 с / btn'],0,0,-48,0,0.72,1],
  ['W','yes',['«Hi ESP»','⇄ 7 с'],0,0,-40,0,0.82,1],
  ['yes','T',['команда start'],0,-30,45,0],
  ['W','cl',['хук: работает'],0,-30,0,-10,0.75],
  ['T','cl',['хук: ждёт /','ошибка / Stop'],0,-25,55,0],
  ['cl','W',['btn «видел» /','сессия ушла'],0,-30,20,18],
];
const W = 1460, H = 1020;
let s = `<svg xmlns="http://www.w3.org/2000/svg" width="${W}" height="${H}" viewBox="0 0 ${W} ${H}" font-family="Arial, Helvetica, sans-serif">
<defs>
<marker id="ab" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="5" markerHeight="5" orient="auto-start-reverse"><path d="M0,0 L10,5 L0,10 z" fill="#111"/></marker>
<marker id="at" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="9" markerHeight="9" orient="auto-start-reverse"><path d="M0,1 L10,5 L0,9 z" fill="#888"/></marker>
</defs>
<rect width="100%" height="100%" fill="#fff"/>
<text x="${W/2}" y="${H-12}" text-anchor="middle" font-size="18" font-style="italic" fill="#222">Cubitch: диаграмма состояний экрана (firmware/cubitch/cubitch.ino)</text>
`;
const cloud = (x,y,label,sc=1)=>`<path transform="translate(${x},${y}) scale(${sc})" d="M-50,20 C-75,20 -75,-8 -52,-10 C-55,-35 -20,-42 -8,-25 C0,-48 40,-45 40,-20 C65,-25 72,10 50,20 Z" fill="#fff" stroke="#111" stroke-width="1.6"/>` +
  (label?`<text x="${x}" y="${y+5}" text-anchor="middle" font-size="${13*sc}">${label}</text>`:'');
const circ = (x,y,r,kind)=>{
  if (kind==='rec') return `<circle cx="${x}" cy="${y}" r="${r}" fill="#fff" stroke="#111" stroke-width="3.2"/>`;
  if (kind==='pos') return `<circle cx="${x}" cy="${y}" r="${r}" fill="#fff" stroke="#111" stroke-width="1.6"/>`;
  return `<circle cx="${x}" cy="${y}" r="${r}" fill="#fff" stroke="#111" stroke-width="1.6" stroke-dasharray="6 4"/>`;
};
const txt = (x,y,lines,fs,anchor='middle',color='#111')=>lines.map((l,i)=>`<text x="${x}" y="${y+(i-(lines.length-1)/2)*fs*1.15+fs*0.35}" text-anchor="${anchor}" font-size="${fs}" fill="${color}">${l}</text>`).join('');
// edges
let edges='', labels='';
for (const [a,b,lab,bold,bend,dx,dy,tt=0.5,both=0] of E) {
  const A=N[a], B=N[b];
  const vx=B.x-A.x, vy=B.y-A.y, L=Math.hypot(vx,vy), ux=vx/L, uy=vy/L, px=-uy, py=ux;
  const mx=(A.x+B.x)/2+px*bend, my=(A.y+B.y)/2+py*bend;
  const ra = A.kind==='cloud'?32:A.r+(both?4:2), rb=B.r+4;
  const sa=Math.atan2(my-A.y,mx-A.x), sb=Math.atan2(my-B.y,mx-B.x);
  const x1=A.x+ra*Math.cos(sa), y1=A.y+ra*Math.sin(sa), x2=B.x+rb*Math.cos(sb), y2=B.y+rb*Math.sin(sb);
  const cx=2*mx-(x1+x2)/2, cy=2*my-(y1+y2)/2;
  edges += `<path d="M${x1.toFixed(1)},${y1.toFixed(1)} Q${cx.toFixed(1)},${cy.toFixed(1)} ${x2.toFixed(1)},${y2.toFixed(1)}" fill="none" stroke="${bold?'#111':'#888'}" stroke-width="${bold?3:1.3}" marker-end="url(#${bold?'ab':'at'})" ${both?'marker-start="url(#at)"':''}/>`;
  const u=1-tt, lx=u*u*x1+2*u*tt*cx+tt*tt*x2+dx, ly=u*u*y1+2*u*tt*cy+tt*tt*y2+dy;
  const w=Math.max(...lab.map(l=>l.length))*6.6+8, h=lab.length*14.5+4;
  labels += `<rect x="${lx-w/2}" y="${ly-h/2}" width="${w}" height="${h}" fill="#fff" opacity="0.85"/>` + txt(lx,ly,lab,12.5,'middle',bold?'#111':'#333');
}
// pet self loop
{ const p=N.pet; edges += `<path d="M${p.x-30},${p.y-40} C${p.x-80},${p.y-130} ${p.x+80},${p.y-130} ${p.x+30},${p.y-41}" fill="none" stroke="#888" stroke-width="1.3" marker-end="url(#at)"/>`;
  labels += txt(p.x,p.y-118,['btn: печенька, встряска: погладить'],12.5,'middle','#333'); }
s += edges;
for (const k in N) { const n=N[k]; s += n.kind==='cloud' ? cloud(n.x,n.y,n.t[0],1.25) : circ(n.x,n.y,n.r,n.kind)+txt(n.x,n.y,n.t,n.kind==='rec'?16:14); }
s += labels;
// legend
let ly=40; const lx=40;
s += `<text x="${lx}" y="${ly}" font-size="15" font-weight="bold">Легенда:</text>`;
const leg=(shape,text)=>{ ly+=58; s+=shape(lx+28,ly)+`<text x="${lx+70}" y="${ly+5}" font-size="13.5">${text}</text>`; };
leg((x,y)=>cloud(x,y,'',0.45),'Не определено');
leg((x,y)=>circ(x,y,22,'rec'),'Основной экран');
leg((x,y)=>circ(x,y,22,'pos'),'Возможный экран');
leg((x,y)=>circ(x,y,22,'tr'),'Временный (закрывается сам)');
ly+=46; s+=`<path d="M${lx},${ly} L${lx+54},${ly}" stroke="#111" stroke-width="3" marker-end="url(#ab)"/><text x="${lx+70}" y="${ly+5}" font-size="13.5">Основной путь</text>`;
ly+=30; s+=`<path d="M${lx},${ly} L${lx+54},${ly}" stroke="#888" stroke-width="1.3" marker-end="url(#at)"/><text x="${lx+70}" y="${ly+5}" font-size="13.5">Возможный путь</text>`;
ly+=32; s+=`<text x="${lx}" y="${ly}" font-size="12.5">face = …  грань, смотрящая вверх (экран)</text>`;
ly+=20; s+=`<text x="${lx}" y="${ly}" font-size="12.5">btn  короткое нажатие IO38</text>`;
ly+=20; s+=`<text x="${lx}" y="${ly}" font-size="12.5">хук  событие Claude Code по Wi-Fi</text>`;
ly+=26; s+=txt(lx,ly+44,['Временные экраны появляются поверх','любого экрана и возвращают прежний;','для простоты стрелки идут от «Погоды».','','DND (8–20 ч, focus dnd timer): экраном вниз','фокус-таймер тикает молча.'],12.5,'start','#333');
s += '</svg>';
fs.writeFileSync(process.argv[2] || 'ui_state_diagram.svg', s);
