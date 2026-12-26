"use strict";
const $=id=>document.getElementById(id);
const styles={flat:'Плоская',pump:'Шпилька',platform:'Платформа',ankleboot:'Ботильоны',boot:'Сапоги',wedge:'Танкетка',open:'Открытая',extreme:'Экстремальная'};
const regions={toes:'Пальцы',forefoot:'Плюсна',heel:'Пятка',ankle:'Лодыжка',calfLow:'Голень',calfHigh:'Икра'};
const fields={name:'id',rev:'revision',rear:'rearStackMm',front:'frontStackMm',run:'horizontalRunMm',style:'postureWeight',sound:'sound',sole:'sole'};
const rigIds=Array.from({length:9},(_,i)=>samples[i+'-flat'].rig);
rigIds.forEach((v,i)=>$('rig').add(new Option(v,i)));
for(const [key,value] of Object.entries(styles))$('model').add(new Option(value,key));
$('model').value='open';
let p,parts,side='left',view='side',stale='',drag='',playing=false,start=0;
const clone=x=>JSON.parse(JSON.stringify(x));
const key=()=>$('rig').value+'-'+$('model').value;
const base=()=>Number($('rig').value)<3?65:70;
const maxPitch=()=>base()===65?55:50;
const foot=()=>p[side];
const mirror=d=>{
    let x=clone(d);for(let point of Object.values(x.markers))point[1]*=-1;
    return x;
};
function save(file,obj){
    const link=document.createElement('a');
    link.href=URL.createObjectURL(new Blob([JSON.stringify(obj,null,2)],{type:'application/json'}));
    link.download=file+'.json';link.click();setTimeout(()=>URL.revokeObjectURL(link.href),1000);
}
function profile(){
    let x=clone(p);
    if(x.symmetric)delete x.right;
    if(!x.sound)delete x.sound;
    return x;
}
function message(text,error){
    $('message').textContent=text;$('message').className=error?'bad':'';
}
function check(){
    if(!p.id.trim() || !Number.isInteger(p.revision) || p.revision<1)return 'Проверьте имя и номер ревизии';
    if(!(p.rearStackMm>=p.frontStackMm && p.frontStackMm>=0 && p.horizontalRunMm>0))return 'Проверьте толщины и длину опоры';
    if(!(p.postureWeight>=0 && p.postureWeight<=1))return 'Вес осанки должен быть от 0 до 1';
    if(p.sole!=='rigid' && p.sole!=='flexible')return 'Неизвестный тип подошвы';
    if(p.hide.some(x=>!(x in regions)))return 'Неизвестная область маски';
    for(let d of [p.left,p.right]){
        if(!(d.ankleZMm>0) || d.ankleZMm!==p.left.ankleZMm)return 'У обеих сторон должна совпадать высота A';
        if(!(d.footPitchDeg>=-25 && d.footPitchDeg<=maxPitch() && Math.abs(d.toePitchDeg)<=55))return 'Угол выходит за пределы рига';
        if(p.rig.startsWith('LabB.Fixed.') && (p.requiresToes || p.sole!=='rigid' || d.toePitchDeg!==0))return 'У этого рига нет пальцев. Выберите жёсткую форму и нулевой угол пальцев';
        const m=d.markers;
        if(!(m.H[0]<m.B[0] && m.B[0]<m.T[0]))return 'Нужен порядок H < B < T по оси X';
        if(Boolean(m.Bi)!==Boolean(m.Bo))return 'Нужны обе боковые точки';
        for(const [k,a] of Object.entries(m))if(!a.every(Number.isFinite) || a[2]<-1 || (k!=='T' && a[2]>1))return 'Высота вне допуска у точки '+k;
    }
    return '';
}
function validate(){
    const problem=check();
    $('verify').hidden=!stale;$('verify').disabled=!!problem;
    $('export').disabled=!!(stale || problem);
    message(problem || stale || 'Параметры в допуске. Перед установкой проверьте профиль в UE.',!!(problem || stale));
}
function points(){return {A:[0,0,foot().ankleZMm],...foot().markers}}
function updatePoint(id,j,value){
    if(id==='A'){if(j===2)p.left.ankleZMm=p.right.ankleZMm=value}
    else foot().markers[id][j]=value;
    if(p.symmetric)p.right=mirror(p.left);
}
function setTable(){
    $('marks').replaceChildren();
    for(let [name,v] of Object.entries(points())){
        let row=$('marks').insertRow();row.insertCell().textContent=name;
        v.forEach((x,j)=>{
            let box=document.createElement('input');box.type='number';box.step=.1;box.value=x;
            box.disabled=name==='A' && j<2;box.setAttribute('aria-label',name+' '+'XYZ'[j]);
            box.oninput=()=>{updatePoint(name,j,box.valueAsNumber);draw()};
            row.insertCell().append(box);
        });
    }
}
function selectSide(s){
    side=s;
    document.querySelectorAll('[data-side]').forEach(x=>{
        x.disabled=x.dataset.side==='right' && p.symmetric;
        x.classList.toggle('active',x.dataset.side===s)
    });
    $('pitch').value=foot().footPitchDeg;$('toe').value=foot().toePitchDeg;
    $('wide').checked=!!foot().markers.Bi;
    setTable();draw();
}
function load(x,geo){
    x=clone(x);
    if(x.schemaVersion!==1 || typeof x.id!=='string' || typeof x.model!=='string' ||
       !rigIds.includes(x.rig) || !Array.isArray(x.hide) || typeof x.symmetric!=='boolean')throw Error('Неизвестная схема или риг');
    const n=rigIds.indexOf(x.rig),name=Object.keys(styles).find(s=>samples[n+'-'+s].model.split('@')[0]===x.model.split('@')[0]);
    if(!name)throw Error('Модель отсутствует в библиотеке');
    if(x.symmetric)x.right=mirror(x.left);
    for(let d of [x.left,x.right]){
        if(!d || !d.markers || !['H','B','T'].every(k=>d.markers[k]) ||
           !Object.entries(d.markers).every(([k,a])=>['H','B','T','Bi','Bo'].includes(k) && a.length===3 && a.every(Number.isFinite)))throw Error('Проверьте маркеры H, B и T');
    }
    x.postureWeight??=0;
    $('rig').value=n;$('model').value=name;p=x;parts=geo||sections[key()];
    stale=p.model!==samples[key()].model?'Ревизия модели изменилась. Импортируйте соответствующие сечения и проверьте опоры.':'';
    $('digits').checked=p.requiresToes;$('symmetric').checked=p.symmetric;
    for(let [id,k] of Object.entries(fields))$(id).value=p[k]??'';
    $('masks').replaceChildren();
    for(let [key,label] of Object.entries(regions)){
        const control=document.createElement('input'),line=document.createElement('label');
        control.type='checkbox';control.checked=p.hide.includes(key);
        control.onchange=()=>{p.hide=p.hide.filter(k=>k!==key);if(control.checked)p.hide.push(key);draw()};
        line.append(control,label);$('masks').append(line);
    }
    $('limits').textContent='Стопа −25…'+maxPitch()+'° · Пальцы '+(n>=6?'фиксированы':'−55…55°');
    selectSide('left');
}
function motion(){
    let u=Math.sin(Math.PI*Number($('time').value)/1000);
    return [$('clip').selectedIndex===1?u*.36:0,$('clip').selectedIndex===2?u*68:0]
}
function project(v){
    let [a,h]=motion(),[x,y,z]=v;
    let u=130+(x-130)*Math.cos(a)+z*Math.sin(a),w=z*Math.cos(a)-(x-130)*Math.sin(a)+h;
    if(view==='bottom')return [180+1.86*x,240+1.86*y];
    return [view==='side'?180+1.86*u:300+1.86*y,420-1.42*w];
}
function draw(){
    const svg=$('stage'),d=foot(),colors={A:'#a23b54',H:'#193553',B:'#006d5c',T:'#193553',Bi:'#196193',Bo:'#196193'};
    let art='<defs><pattern id="grid" width="37.2" height="'+(view==='bottom'?37.2:28.4)+'" patternUnits="userSpaceOnUse" x="180" y="420"><path d="M37.2 0H0V37.2" fill="none" stroke="#d4e0e3"/></pattern></defs><rect width="600" height="490" fill="url(#grid)"/>';
    const path=(a,b,c,extra='')=>'<path d="M'+a+'L'+b+'" fill="none" stroke="'+c+'" stroke-width="1.5" '+extra+'/>';
    if(view!=='bottom')art+=path([0,420],[600,420],'#637d8a');
    const xyz=(r,k)=>[(r[0]+r[3])/2,(r[1]+r[4])/2,(r[2]+r[5])/2].map((x,i)=>k[i]===0?x:r[i+(k[i]>0?3:0)]);
    for(let [color,region,rings] of (view==='bottom'?[...parts].reverse():parts)){
        if(region && p.hide.includes(Object.keys(regions)[Math.log2(region)]))continue;
        let vertical=Math.abs(rings.at(-1)[2]-rings[0][2])>0 && rings.every(r=>Math.abs(r[5]-r[2])<.001);
        let a=[],b=[];
        for(let r of rings){
            let axis=view==='bottom'?1:vertical?(view==='side'?0:1):2;
            let k=[0,0,0];k[axis]=1;
            a.push(project(xyz(r,k)));b.push(project(xyz(r,k.map(x=>-x))));
        }
        let poly=a.concat(b.reverse());
        if(view==='bottom' && vertical || view==='front' && !vertical) {
            let axis=view==='bottom'?0:2,lo=Math.min(...rings.map(r=>r[axis])),hi=Math.max(...rings.map(r=>r[axis+3]));
            let w=Math.max(...rings.map(r=>r[4]));
            poly=Array.from({length:28},(_,i)=>{
                let t=i*Math.PI/14,v=[0,w*Math.sin(t),0];v[axis]=(lo+hi+(hi-lo)*Math.cos(t))/2;return project(v)
            })
        }
        art+='<polygon points="'+poly.join(' ')+'" fill="#'+color.toString(16).padStart(6,'0')+'" stroke="#12354e25"/>';
    }
    let origin=project([0,0,d.ankleZMm]);
    let angle=d.footPitchDeg*Math.PI/180;
    art+=path(origin,project([120*Math.cos(angle),0,d.ankleZMm-120*Math.sin(angle)]),'#fff','stroke-dasharray="4 4"');
    for(let [id,point] of Object.entries(points())){
        let [x,y]=project(point),dx=0,dy=id==='A'?-30:30;
        if(id==='Bi' || id==='Bo'){dx=id==='Bi'?-34:34;dy=-34}
        if(view==='front' && ['H','T'].includes(id)){dx=id==='H'?-66:66;dy=20}
        art+=path([x,y],[x+dx,y+dy],colors[id]);
        art+='<g data-id="'+id+'" transform="translate('+x+','+y+')"><circle r="8" fill="'+colors[id]+'" stroke="white" stroke-width="2"/><rect x="'+(dx-14)+'" y="'+(dy-11)+'" width="28" height="22" rx="5" fill="'+colors[id]+'"/><text x="'+dx+'" y="'+(dy+4)+'" text-anchor="middle" fill="white">'+id+'</text></g>';
    }
    art+='<text x="16" y="28" fill="#294965">'+(view==='bottom'?'X →  Y ↓':view==='side'?'X →  Z ↑':'Y →  Z ↑')+'</text>';
    svg.innerHTML=art;
    $('metrics').innerHTML=['Подъём','Расчётный угол','Угол профиля'].map((t,i)=>'<div><small>'+t+'</small><strong>'+[(d.ankleZMm-base()).toFixed(1)+' мм',(Math.atan2(p.rearStackMm-p.frontStackMm,p.horizontalRunMm)*180/Math.PI).toFixed(1)+'°',Number(d.footPitchDeg).toFixed(1)+'°'][i]+'</strong></div>').join('');
    $('legend').textContent=p.model+' · '+p.rig+' · '+(side==='left'?'левая':'правая');
    validate()
}

