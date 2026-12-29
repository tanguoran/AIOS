#pragma once
// Model strings enter only as typed WebKit arguments. Both formats share
// one trusted runtime, activation channel and compositor paint stamp.
#include "widget-markup.hpp"
#include "widget-drawing.hpp"
namespace orbit::widget {
inline std::string page(const std::string& nonce){
    const std::string source=R"WEB(<!doctype html>
<html><head><meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none';connect-src 'none';img-src 'none';media-src 'none';object-src 'none';frame-src 'none';form-action 'none';base-uri 'none';style-src 'unsafe-inline';script-src 'nonce-)WEB"+nonce+R"WEB('">
<style>
*{box-sizing:border-box;min-width:0}
:root{--aios-bg:#fff;--aios-fg:#182439;--aios-muted:#53657e;--aios-panel:#f4f7fc;--aios-accent:#285bcd;--aios-line:#dde5ef}
:root[data-dark]{--aios-bg:#202d40;--aios-fg:#edf2fc;--aios-muted:#b0c1d9;--aios-panel:#172436;--aios-accent:#91b6ff;--aios-line:#394e69;color-scheme:dark}
html,body{margin:0;height:100%;background:var(--aios-bg);font:16px/1.5 sans-serif;color:var(--aios-fg);overflow:hidden}
:root[data-dark] #commit{background:var(--aios-panel);border-color:var(--aios-line)}
:root[data-dark] .badge{background:#2b4269;color:#b8d2ff}
:root[data-dark] .input{background:var(--aios-panel);border-color:var(--aios-line);color:var(--aios-fg)}
:root[data-dark] .meter{background:#374964}
:root[data-dark] .check input:not(:checked){background:var(--aios-panel)}
body{display:flex;flex-direction:column}
#viewport{height:100%;min-height:0;overflow:auto;overscroll-behavior:contain;scrollbar-width:thin}
#commit{flex:none;background:#f7f9fd;border-top:1px solid #dee5ef;padding:5px 10px;text-align:right}
#commit button{background:#2456cf;color:white;padding:5px 14px;font-size:14px}
main{min-height:100%;padding:16px;gap:11px;--accent:#315bf5}
main,.column,.row{display:flex;flex-direction:column;gap:10px}
main>*,.column>*{flex:none;overflow-wrap:anywhere;max-width:100%}
.row{flex-direction:row;flex-wrap:wrap;align-items:center}
.row>*{flex:1 1 64px;max-width:100%;overflow-wrap:anywhere}
.heading{font-size:1.30em;font-weight:700;line-height:1.28;letter-spacing:-.02em}
.badge{align-self:flex-start;font-weight:600;font-size:.8em;padding:3px 10px;background:#ecf2ff;color:#2147aa;border-radius:20px}
.divider{height:1px;background:currentColor;opacity:.18}
.check{display:flex;align-items:flex-start;gap:10px;cursor:pointer;min-height:28px;padding:3px 0}
.check input{appearance:none;flex:none;width:19px;height:19px;margin:2px 0;border:1.5px solid #9eabc0;border-radius:6px;background:white}
.check input:checked{background:var(--accent);border-color:var(--accent)}
.check input:checked::after{content:"";display:block;height:9px;width:5px;transform:translate(5px,1px) rotate(45deg);border:solid white;border-width:0 2px 2px 0}
.check:has(:checked) span{opacity:.56;text-decoration:line-through}
.clock,.countdown,.counter{font-variant-numeric:tabular-nums;letter-spacing:-.035em;font-size:2em;line-height:1.18;font-weight:700}
button,input{font:inherit}button{border:0;background:var(--accent);color:white;font-weight:600;cursor:pointer;border-radius:10px;padding:7px 10px}
button:active{opacity:.7}button:disabled{opacity:.65}
.input{width:100%;border:1px solid #bbc6d6;padding:7px 11px;border-radius:8px;background:#fff;color:#142035}
.meter{height:10px;border-radius:8px;background:#dfe7f1;overflow:hidden}
.meter span{display:block;height:100%;background:var(--accent);border-radius:inherit}
@media(max-height:205px){
  main{padding:10px;gap:6px;justify-content:safe center}
  .row{gap:6px}
  button{padding:6px 8px;font-size:14px}
}
@media(max-width:190px){
  main{padding:8px;gap:6px;font-size:14px}
  .clock,.countdown{font-size:min(2em,16vw)}
}
@media(max-height:98px){
  main{padding:5px;gap:4px;line-height:1.25}
  .row{gap:4px}
  .counter{font-size:20px;text-align:center}
  button{padding:5px 6px;min-height:24px}
}
#seal{position:fixed;pointer-events:none;top:0;left:0;width:1px;height:1px;z-index:1}
</style></head><body><div id="viewport"><main></main></div><div id="seal"></div>
<script nonce=")WEB"+nonce+R"WEB(">
'use strict';
const WidgetSDK=(()=>{
  const viewport=document.querySelector('#viewport'), root=viewport.firstChild, seal=document.querySelector('#seal');
  const elements=new Map();
  let version=0, utc=0, save=null, previous='', queued=false, ports=false;
  let state={}, sequence=0, world={}, device={};
  const editing=new Map();
  let preferredY=0, undo=null;
  function notify(event,detail={}){
    window.webkit.messageHandlers.widget.postMessage(JSON.stringify({version,event,...detail}));
  }
  // Acknowledge the real WebKit event after its default action (including
  // input/change/click) has run. This is ordered behind command messages
  // on the same channel. No character, keycode or editor value is echoed.
  function acknowledge(ev){
    if(!ev.isTrusted||!ports||!version)return;
    const stamp=version,device=ev.type==='mouseup'?'mouse':'keyboard';
    setTimeout(()=>{
      if(stamp===version&&ports)notify('input_done',{device});
    },0);
  }
  window.addEventListener('keydown',ev=>{
    // Local ordering only. A following InsertText or Copy must not jump
    // ahead of the physical key. input_done still follows the default action.
    if(ev.isTrusted)window.webkit.messageHandlers.widget.postMessage('key-ready');
    acknowledge(ev);
  },true);
  window.addEventListener('keyup',ev=>{if(ev.key===' ')acknowledge(ev)},true);
  window.addEventListener('mouseup',acknowledge,true);
  // Internal ordering only. The producer consumes this locally, with no
  // rights to commit an edit. Pointer events also cover disabled controls.
  window.addEventListener('pointerup',ev=>{
    if(ev.isTrusted)setTimeout(()=>window.webkit.messageHandlers.widget.postMessage('pointer-ready'),0);
  },true);
)WEB"+markupRuntime+drawingRuntime+R"WEB(
  function observe(){
    queued=false;
    if(!version||loadingDrawings())return;
    const checked=[];
    let rect=[];
    for(const [id,e] of elements){
      if(e.kind==='check'&&(markup?e:e.firstChild).checked)checked.push(id);
    }
    if(save){
      const b=save.getBoundingClientRect();
      rect=[b.x,b.y,b.right,b.bottom].map(Math.round);
    }
    const data={checked,rect,scroll:Math.round(viewport.scrollTop),overflow:viewport.scrollHeight>viewport.clientHeight+1};
    const wire=JSON.stringify(data);
    if(wire!==previous){previous=wire;notify('layout',data)}
  }
  function schedule(){if(!queued){queued=true;requestAnimationFrame(observe)}}
  // A taller viewport can temporarily clamp scrollTop to zero. Remember
  // the user's position until the old height returns or they scroll again.
  viewport.addEventListener('scroll',()=>{
    const end=viewport.scrollHeight-viewport.clientHeight;
    if(viewport.scrollTop<end-1||preferredY<=end+1)preferredY=viewport.scrollTop;
    schedule();
  });
  function resize(){viewport.scrollTop=preferredY;schedule()}
  const sizes=new ResizeObserver(resize);
  sizes.observe(root);sizes.observe(viewport);
  const pad=n=>String(n).padStart(2,'0');
  function duration(n,hours){
    return (hours||n>=3600?pad(Math.floor(n/3600))+':':'')+pad(Math.floor(n/60)%60)+':'+pad(n%60);
  }
  function stored(values,id){return values&&Object.hasOwn(values,id)?values[id]:undefined}
  function timerState(e){return e?stored(state.timers,e.spec.id):undefined}
  function remaining(e){return timerState(e)?.remaining??0}
  function command(ev,action,id,value){
    if(!ev.isTrusted||!ports||!version)return;
    const serial=++sequence;
    if(action==='memo.set'||action==='check.rename'||recordEditors.has(ev.target.spec?.read))editing.set(id,serial);
    notify('command',{action,id,serial,value});
    return serial;
  }
  function project(next,serial=0,ok=true){
    state=ports&&next?next:{};
    for(const [id,e] of elements){
      if(e.kind==='check'){
        const box=markup?e:e.firstChild;
        box.disabled=!ports;
        box.checked=!!stored(state.checks,id);
        const label=stored(state.labels,id);
        if(!markup)e.lastChild.textContent=label??'';
        else if(e.spec.caption)e.spec.caption.data=label===undefined?e.spec.original:' '+label;
      }else if(e.kind==='checkText'){
        e.textContent=stored(state.labels,e.spec.target)??'';
      }else if(e.kind==='recordEditor'||e.kind==='recordToggle'){
        const n=e.spec;
        e.disabled=!ports;
        if(!ports||!serial||(editing.get(n.target)||0)<=serial){
          const value=stored(state[n.group],n.target)?.[n.key];
          if(e.kind==='recordToggle')e.checked=!!value;
          else if(e.value!==(value??''))e.value=value??'';
          editing.delete(n.target);
        }
      }else if(e.kind==='memo'||e.kind==='checkEditor'){
        const field=e.kind==='memo'?id:e.spec.target;
        e.disabled=!ports;
        if(!ports||!serial||(editing.get(field)||0)<=serial){
          const text=stored(e.kind==='memo'?state.memos:state.labels,field)??'';
          if(e.value!==text)e.value=text;
          editing.delete(field);
        }
      }else if(e.kind==='drawing')projectDrawing(e,stored(state.drawings,e.spec.target)?.surface,serial,ok);
      else if(e.kind==='button')e.disabled=!ports;
    }
    refresh();
  }
  function refresh(){
    for(const e of elements.values()){
      let label;
      const n=e.spec;
      if(e.kind==='record'){
        const value=stored(state[n.group],n.target)?.[n.key];
        label=value==null?'':n.labels&&typeof value==='boolean'?n.labels[Number(value)]:
          n.key==='elapsed_ms'?duration(Math.floor(value/1000),true):
          (n.key==='laps_ms'||n.key==='lap_durations_ms')?value.map((ms,i)=>
            (i+1)+'  '+duration(Math.floor(ms/1000),true)+'.'+String(ms%1000).padStart(3,'0')).join('\n'):
          n.format==='date'?String(value).slice(0,10):
          n.format==='hm'?String(value).slice(11,16):
          n.format?stored(enumLabels[n.format],value)??'':
          n.key==='start'||n.key==='end'||n.key==='at'?String(value).replace('T',' '):String(value);
      }
      else if(e.kind==='device')label=ports?String(device[n.read.slice(7)]??'–'):'–';
      else if(!ports&&(e.kind==='clock'||e.kind==='date'||e.kind==='countdown'))label='–:–';
      else if(n.zone){
        const date=stored(world,n.zone);
        label=date?(e.kind==='date'?date.slice(0,10):date.slice(11)):'–';
      }
      else if(e.kind==='clock')label=duration((utc+(n.offset??540)*60+86400)%86400,true);
      else if(e.kind==='countdown')label=timerState(e)?duration(remaining(e),false):'–:–';
      else if(e.kind==='counter')label=ports?String(stored(state.counters,n.id)??'–'):'–';
      else if(e.kind==='button'&&!n.text&&!n.bind?.startsWith('drawing.')){
        if(n.bind==='progress.save')continue;
        const t=elements.get(n.target);
        label=n.press??({'timer.toggle':timerState(t)?.state==='running'?'Pause':'Start',
                'stopwatch.start':'Start','stopwatch.pause':'Pause','stopwatch.reset':'Reset','stopwatch.lap':'Lap',
                'timer.reset':'Reset','counter.increment':'+','counter.decrement':'−','counter.reset':'Reset'})[n.bind];
      }
      if(label!==undefined&&e.textContent!==label)e.textContent=label;
    }
    if(markup){refreshDerived();refreshDrawingButtons()}
  }
  function activate(e,ev){
    if(!ev.isTrusted||!version)return;
    const {bind,target}=e.spec;
    if(bind.startsWith('drawing.'))return drawingButton(e,ev);
    if(bind==='progress.save'){
      if(e!==save||e.disabled)return;
      observe();
      notify('save',{x:Math.round(ev.clientX),y:Math.round(ev.clientY),keyboard:ev.detail===0});
      return;
    }
    command(ev,bind,target,e.spec.press);
  }
  function decorate(e,style={}){
    const s=e.style;s.cssText='';
    for(const [k,v] of Object.entries(style)){
      if(k==='accent')s.setProperty('--accent',v);
      if(k==='border')s.border='1px solid '+v;
      if(k==='background'||k==='color')s[k]=v;
      if(k==='weight')s.fontWeight=String(v);
      if(k==='align')s.textAlign=v;
      if(['gap','padding','fontSize','radius'].includes(k))s[k==='radius'?'borderRadius':k]=v+'px';
    }
  }
  function create(n,checked){
    const e=document.createElement(({check:'label',input:'input',button:'button'})[n.kind]||'div');
    e.className=e.kind=n.kind;
    if(n.kind==='check'){
      const box=document.createElement('input');
      box.type='checkbox';box.checked=checked.has(n.id);
      box.addEventListener('change',ev=>command(ev,'check.set',n.id,box.checked));
      e.append(box,document.createElement('span'));
    }
    if(n.kind==='meter')e.append(document.createElement('span'));
    if(n.kind==='input'){e.maxLength=1024;e.autocomplete='off';e.spellcheck=false}
    if(n.kind==='button')e.addEventListener('click',ev=>activate(e,ev));
    return e;
  }
  function update(e,n){
    const old=e.spec;
    decorate(e,n.style);
    if(['heading','text','badge'].includes(n.kind))e.textContent=n.text;
    if(n.kind==='input')e.placeholder=n.text||'';
    if(n.kind==='meter')e.firstChild.style.width=n.value+'%';
    if(n.kind==='button'){
      if(n.bind==='progress.save'){
        // A write always has the system label. Model styles cannot hide it.
        save=e;e.disabled=!ports;e.style.cssText='background:#2456cf;color:#fff';
        e.textContent=ports?'自动保存已开启':'保存已停用';
      }else{e.disabled=!ports&&n.bind.startsWith('timer.');e.textContent=n.text||''}
    }
    e.spec=n;
  }
  function applyElements(data){
    const {document:doc,version:next}=data;
    const checked=new Set(data.checked);
    // Rollback state lives only in the current WebView. Even the compositor
    // never receives an input value or access to a JavaScript object.
    const restore=undo&&data.rollback===undo.stamp?undo:null;
    undo=null;
    if(data.trial){
      const state=new Map();
      for(const [id,e] of elements){
        if(e.kind==='input')state.set(id,{value:e.value});
      }
      undo={stamp:next,state,y:preferredY};
    }else if(restore){
      root.replaceChildren();elements.clear();preferredY=restore.y;
    }
    const wanted=new Set(doc.elements.map(n=>n.id));
    for(const [id,e] of elements)if(!wanted.has(id)){e.remove();elements.delete(id)}
    save=null;
    decorate(root,doc.style);
    // Existing nodes stay attached. Updating a sibling must not recreate
    // an editor, reset a countdown, or toggle a checkbox.
    for(const n of doc.elements){
      let e=elements.get(n.id);
      if(!e){
        e=create(n,checked);elements.set(n.id,e);
        (n.parent?elements.get(n.parent):root).append(e);
      }
      update(e,n);
      const prior=restore?.state.get(n.id);
      if(prior&&e.kind==='input')Object.assign(e,prior);
    }
  }
  // User-authored colors are not inverted. HTML opts in via any declared
  // system token. Simple legacy cards follow the shell unless styled.
  let followsTheme=false;
  function theme(dark){
    document.documentElement.toggleAttribute('data-dark',!!dark&&followsTheme);
  }
  function apply(data){
    const next=data.version, doc=data.document;
    const colors=s=>!!(s?.background||s?.color);
    followsTheme=typeof doc.html==='string'?
      /var\(\s*--aios-(?:bg|fg|muted|panel|accent|line)\b/.test(doc.html+' '+(doc.css||'')):
      !colors(doc.style)&&!doc.elements.some(n=>colors(n.style));
    theme(data.dark);
    if(typeof data.document.html==='string')applyMarkup(data);
    else applyElements(data);
    if(save&&ports&&data.saved)save.textContent='进度已保存';
    version=next;previous='';
    editing.clear();
    project(data.state);
    if(Number.isInteger(data.scroll)&&data.scroll>=0&&data.scroll<=1000000)preferredY=data.scroll;
    viewport.scrollTop=preferredY;
    if(markup){
      if(data.validateView&&!markupVisible())invalid('invalid_empty_view');
      if(data.measureGraphics)measureGraphics();
      notify('bindings',markup.bindings);
    }
    stampFrame();
  }
  function stampFrame(){
    if(loadingDrawings())return;
    // A compositor frame must contain this exact paint stamp. The WPE
    // producer strips its two pixels before exporting the ARGB snapshot.
    seal.style.backgroundColor='rgb('+(version>>16&255)+','+(version>>8&255)+','+(version&255)+')';
    seal.style.boxShadow='1px 0 0 rgb(18,233,162)';
    observe();
  }
  function deliver(data){
    try{
      if(data.type==='document'){
        ports=data.ports;utc=data.utc??utc;world={};device={};apply(data);
      }else if(data.version===version){
        if(data.type==='bound'){
          // Only the host can issue this second, post-commit version. The
          // editor tree and transient input survive the state projection.
          version=data.next;previous='';
          if(data.zones)world=data.zones;
          if(data.device)device=data.device;
          project(data.state);
          if(save&&ports)save.textContent='进度已保存';
          stampFrame();
          return;
        }
        if(data.type==='drawing.page'){drawingPage(data);return}
        if(data.type==='theme'){theme(data.dark);return}
        if(data.type==='commit')undo=null;
        if(data.type==='time'){
          utc=data.utc;
          if(data.timers)state.timers=data.timers;
          if(data.zones)world=data.zones;
          if(data.device)device=data.device;
          if(data.stopwatches)state.stopwatches=data.stopwatches;
          if(data.overdue)for(const [id,overdue] of Object.entries(data.overdue)){
            const item=stored(state.reminders,id);if(item)item.overdue=overdue;
          }
          refresh();
        }
        if(data.type==='state'){
          project(data.state,data.serial,data.ok);
          if(save&&ports)save.textContent=data.ok?'进度已保存':'未能保存';
          observe();
        }
        if(data.type==='saved'&&save)save.textContent=data.ok?'进度已保存':'未能保存';
      }
    }catch(error){
      if(error instanceof InvalidMarkup&&data.type==='document'){
        notify('rejected',{version:data.version,code:error.message,size:error.size,
                           element_index:error.elementIndex,attribute_index:error.attributeIndex});
      }else notify('error',{version:data.version});
    }
  }
  function edited(){
    if(version&&ports)notify('input_done',{device:'keyboard'});
  }
  return Object.freeze({deliver,edited});
})();
</script></body></html>)WEB";
    return source;
}
} // namespace orbit::widget
