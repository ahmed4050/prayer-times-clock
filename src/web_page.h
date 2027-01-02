#pragma once
#include <pgmspace.h>

// Settings page. Self-contained: no external files, so it works without internet.
// It reads /api/state and /api/month, and writes through /api/save and /api/action.
static const char WEB_PAGE[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="ar" dir="rtl"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="theme-color" content="#0B1026"><title>ساعة الصلاة</title>
<style>
*{box-sizing:border-box}
body{margin:0;background:#0B1026;color:#F4F6FC;font:16px/1.5 Tahoma,Arial,sans-serif;padding-bottom:150px}
main,header{max-width:560px;margin:auto;padding:0 14px}
header{display:flex;justify-content:space-between;align-items:center;padding:12px 14px}
h1{font-size:20px;margin:0}h2{font-size:17px;margin:20px 2px 8px;color:#F0D27A}
section{display:none}section.on{display:block}
.card{background:#141E3F;border-radius:12px;padding:4px 14px;margin-bottom:12px}
.row{display:flex;justify-content:space-between;align-items:center;gap:12px;min-height:46px;padding:6px 0}
.row+.row,.sl+.sl,.row+.sl,.sl+.row{border-top:1px solid #26345F}
.sl{padding:10px 0}.sl div{display:flex;justify-content:space-between}
.mu{color:#A9B7DD;font-size:14px}.go{color:#F0D27A}.b{font-weight:bold}
.hero{text-align:center;padding:16px}.hero .t{font-size:40px;line-height:1.3;color:#F0D27A;font-weight:bold;direction:ltr}
button,select,input[type=number]{font:inherit;color:#F4F6FC;background:#22305C;border:1px solid #4A5C94;border-radius:8px;min-height:44px;padding:6px 12px}
button{cursor:pointer}button:disabled{opacity:.55}
.pri{background:#2E7D4F;border-color:#2E7D4F;font-weight:bold}.bad{background:#8C2F39;border-color:#8C2F39}
.two{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin-bottom:12px}
.link{background:none;border:0;padding:6px 0}
select{max-width:62%}select.w{width:100%;max-width:none}
input[type=range]{width:100%;height:32px;accent-color:#F0D27A;margin:0}
input[type=checkbox]{appearance:none;-webkit-appearance:none;width:46px;height:26px;border-radius:13px;background:#4A5C94;position:relative;margin:0;flex:none;cursor:pointer}
input[type=checkbox]::after{content:"";position:absolute;top:3px;left:23px;width:20px;height:20px;border-radius:50%;background:#fff}
input[type=checkbox]:checked{background:#2E9E5B}input[type=checkbox]:checked::after{left:3px}
:focus-visible{outline:3px solid #F0D27A;outline-offset:2px}
.step{display:flex;align-items:center;gap:6px;direction:ltr}.step button{width:44px;padding:0;font-size:20px}.step span{min-width:36px;text-align:center}
nav{position:fixed;bottom:0;left:0;right:0;background:#101938;border-top:1px solid #26345F}
nav div{max-width:560px;margin:auto;display:grid;grid-template-columns:repeat(4,1fr)}
nav button{background:none;border:0;border-radius:0;min-height:56px;color:#A9B7DD;font-size:14px;border-top:3px solid transparent}
nav button[aria-current=page]{color:#F0D27A;border-top-color:#F0D27A;font-weight:bold}
#bar{position:fixed;bottom:56px;left:0;right:0;padding:10px 14px;background:#0B1026;border-top:1px solid #26345F}
#bar div{max-width:532px;margin:auto;display:grid;grid-template-columns:2fr 1fr;gap:10px}
#msg{position:fixed;top:10px;left:14px;right:14px;max-width:532px;margin:auto;padding:12px;border-radius:8px;text-align:center;background:#2E7D4F;z-index:9}
#msg.err{background:#8C2F39}[hidden]{display:none!important}
table{width:100%;border-collapse:collapse;font-size:14px;text-align:center}td,th{padding:7px 1px;border-bottom:1px solid #26345F}th{color:#F0D27A;font-size:13px}
tr.now td{background:#F0D27A;color:#0B1026;font-weight:bold}a{color:#F0D27A}
@media print{body{background:#fff;color:#000;padding:0}header,nav,#bar,#msg,.np{display:none!important}.card{background:#fff}th,h2{color:#000}td,th{border-color:#999;padding:3px}tr.now td{background:#fff;color:#000}}
#upg{position:fixed;inset:0;background:#0B1026;z-index:8;display:flex;flex-direction:column;justify-content:center;align-items:center;text-align:center;padding:24px}#upg p{margin:8px 0;max-width:420px}#upg .warn{background:#F0D27A;color:#0B1026;border-radius:10px;padding:12px 20px;font-size:20px;font-weight:bold}#upg button{margin-top:20px;min-width:160px}
</style></head><body>
<div id="upg" role="alert" hidden><h1 id="uT"></h1><p class="warn" id="uW">لا تفصل التيار الكهربائي</p><p id="uD"></p><button id="uC" hidden>إغلاق</button></div>
<div id="msg" role="status" aria-live="polite" hidden></div>
<header><h1>ساعة الصلاة</h1><button class="link go" id="cityBtn"></button></header>
<main>
<section id="home">
 <div class="card hero"><div class="mu" id="nxName">جارٍ التحميل…</div><div class="t" id="nxLeft">--:--</div><div class="mu" id="nxAt"></div></div>
 <div class="card" id="times"></div>
 <div class="two"><button id="mute"></button><button id="monthBtn">جدول الشهر</button></div>
 <div class="card"><div class="row"><span id="sync"></span><button id="syncBtn">مزامنة الآن</button></div>
 <div class="row"><span id="left" class="mu"></span><button id="extend">تمديد 10 دقائق</button></div></div>
</section>
<section id="adhan">
 <h2>الصوت</h2><div class="card" id="volBox"></div>
 <h2>الأذان المسموع</h2><div class="card" id="onBox"></div>
 <h2>التسجيل</h2><div class="card">
 <div class="row"><label for="fajr">أذان الفجر</label><select id="fajr"></select></div>
 <div class="row"><label for="azan">بقية الصلوات</label><select id="azan"></select></div></div>
 <div class="two" style="grid-template-columns:1fr 1fr 1fr"><button data-play="fajr">تجربة الفجر</button><button data-play="azan">تجربة البقية</button><button id="stop">إيقاف</button></div>
 <h2>ساعات الصمت</h2><div class="card"><div class="row"><label for="quiet">لا يُسمع الأذان خلالها</label><input type="checkbox" id="quiet"></div>
 <div class="row"><label for="qfrom">من الساعة</label><select id="qfrom"></select></div><div class="row"><label for="qto">إلى الساعة</label><select id="qto"></select></div></div>
</section>
<section id="screen">
 <h2>الإضاءة</h2><div class="card" id="briBox"></div>
 <div class="card"><div class="row"><label for="always">تشغيل دائم للشاشة</label><input type="checkbox" id="always"></div></div>
 <h2>حول وقت الأذان</h2><div class="card" id="winBox"></div>
 <h2>الإيقاظ بالصوت</h2><div class="card" id="sensBox"></div><p class="mu" id="mic"></p>
 <h2>اتجاه الشاشة</h2><div class="card"><div class="row"><label for="rot">الاتجاه</label><select id="rot"><option value="0">عمودي</option><option value="1">أفقي (90°)</option><option value="2">عمودي مقلوب (180°)</option><option value="3">أفقي مقلوب (270°)</option></select></div></div>
</section>
<section id="device">
 <h2><label for="city">المدينة</label></h2><select id="city" class="w"></select>
 <h2>تعديل المواقيت بالدقائق</h2><div class="card" id="offBox"></div><p class="mu">يسري التعديل على كل المدن.</p>
 <h2>تحديث البرنامج</h2><div class="card"><div class="row"><span>الإصدار الحالي</span><b id="ver" dir="ltr"></b></div><div class="row"><span id="upd" class="mu">لم يُفحص بعد</span><button id="check">تحقق</button></div>
 <div class="row" id="instRow" hidden><span class="mu">قد يستغرق عدة دقائق</span><button class="pri" id="install">ثبّت</button></div></div>
 <h2>معلومات</h2><div class="card"><div class="row"><span>عنوان الجهاز</span><span id="ip" dir="ltr"></span></div><div class="row"><span>المبرمج</span><span dir="ltr">Ahmed Alqassabi</span></div><div class="row"><span>الهاتف</span><a href="tel:+96899848382" dir="ltr">99848382</a></div><div class="row"><span>البريد</span><a href="mailto:ahmed4050@gmail.com" dir="ltr">ahmed4050@gmail.com</a></div></div>
</section>
<section id="month">
 <h2 id="mTitle"></h2><div class="two np" style="grid-template-columns:1fr 1fr 1fr 1fr"><button id="mPrev">السابق</button><button id="mNext">التالي</button><button id="mPrint">طباعة</button><button id="mBack">رجوع</button></div>
 <div class="card"><table><thead id="mHead"></thead><tbody id="mBody"></tbody></table></div>
</section>
</main>
<div id="bar" hidden><div><button class="pri" id="save">حفظ التغييرات</button><button id="undo">تراجع</button></div></div>
<nav><div><button data-tab="home">الرئيسية</button><button data-tab="adhan">الأذان</button><button data-tab="screen">الشاشة</button><button data-tab="device">الجهاز</button></div></nav>
<script>
const $=i=>document.getElementById(i),N=['الفجر','الشروق','الظهر','العصر','المغرب','العشاء'],P=[0,2,3,4,5];
const M=['يناير','فبراير','مارس','أبريل','مايو','يونيو','يوليو','أغسطس','سبتمبر','أكتوبر','نوفمبر','ديسمبر'];
let S=null,D={},at=0,month=0,busy=false,msgT;
const p2=n=>String(n).padStart(2,'0'),clamp=(v,a,b)=>Math.min(b,Math.max(a,v));
const fmt=m=>(Math.floor(m/60)%12||12)+':'+p2(m%60)+(m<720?' ص':' م');
const short=m=>(Math.floor(m/60)%12||12)+':'+p2(m%60);
const el=(t,c,x)=>{const e=document.createElement(t);if(c)e.className=c;if(x!=null)e.textContent=x;return e};
function say(t,bad){const m=$('msg');m.textContent=t;m.className=bad?'err':'';m.hidden=false;clearTimeout(msgT);msgT=setTimeout(()=>m.hidden=true,bad?7000:3500)}
async function api(u,body,ms=15000){
 const c=new AbortController(),t=setTimeout(()=>c.abort(),ms);
 try{const r=await fetch(u,body?{method:'POST',headers:{'X-Clock':'1'},body:new URLSearchParams(body),signal:c.signal}:{cache:'no-store',signal:c.signal});
  if(!r.ok)throw 0;return await r.json()}finally{clearTimeout(t)}}
const F=['city','vol','sens','quiet','qfrom','qto','fajr','azan','bri','idle','always','before','after','rot'];
function reset(){D={mask:S.mask,off:[...S.off]};F.forEach(k=>D[k]=S[k])}
const dirty=()=>S&&(D.mask!==S.mask||D.off.some((v,i)=>v!==S.off[i])||F.some(k=>D[k]!==S[k]));
function mark(){$('bar').hidden=!dirty()}
function slider(box,k,text,min,max,unit){const w=el('div','sl'),h=el('div'),l=el('label','',text),o=el('output','go b'),r=el('input');r.type='range';r.min=min;r.max=max;r.id=l.htmlFor=k;
 const show=()=>o.textContent=D[k]+unit;r.oninput=()=>{D[k]=+r.value;show();mark()};r.sync=()=>{r.value=D[k];show()};h.append(l,o);w.append(h,r);$(box).append(w)}
slider('volBox','vol','مستوى الصوت',1,25,'%');slider('briBox','bri','سطوع الشاشة',1,25,'%');slider('briBox','idle','الانطفاء بعد الخمول',0,300,' ثانية');
slider('winBox','before','تضيء قبل الأذان',0,120,' دقيقة');slider('winBox','after','تبقى بعد الأذان',0,120,' دقيقة');slider('sensBox','sens','حساسية الميكروفون',0,100,'%');
P.forEach(i=>{const r=el('div','row'),l=el('label','',N[i]),c=el('input');c.type='checkbox';c.id=l.htmlFor='on'+i;c.onchange=()=>{D.mask=c.checked?D.mask|1<<i:D.mask&~(1<<i);mark()};r.append(l,c);$('onBox').append(r)});
N.forEach((n,i)=>{const r=el('div','row'),a=el('span','',n+' '),t=el('span','mu'),s=el('div','step'),v=el('span'),m=el('button','','−'),p=el('button','','+');t.id='ot'+i;v.id='ov'+i;a.append(t);
 m.setAttribute('aria-label','إنقاص دقيقة من '+n);p.setAttribute('aria-label','زيادة دقيقة على '+n);
 const go=d=>{D.off[i]=clamp(D.off[i]+d,-60,60);offs();mark()};m.onclick=()=>go(-1);p.onclick=()=>go(1);s.append(m,v,p);r.append(a,s);$('offBox').append(r)});
for(let h=0;h<24;h++)['qfrom','qto'].forEach(k=>$(k).add(new Option(fmt(h*60),h)));
['quiet','always'].forEach(k=>$(k).onchange=e=>{D[k]=e.target.checked?1:0;mark()});
['qfrom','qto','rot','city'].forEach(k=>$(k).onchange=e=>{D[k]=+e.target.value;if(k==='city')offs();mark()});
['fajr','azan'].forEach(k=>$(k).onchange=e=>{D[k]=e.target.value;mark()});
function offs(){N.forEach((n,i)=>{const v=D.off[i];$('ov'+i).textContent=(v>0?'+':'')+v;$('ot'+i).textContent=D.city===S.city?fmt(clamp(S.raw[i]+v,0,1439)):''})}
function files(k){const s=$(k);s.length=0;s.add(new Option('الأذان المدمج',''));S.files.forEach(f=>s.add(new Option(f.split('/').pop(),f)));
 if(D[k]&&!S.files.includes(D[k]))s.add(new Option('غير موجود: '+D[k].split('/').pop(),D[k]));s.value=D[k]}
function form(){document.querySelectorAll('input[type=range]').forEach(r=>r.sync());P.forEach(i=>$('on'+i).checked=!!(D.mask>>i&1));
 ['quiet','always'].forEach(k=>$(k).checked=!!D[k]);['qfrom','qto','rot'].forEach(k=>$(k).value=D[k]);
 const c=$('city');if(!c.length)S.cities.forEach((n,i)=>c.add(new Option(n,i)));c.value=D.city;files('fajr');files('azan');offs();mark()}
const T=i=>clamp(S.raw[i]+S.off[i],0,1439);
function tick(){if(!S)return;const e=Math.floor((Date.now()-at)/1000),now=S.sec+e,left=S.left-e;
 const box=$('times');let nx=-1;if(S.synced)for(const i of P)if(T(i)*60>now){nx=i;break}
 const tom=nx<0,i=tom?0:nx,m=tom?clamp(S.fajr2+S.off[0],0,1439):T(i);
 if(S.synced){const r=Math.max(0,m*60+(tom?86400:0)-now),x=Math.ceil(r/60);$('nxName').textContent='أذان '+N[i]+' بعد';$('nxLeft').textContent=r<=60?'0:'+p2(r):Math.floor(x/60)+':'+p2(x%60);$('nxAt').textContent=(tom?'غدًا ':'')+fmt(m)}
 else{$('nxName').textContent='الوقت غير مضبوط';$('nxLeft').textContent='--:--';$('nxAt').textContent='اضغط «مزامنة الآن»'}
 if(!box.children.length)N.forEach(n=>{const r=el('div','row');r.append(el('span','',n),el('span'));box.append(r)});
 [...box.children].forEach((r,k)=>{r.className='row'+(S.synced&&k===nx?' go b':k===1?' mu':'');r.lastChild.textContent=fmt(T(k))});
 $('left').textContent=left>0?'تُغلق الصفحة بعد '+Math.floor(left/60)+':'+p2(left%60):'قد تُغلق الصفحة في أي لحظة. افتحها من الجهاز: الإعدادات ← صفحة الويب'}
function head(){$('cityBtn').textContent=S.cities[S.city];$('mute').textContent=S.muted?'الأذان مكتوم: إلغاء الكتم':'كتم الأذان';$('mute').className=S.muted?'bad':'';
 $('sync').textContent=S.synced?'الوقت مضبوط':'الوقت غير مضبوط';$('ver').textContent=S.ver;$('ip').textContent=S.ip;$('mic').textContent=S.mic?'الميكروفون يعمل. زيادة الحساسية تلتقط الأصوات الهادئة.':'الميكروفون غير متوفر.';upd()}
function upd(){const n=S.latest&&S.latest!==S.ver;$('instRow').hidden=!n;if(S.latest)$('upd').textContent=n?'المنشور على GitHub: '+S.latest:'لا يوجد إصدار مختلف'}
async function load(quietly){try{const keep=dirty(),n=await api('/api/state');S=n;at=Date.now();if(!keep){reset();form()}else offs();head();tick();mark();return true}catch(e){if(!quietly)say('تعذر الاتصال بالجهاز',1);return false}}
async function run(b,f){if(busy)return;busy=true;b.disabled=true;try{await f()}catch(e){say('تعذر الاتصال بالجهاز',1)}finally{busy=false;b.disabled=false}}
const act=(cmd,x,ms)=>api('/api/action',Object.assign({cmd},x),ms);
$('save').onclick=e=>run(e.target,async()=>{const b={mask:D.mask};F.forEach(k=>{if(D[k]!==S[k])b[k]=D[k]});D.off.forEach((v,i)=>b['off'+i]=v);const r=await api('/api/save',b);if(!r.ok)return say(r.msg,1);S=null;D={};await load();say('تم الحفظ')});
$('undo').onclick=()=>{reset();form()};
$('mute').onclick=e=>run(e.target,async()=>{await act('mute',{on:S.muted?0:1});await load();say(S.muted?'كُتم الأذان':'أُلغي الكتم')});
$('syncBtn').onclick=e=>run(e.target,async()=>{await act('sync');say('بدأت المزامنة');setTimeout(()=>load(1),6000)});
$('extend').onclick=e=>run(e.target,async()=>{await act('extend');S.left=600+Math.floor((Date.now()-at)/1000);tick();say('مُددت 10 دقائق')});
document.querySelectorAll('[data-play]').forEach(b=>b.onclick=()=>run(b,async()=>{const r=await act('play',{file:D[b.dataset.play]});say(r.msg,!r.ok)}));
$('stop').onclick=e=>run(e.target,async()=>{await act('stop');say('توقف الصوت')});
$('check').onclick=e=>run(e.target,async()=>{$('upd').textContent='جارٍ الفحص…';const r=await act('check',{},40000);if(!r.ok){$('upd').textContent='تعذر الفحص';return say(r.msg,1)}S.latest=r.latest;upd()});
const wait=ms=>new Promise(r=>setTimeout(r,ms));
function panel(t,d,done){$('uT').textContent=t;$('uD').textContent=d;$('uW').hidden=$('uC').hidden=true;$(done?'uC':'uW').hidden=false;$('upg').hidden=false}
$('uC').onclick=()=>{$('upg').hidden=true;load()};
$('install').onclick=e=>{if(dirty())return say('احفظ التغييرات أو تراجع عنها أولًا',1);
 if(!confirm('تحديث البرنامج إلى '+S.latest+'\n\n• لا تفصل التيار الكهربائي أثناء التحديث.\n• قد يتأخر التحديث عدة دقائق، وهذا أمر طبيعي.\n• ستعيد الشاشة تشغيل نفسها تلقائيًا.\n\nهل تريد المتابعة؟'))return;
 run(e.target,async()=>{const old=S.ver,r=await act('install');if(!r.ok)return say(r.msg,1);
  panel('يجري تحديث البرنامج','قد يتأخر التحديث عدة دقائق، وهذا أمر طبيعي. تابع التقدم على شاشة الساعة، وستعيد تشغيل نفسها تلقائيًا.');
  for(const end=Date.now()+780000;Date.now()<end;){await wait(5000);let n;try{n=await api('/api/state',null,5000)}catch(x){continue}
   if(n.ver!==old)return panel('تم التحديث بنجاح','تعمل الساعة بالإصدار '+n.ver,1);
   if(n.ota)return panel('لم يكتمل التحديث',n.ota+'. الساعة تعمل بالإصدار '+n.ver,1)}
  panel('تحقق من شاشة الساعة','لم تصل الصفحة إلى الساعة بعد التحديث. إذا ظهرت المواقيت على الشاشة فالساعة تعمل.',1)})};
async function showMonth(m){try{const r=await api('/api/month?m='+m);month=r.m;$('mTitle').textContent=S.cities[S.city]+' – '+M[r.m-1]+' '+r.y;const h=el('tr');h.append(el('th','','اليوم'),...N.map(n=>el('th','',n)));$('mHead').replaceChildren(h);
 $('mBody').replaceChildren(...r.rows.map((t,i)=>{const x=el('tr',i+1===r.today?'now':'');x.append(el('td','',i+1),...t.map(v=>el('td','',short(v))));return x}))}catch(e){say('تعذر تحميل الجدول',1)}}
$('monthBtn').onclick=()=>{tab('month');showMonth(0)};$('mPrev').onclick=()=>showMonth(month>1?month-1:12);$('mNext').onclick=()=>showMonth(month<12?month+1:1);$('mPrint').onclick=()=>print();$('mBack').onclick=()=>tab('home');
function tab(t){document.querySelectorAll('section').forEach(s=>s.classList.toggle('on',s.id===t));document.querySelectorAll('nav button').forEach(b=>{const on=b.dataset.tab===(t==='month'?'home':t);on?b.setAttribute('aria-current','page'):b.removeAttribute('aria-current')});scrollTo(0,0)}
document.querySelectorAll('nav button').forEach(b=>b.onclick=()=>tab(b.dataset.tab));$('cityBtn').onclick=()=>tab('device');
addEventListener('beforeunload',e=>{if(dirty())e.preventDefault()});
tab('home');load();setInterval(tick,1000);setInterval(()=>{if(!document.hidden&&!busy)load(1)},60000);
</script></body></html>)HTML";