$('stage').onpointerdown=e=>{
    drag=e.target.closest('g[data-id]')?.dataset.id||'';
    if(!drag)return;
    $('stage').setPointerCapture(e.pointerId);
    $('clip').selectedIndex=0;stop();
};
$('stage').onpointermove=e=>{
    if(!drag)return;
    const a=new DOMPoint(e.clientX,e.clientY).matrixTransform($('stage').getScreenCTM().inverse());
    const apply=(j,x)=>updatePoint(drag,j,Math.round(x*10)/10);
    if(view==='front')apply(1,(a.x-300)/1.86);
    else apply(0,(a.x-180)/1.86);
    if(view==='bottom')apply(1,(a.y-240)/1.86);
    else apply(2,(420-a.y)/1.42);
    setTable();draw();
};
$('stage').onpointerup=$('stage').onpointercancel=()=>{drag=''};
for(let [id,k] of Object.entries(fields)){
    $(id).oninput=()=>{p[k]=$(id).type==='number'?$(id).valueAsNumber:$(id).value;draw()};
}
$('rev').onchange=validate;
$('next').onclick=()=>{$('rev').value=++p.revision;validate()};
$('digits').onchange=()=>{p.requiresToes=$('digits').checked;draw()};
$('symmetric').onchange=()=>{p.symmetric=$('symmetric').checked;if(p.symmetric)p.right=mirror(p.left);selectSide('left')};
$('pitch').oninput=$('toe').oninput=()=>{
    foot().footPitchDeg=$('pitch').valueAsNumber;foot().toePitchDeg=$('toe').valueAsNumber;
    if(p.symmetric)p.right=mirror(p.left);draw()
};
$('wide').onchange=()=>{
    let m=foot().markers;
    if($('wide').checked){
        const w=side==='left'?32:-32;
        m.Bi=[m.B[0],-w,0];m.Bo=[m.B[0],w,0]
    }else{delete m.Bi;delete m.Bo}
    if(p.symmetric)p.right=mirror(p.left);setTable();draw();
};
document.querySelectorAll('[data-side]').forEach(x=>x.onclick=()=>selectSide(x.dataset.side));
document.querySelectorAll('[data-view]').forEach(x=>x.onclick=()=>{
    view=x.dataset.view;
    document.querySelectorAll('[data-view]').forEach(a=>a.classList.toggle('active',a===x));
    draw()
});
function stop(){playing=false;$('play').textContent='Воспроизвести'}
function animate(t){
    if(!playing)return;
    $('time').value=((t-start)%2400)/2.4;draw();requestAnimationFrame(animate)
}
$('play').onclick=()=>{
    if(playing)return stop();
    if(!$('clip').selectedIndex)$('clip').selectedIndex=1;
    playing=true;start=performance.now();$('play').textContent='Пауза';requestAnimationFrame(animate)
};
$('time').oninput=()=>{stop();draw()};
$('clip').onchange=draw;
$('rig').onchange=$('model').onchange=()=>load(samples[key()]);
$('export').onclick=()=>{if(!check() && !stale)save(p.id+'-r'+p.revision,profile())};
$('mesh').onclick=()=>save(key()+'-geometry',{model:p.model,parts});
function reimport(x){
    if(!x || typeof x.model!=='string' || !/^.+@[1-9]\d*$/.test(x.model) ||
        x.model.split('@')[0]!==p.model.split('@')[0] || !Array.isArray(x.parts) || !x.parts.length ||
        !x.parts.every(a=>Array.isArray(a) && Number.isInteger(a[0]) && Number.isInteger(a[1]) &&
          Array.isArray(a[2]) && a[2].length && a[2].every(r=>Array.isArray(r) && r.length===6 && r.every(Number.isFinite))))
        throw Error('Нужны сечения выбранной модели и ревизия model@N');
    if(p.model!==x.model || JSON.stringify(parts)!==JSON.stringify(x.parts)){
        stale='Изменилась геометрия '+p.model+' → '+x.model+'. Перепроверьте точки и маски.';
        p.model=x.model;parts=x.parts;
    }
    draw();
}
$('verify').onclick=()=>{if(!check()){stale='';$('next').click();draw()}};
for(let id of ['open','importMesh'])$(id).onchange=async e=>{
    let file=e.target.files[0];if(!file)return;
    try{let x=JSON.parse(await file.text());if(id==='open')load(x);else reimport(x)}
    catch(error){message(error.message,true)}
    e.target.value=''
};
load(samples[key()]);
if(location.search==='?test'){
    for(let [k,x] of Object.entries(samples)){
        load(x);
        const first=JSON.stringify(profile());
        load(JSON.parse(first));
        if(check() || key()!==k || first!==JSON.stringify(profile()))throw Error('round trip '+k)
    }
    load(samples['0-open']);
    $('symmetric').click();selectSide('right');updatePoint('B',1,3);
    const right=profile();load(right);
    if(p.left.markers.B[1]!==0 || p.right.markers.B[1]!==3)throw Error('side');
    reimport({model:'shoe.open@2',parts:clone(parts)});
    if(!$('export').disabled)throw Error('revision gate');
    $('verify').click();if($('export').disabled || profile().revision!==2)throw Error('recalibration');
    load(samples['0-open']);document.title='HHDEV_TEST_PASS_72';
}

