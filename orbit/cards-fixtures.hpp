#pragma once

// Offline test workload only. Each fixture runs in its own document. The
// marker is part of the DOM so a successful transport write alone cannot
// pass the interaction test.
#include <string>

namespace card_test {
struct Fixture {
    const char* theme;
    const char* title;
    const char* script;
};

constexpr Fixture fixtures[] = {
    {"background:#182446;color:white;--accent:#d4ff72;--ink:#15233e", "01 / WORLD TIME", R"JS(
function render() {
  let i=n%3, d=new Date(Date.now()+[9,0,8][i]*36e5), m=d.getUTCMinutes(), h=d.getUTCHours();
  let hand=(a,r,c)=>'<path transform="rotate('+a+' 80 80)" d="M80 80v-'+r+'" stroke="'+c+'" stroke-width="6" stroke-linecap="round"/>';
  out.innerHTML='<h1>'+['Tokyo','UTC','Shanghai'][i]+'</h1>'+
    '<svg style="height:40vh" viewBox="0 0 160 160"><circle cx="80" cy="80" r="74" fill="#25355f" stroke="#b0bde3" stroke-width="5" stroke-dasharray="2 17.37"/>'+
    hand(h*30+m/2,38,'white')+hand(m*6,56,'#d4ff72')+'</svg><b>'+d.toISOString().slice(11,19)+'</b>';
}
// Keep the hit target intact if a timer fires between pointerdown and up.
btn.textContent='Change city';
setInterval(render,1000);
marker.onclick=()=>{
  const report=window.webkit.messageHandlers.stall;
  report.postMessage(0);
  const start=performance.now();
  while(performance.now()-start<12000) {}
  report.postMessage(Math.floor(performance.now()-start));
};
)JS"},
    {"background:#fff9eb;color:#452d1b;--accent:#b44817;--ink:white", "02 / KITCHEN", R"JS(
function render() {
  let k=n%5;
  out.innerHTML='<h1 style="font-family:serif">Pasta al limone</h1><small>Shopping list · '+k+' of 4 packed</small>'+
    '<section style="text-align:left;margin-top:3vh">'+['Spaghetti','2 fresh lemons','Parmesan','Olive oil'].map((v,i)=>
      '<div style="padding:2.5vh 0;border-top:1px solid #e5d7ba;'+(i<k?'color:#9c7858;text-decoration:line-through':'')+'">'+
      (i<k?'[x]':'[ ]')+'&nbsp;&nbsp; '+v+'</div>').join('')+'</section>';
  btn.textContent=k===4?'Reset list':'Pack next item';
}
)JS"},
    {"background:#e6f7f3;color:#11463a;--accent:#115e4a;--ink:white", "03 / WEEKLY REPORT", R"JS(
function render() {
  let a=n%2?[78,59,38,88,48,70,90]:[45,65,55,84,95,28,63];
  out.innerHTML='<h1>'+(n%2?'Last week':'This week')+'</h1><div><b>'+a.reduce((s,x)=>s+x)+'</b> min studied</div>'+
    '<section style="display:flex;align-items:flex-end;height:37vh">'+a.map((x,i)=>
      '<div style="flex:1"><div style="margin:auto;width:66%;height:'+x*.29+'vh;border-radius:6px;background:'+
      (x===Math.max(...a)?'#083e37':'#51be9b')+'"></div><small>'+'MTWTFSS'[i]+'</small></div>').join('')+'</section>';
  btn.textContent=n%2?'This week':'Last week';
}
)JS"},
    {"background:linear-gradient(#87cbff,#f8f5e0);color:#102e56;--accent:white;--ink:#163c6a", "04 / WEATHER DEMO", R"JS(
function render() {
  out.innerHTML='<h1>Santa Monica</h1><b style="font-size:14vmin">'+(n%2?'75 °F':'24 °C')+'</b>'+
    '<div>Clear skies · NW 8 km/h</div>'+
    '<svg style="height:30vh;background:radial-gradient(circle at 70% 40%,#ffe187 9vh,transparent 9.4vh)" viewBox="0 0 304 160" preserveAspectRatio="none">'+
    '<path d="M0 116 Q100 24 216 115 T360 90 V160 H0" fill="#588eb5"/><path d="M0 128 Q150 164 304 70 V160 H0" fill="#336391"/></svg>';
  btn.textContent=n%2?'Show Celsius':'Show Fahrenheit';
}
)JS"},
    {"background:#281839;color:#fcf1ff;--accent:#e3b7ff;--ink:#281839", "05 / STOPWATCH", R"JS(
let start=0, elapsed=0, was=false;
function render() {
  let running=!!(n%2), now=performance.now();
  if(running&&!was)start=now;
  if(!running&&was)elapsed+=now-start;
  was=running;
  let t=elapsed+(running?now-start:0);
  out.innerHTML='<section style="margin:auto;display:grid;align-content:center;aspect-ratio:1;width:min(75vw,55vh);border:8px solid '+
    (running?'#e3b7ff':'#654381')+';border-radius:50%"><b>'+new Date(t).toISOString().slice(14,19)+'</b>'+
    (running?'RUNNING':'PAUSED')+'</section>';
  const label=running?'Pause':'Start timer';
  if(btn.textContent!==label)btn.textContent=label;
}
setInterval(()=>{if(was)render()},1000);
)JS"},
    {"background:white;color:#182338;--accent:#192335;--ink:white", "06 / COLOR STUDIO", R"JS(
function render() {
  let a=[['Sunset','#ad2653','#e04f5f','#ffa478','#ffdc8e'],['Lagoon','#06465c','#067a8c','#4abcbb','#afdcd6'],
    ['Forest','#1e382b','#33614f','#429261','#9ae0aa']][n%3];
  out.innerHTML='<h1>'+a[0]+'</h1><section style="border-radius:16px;overflow:hidden">'+a.slice(1).map((v,i)=>
    '<div style="background:'+v+';color:'+(i<2?'white':'#181721')+';padding:3vh 0;font-family:monospace">'+v.toUpperCase()+'</div>').join('')+'</section>';
  btn.textContent='Next palette';
}
)JS"},
    {"background:#fff0f3;color:#6a203d;--accent:#bf2b56;--ink:white", "07 / CALENDAR", R"JS(
function render() {
  let d=new Date(), today=d.getDate();
  d.setDate(1);d.setMonth(d.getMonth()+n);
  let m=d.getMonth(), y=d.getFullYear(), l=new Date(y,m+1,0).getDate();
  let cells='SMTWTFS'.split('').concat(Array(d.getDay()).fill(''),Array.from({length:l},(_,i)=>i+1));
  out.innerHTML='<h1>'+'Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec'.split(' ')[m]+' '+y+'</h1>'+
    '<section style="display:grid;grid-template-columns:repeat(7,1fr);line-height:7vh">'+cells.map((v,i)=>
    '<div style="'+(i<7?'font-weight:bold;color:#bf2b56':!n&&v===today?'background:#bf2b56;color:white;border-radius:20px':'')+'">'+v+'</div>').join('')+'</section>';
  btn.textContent='Next month';
}
)JS"},
    {"background:#163d35;color:#e2ffef;--accent:#ade4af;--ink:#153d36", "08 / DAILY HABIT", R"JS(
function render() {
  let k=n%9;
  out.innerHTML='<h1>Hydration</h1><div><b>'+k*250+'</b> ml of 2,000 ml</div>'+
    '<section style="display:grid;grid-template-columns:repeat(4,1fr);gap:3vh;margin-top:3vh">'+Array.from({length:8},(_,i)=>
    '<div style="height:15vh;border:2px solid #72ab98;border-radius:5px 5px 12px 12px;background:'+(i<k?'#7fdbff':'#29554a')+'"></div>').join('')+'</section>';
  btn.textContent=k===8?'Start new day':'Add 250 ml';
}
)JS"},
    {"background:#ffefbf;color:#542501;--accent:#4e290c;--ink:#fff8db", "09 / FLASHCARDS", R"JS(
function render() {
  let a=[['Lumière','Light'],['Voyage','Journey'],['Jardin','Garden']][Math.floor(n/2)%3], i=n%2;
  out.innerHTML='<section style="padding:9vh 0;background:#fffcf3;border-radius:16px;box-shadow:0 6px #e8b74f"><small>'+
    (i?'ENGLISH':'FRENCH')+'</small><div style="margin:6vh 0;font:italic 13vmin serif">'+a[i]+'</div>'+(Math.floor(n/2)%3+1)+' / 3</section>';
  btn.textContent=i?'Next word':'Reveal meaning';
}
)JS"},
    {"background:#151922;color:#f3f5ff;--accent:#8da9ff;--ink:#151922", "10 / SIGNAL LAB", R"JS(
function render() {
  let v=Array.from({length:30},(_,i)=>Math.round(75+37*Math.sin(n+i*.42)+15*Math.cos(i*1.4)+i*.5));
  out.innerHTML='<h1>Wave sample '+(n+1)+'</h1><div><b>'+v[29]+'</b> mV</div>'+
    '<svg style="height:33vh" viewBox="0 0 264 157" preserveAspectRatio="none"><path d="M0 38H264 M0 78H264 M0 118H264" stroke="#334254"/>'+
    '<polyline fill="none" stroke="#99b4ff" stroke-width="3" points="'+v.map((x,i)=>i*9+','+(154-x)).join(' ')+'"/></svg>';
  btn.textContent='Shift phase';
}
)JS"}
};

inline std::string document(const Fixture& f) {
    return std::string(R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; form-action 'none'; base-uri 'none'">
<style>
*{box-sizing:border-box}
body{margin:0;height:100vh;padding:0 6vw;overflow:hidden;font:clamp(12px,5vmin,26px)/1.3 sans-serif;font-variant-numeric:tabular-nums}
header{height:12vh;display:flex;justify-content:center;align-items:center;font:bold clamp(10px,3.7vmin,18px) sans-serif;letter-spacing:1.5px}
h1{margin:0 0 2vh;font-size:8vmin;line-height:1.15;letter-spacing:-.3px}
b{font-size:10vmin}
main{height:calc(88vh - 58px);display:flex;justify-content:center;flex-direction:column;text-align:center}
svg{width:100%}
button{position:fixed;bottom:8px;left:6vw;width:88vw;height:38px;border:0;border-radius:11px;background:var(--accent);color:var(--ink);font:bold 14px sans-serif;cursor:pointer}
button:active{opacity:.8}
#mark{position:fixed;left:2px;top:2px;width:14px;height:14px;border-radius:50%;background:#f00}
</style></head><body style=")HTML") + f.theme + R"HTML(">
<div id="mark"></div><header>)HTML" + f.title + R"HTML(</header>
<main id="body"></main><button id="action"></button>
<script>
const out=document.getElementById('body'),btn=document.getElementById('action'),marker=document.getElementById('mark');
let n=0;
)HTML" + f.script + R"HTML(
render();
btn.addEventListener('click',()=>{n++;render();marker.style.background=n%2?'#0f0':'#f00'});
</script></body></html>)HTML";
}
} // namespace card_test
