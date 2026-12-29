#pragma once
// Trusted offline WidgetSDK editor. The authored fragment contributes
// appearance and bound controls only. Pointer samples never enter the DOM,
// the source inspected by an agent, or a serialized desktop snapshot.
namespace orbit::widget {
inline constexpr char drawingRuntime[]=R"INK(
  function sheet(id){
    for(const e of elements.values())if(e.pad&&e.spec.target===id)return e.pad;
  }
  function loadingDrawings(){
    for(const e of elements.values())if(e.pad?.waiting)return true;
    return false;
  }
  function drawingBounds(el){
    const r=el.getBoundingClientRect(),s=getComputedStyle(el);
    const sx=r.width/(el.offsetWidth||1),sy=r.height/(el.offsetHeight||1);
    const px=k=>parseFloat(s[k])||0;
    const l=px('paddingLeft'),t=px('paddingTop');
    return {x:r.left+(el.clientLeft+l)*sx,y:r.top+(el.clientTop+t)*sy,
            w:Math.max(0,(el.clientWidth-l-px('paddingRight'))*sx),
            h:Math.max(0,(el.clientHeight-t-px('paddingBottom'))*sy)};
  }
  // One scale for both axes keeps circles round. The page grows when
  // drawing into newly exposed space. Shrinking a card never crops it.
  function drawingUnits(p,b){
    const last=p.pending.at(-1)?.stroke??p.steps.at(-1);
    return last?Math.max(last.w/b.w,last.h/b.h):Math.min(16,262144/Math.max(b.w,b.h));
  }
  function brush(p,s,start=0){
    const ctx=p.ctx,xy=s.xy;
    ctx.globalCompositeOperation=s.tool==='eraser'?'destination-out':'source-over';
    ctx.lineWidth=s.width;
    ctx.lineJoin=ctx.lineCap='round';
    ctx.fillStyle=ctx.strokeStyle=s.color;
    ctx.beginPath();
    if(xy.length===2){
      ctx.arc(xy[0],xy[1],s.width/2,0,2*Math.PI);
      ctx.fill();
    }else{
      ctx.moveTo(xy[start],xy[start+1]);
      for(let i=start+2;i<xy.length;i+=2)ctx.lineTo(xy[i],xy[i+1]);
      ctx.stroke();
    }
  }
  // Remember extents of immutable paths locally, never in the wire format.
  // A live preview is a series of short, round segments. Repaint its area
  // as a single path on release, matching a later undo or cold restore
  // without repeatedly copying between two large WebKit canvas buffers.
  const inkBounds=new WeakMap();
  function extent(s){
    let box=inkBounds.get(s);
    if(box)return box;
    let x=Infinity,y=Infinity,r=0,b=0;
    for(let i=0;i<s.xy.length;i+=2){
      x=Math.min(x,s.xy[i]);r=Math.max(r,s.xy[i]);
      y=Math.min(y,s.xy[i+1]);b=Math.max(b,s.xy[i+1]);
    }
    const h=s.width/2;
    box={x:x-h,y:y-h,r:r+h,b:b+h};
    inkBounds.set(s,box);
    return box;
  }
  function finishPath(p,s){
    const {ctx,sx,sy}=p,a=extent(s);
    const x=Math.floor(a.x*sx)-2,y=Math.floor(a.y*sy)-2;
    const w=Math.ceil(a.r*sx)-x+2,h=Math.ceil(a.b*sy)-y+2;
    function redraw(step){
      const z=extent(step);
      if(z.x*sx<=x+w&&z.r*sx>=x&&z.y*sy<=y+h&&z.b*sy>=y)brush(p,step);
    }
    ctx.save();
    ctx.resetTransform();
    ctx.beginPath();ctx.rect(x,y,w,h);ctx.clip();ctx.clearRect(x,y,w,h);
    ctx.setTransform(sx,0,0,sy,0,0);
    for(const step of p.steps)redraw(step);
    for(const entry of p.pending)redraw(entry.stroke);
    ctx.restore();
  }
  function drawingTransform(p,b,units){
    p.sx=p.el.width/b.w/units;p.sy=p.el.height/b.h/units;
    p.ctx.setTransform(p.sx,0,0,p.sy,0,0);
  }
  function paintDrawing(p){
    const b=drawingBounds(p.el);
    if(!b.w||!b.h)return;
    const ratio=Math.min(devicePixelRatio||1,4096/Math.max(b.w,b.h),Math.sqrt(4194304/(b.w*b.h)));
    const w=Math.max(1,Math.round(b.w*ratio)),h=Math.max(1,Math.round(b.h*ratio));
    if(p.el.width!==w)p.el.width=w;
    if(p.el.height!==h)p.el.height=h;
    p.ctx.resetTransform();
    p.ctx.clearRect(0,0,w,h);
    const units=p.live?.units??drawingUnits(p,b);
    drawingTransform(p,b,units);
    for(const s of p.steps)brush(p,s);
    for(const entry of p.pending)brush(p,entry.stroke);
    if(p.live)brush(p,p.live.stroke);
  }
  function drawingSample(p,ev){
    const live=p.live;
    if(live.ended)return;
    const {stroke:s,b,units}=live,xy=s.xy;
    const x=ev.clientX-b.x,y=ev.clientY-b.y;
    const px=Math.max(0,Math.min(262144,Math.round(Math.min(b.w,x)*units)));
    const py=Math.max(0,Math.min(262144,Math.round(Math.min(b.h,y)*units)));
    // Stop at the boundary instead of connecting unrelated points across
    // the paper if a captured pointer leaves and returns.
    live.ended=x<0||y<0||x>b.w||y>b.h;
    if(xy.at(-2)===px&&xy.at(-1)===py)return;
    if(xy.length===4096){
      // Preserve both ends and bound one uninterrupted gesture to one IPC
      // record. Only very long gestures need this decimation.
      for(let i=2;i<2048;i+=2){xy[i]=xy[i*2];xy[i+1]=xy[i*2+1]}
      xy[2048]=xy[4094];xy[2049]=xy[4095];xy.length=2050;
      live.simplified=true;
    }
    xy.push(px,py);
    s.w=Math.max(s.w,px);s.h=Math.max(s.h,py);
    brush(p,s,Math.max(0,xy.length-4));
  }
  function installDrawing(el){
    // Ask WPE for a CPU-backed canvas. On ARM under software emulation
    // the accelerated path can stall through an entire first gesture.
    const p=el.pad={el,ctx:el.getContext('2d',{willReadFrequently:true}),
      id:el.spec.target,tool:'pen',color:'#2155d9',
      pen:4,eraser:24,meta:null,steps:[],pending:[],live:null,waiting:false};
    if(!p.ctx)invalid('invalid_drawing_binding');
    p.observer=new ResizeObserver(()=>paintDrawing(p));
    p.observer.observe(el);
    el.tabIndex=0;
    el.addEventListener('pointerdown',ev=>{
      if(!ev.isTrusted||ev.button!==0||!ports||!version||!p.meta||p.live||p.waiting||p.failed)return;
      const b=drawingBounds(el);
      if(!b.w||!b.h||ev.clientX<b.x||ev.clientY<b.y||ev.clientX>b.x+b.w||ev.clientY>b.y+b.h)return;
      el.focus({preventScroll:true});
      el.setPointerCapture(ev.pointerId);
      const units=drawingUnits(p,b),last=p.pending.at(-1)?.stroke??p.steps.at(-1);
      const w=last?.w??Math.max(1,Math.floor(b.w*units)),h=last?.h??Math.max(1,Math.floor(b.h*units));
      const width=Math.min(65536,Math.max(1,Math.round(units*p[p.tool])));
      p.live={pointer:ev.pointerId,units,b,stroke:{tool:p.tool,color:p.color,width,w,h,xy:[]}};
      notify('drawing.begin',{id:p.id});
      drawingTransform(p,b,units);
      drawingSample(p,ev);
    });
    el.addEventListener('pointermove',ev=>{
      if(ev.isTrusted&&p.live?.pointer===ev.pointerId)drawingSample(p,ev);
    });
    el.addEventListener('pointerup',ev=>{
      if(!ev.isTrusted||p.live?.pointer!==ev.pointerId)return;
      // A focus loss/Escape in the WPE host synthesizes (-1,-1) up.
      // Never turn that cancellation into a diagonal or a saved action.
      if(ev.clientX<0&&ev.clientY<0){cancel();return}
      drawingSample(p,ev);
      const {stroke,simplified}=p.live;
      p.live=null;
      const serial=command(ev,'drawing.stroke',p.id,stroke);
      if(serial)p.pending.push({serial,stroke});
      if(!serial||simplified)paintDrawing(p);
      else finishPath(p,stroke);
    });
    const cancel=()=>{if(p.live){p.live=null;paintDrawing(p)}};
    el.addEventListener('pointercancel',cancel);
    el.addEventListener('lostpointercapture',cancel);
    el.addEventListener('blur',cancel);
    el.addEventListener('keydown',ev=>{
      if(!ev.isTrusted||ev.repeat||ev.altKey||p.live)return;
      const k=ev.key.toLowerCase();
      const op=ev.ctrlKey||ev.metaKey?(k==='z'&&!ev.shiftKey?'undo':k==='y'||k==='z'?'redo':''):
        k==='e'?'eraser':k==='p'?'pen':'';
      if(!op)return;
      for(const e of elements.values())if(e.spec.target===p.id&&e.spec.bind==='drawing.'+op&&!e.disabled){
        ev.preventDefault();drawingButton(e,ev);return;
      }
    });
  }
  function drawingButton(el,ev){
    const n=el.spec,p=sheet(n.target);
    if(!p||el.disabled||!ports||!p.meta||p.waiting||p.failed||p.live)return;
    const action=n.bind.slice(8);
    if(action==='pen'||action==='eraser')p.tool=action;
    else if(action==='color'){p.color=n.press;p.tool='pen'}
    else if(action==='width')p[p.tool]=n.press;
    else command(ev,n.bind,p.id);
    p.el.focus({preventScroll:true});
    refreshDrawingButtons();
  }
  function refreshDrawingButtons(){
    for(const el of elements.values()){
      const n=el.spec;
      if(!n.bind?.startsWith('drawing.'))continue;
      const p=sheet(n.target),a=n.bind.slice(8);
      const disabled=!ports||!p?.meta||p.failed||p.waiting||
        a==='undo'&&p.meta.cursor===0||a==='redo'&&p.meta.cursor===p.meta.tail||
        a==='clear'&&p.meta.cursor===p.meta.base;
      if(el.disabled!==disabled)el.disabled=disabled;
      if(!p)continue;
      if(!n.text&&a!=='color'){
        const label=String(n.press??({pen:'画笔',eraser:'橡皮',undo:'撤销',redo:'重做',clear:'清空'})[a]);
        if(el.textContent!==label)el.textContent=label;
      }
      if(['pen','eraser','color','width'].includes(a)){
        const pressed=String(a==='color'?p.tool==='pen'&&n.press===p.color:
          a==='width'?n.press===p[p.tool]:a===p.tool);
        if(el.getAttribute('aria-pressed')!==pressed)el.setAttribute('aria-pressed',pressed);
      }
    }
  }
  // On a normal stroke the checked Core acknowledgement promotes the
  // already painted draft. Only a reopen, redo or missing range needs a
  // bounded local read. Nothing is written on layout, resize or replay.
  function requestDrawing(p){
    const stamp=version;
    p.waiting=true;
    queueMicrotask(()=>{
      if(ports&&p.waiting&&version===stamp&&sheet(p.id)===p)
        notify('drawing.page',{id:p.id,from:p.meta.base+p.steps.length});
    });
  }
  function projectDrawing(el,next,serial,ok){
    const p=el.pad,old=p.meta;
    const done=p.pending.find(item=>item.serial===serial);
    p.meta=next;p.failed=false;
    if(!next){
      p.waiting=false;p.live=null;p.steps=[];p.pending=[];paintDrawing(p);return;
    }
    const count=next.cursor-next.base;
    if(done)p.pending=p.pending.filter(item=>item.serial>serial);
    if(ok&&done&&old&&old.base===next.base&&old.cursor+1===next.cursor&&p.steps.length+1===count){
      p.steps.push(done.stroke);
      return;
    }
    if(old&&old.base===next.base&&old.branch===next.branch&&!p.waiting&&p.steps.length===count&&!done)return;
    if(!old||old.base!==next.base||old.branch!==next.branch)p.steps=[];
    if(p.steps.length>count)p.steps.length=count;
    p.waiting=false;
    if(p.steps.length<count)requestDrawing(p);
    else paintDrawing(p);
  }
  function drawingPage(data){
    const p=sheet(data.id);
    if(!ports||!p?.waiting||!p.meta||data.from!==p.meta.base+p.steps.length)return;
    p.waiting=false;
    if(!data.items?.length||data.from+data.items.length>p.meta.cursor){
      p.failed=true;p.steps=[];
    }else{
      p.steps.push(...data.items);
      if(data.from+data.items.length<p.meta.cursor){requestDrawing(p);return}
    }
    paintDrawing(p);refreshDrawingButtons();stampFrame();
  }
)INK";
} // namespace orbit::widget
