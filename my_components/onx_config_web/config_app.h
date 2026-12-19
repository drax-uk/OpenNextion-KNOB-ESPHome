#pragma once
namespace esphome::onx_config_web {
static const char CONFIG_APP_JS[] = R"ONXJS(
(()=>{
'use strict';
const $=id=>document.getElementById(id),ha=new OnxHA.Client(),DRAFT='onx.config.draft.v1';
const domains=[['','All'],['sensor','Sensors'],['binary_sensor','Binary sensors'],['light','Lights'],['switch','Switches'],['fan','Fan'],['number','Number'],['input_number','Input Number'],['select','Select'],['input_select','Input Select'],['scene','Scene'],['button','Button'],['input_button','Input Button'],['siren','Sirens'],['event','Events'],['climate','Climate'],['media_player','Media players'],['timer','Timers'],['weather','Weather'],['cover','Covers'],['actions','Automations & scripts']];
const copy=value=>JSON.parse(JSON.stringify(value));
const emptyGestures=()=>({cw:'',ccw:'',holdCw:'',holdCcw:'',feedback:'',popup:'1',responses:'0',pressResponses:'0',events:'0',step:'1'});
const empty=()=>({entity:'',name:'',area:'',action:'',actionName:'',typeOption:'',icon:'',iconOverride:'0',secondary:'',secondaryText:'{value}',sensorGraph:'0',timerHidden:'0',gestures:emptyGestures(),playlists:[]});
let MAX_SLOTS=250;
let visibleSlots=1,editTarget=null;  // null: the knob; {name,isNew}: a saved or new preset
let slots=Array.from({length:MAX_SLOTS},empty),saved=copy(slots),active=0,mode='entity',domain='',next=-1,revision=0,debounce,busy=false,initialized=false,device={},settings={},savedSettings={},savedWeather='',recovery=null,lastLoaded=null,statusBusy=false,previewBusy=false,liveViews=[],overlayTimer=0,lastPreviewAt=0,slotTab='display',playlistTarget=-1,gestureTarget='cw';
function element(tag,text,className){const e=document.createElement(tag);e.textContent=text;if(className)e.className=className;return e}
function message(text,error=false){$('status').textContent=text;$('status').classList.toggle('error',error)}
function safeRead(key){try{return JSON.parse(sessionStorage.getItem(key)||'null')}catch{return null}}
function dirtySlot(i){return JSON.stringify(slots[i])!==JSON.stringify(saved[i])}
function dirtySettings(){return JSON.stringify(settings)!==JSON.stringify(savedSettings)}
function hasChanges(){return slots.some((_,i)=>dirtySlot(i))||dirtySettings()}
function persistDraft(){if(!initialized||editTarget)return;if(recovery&&hasChanges()){recovery=null;$('draft-notice').hidden=true}if(recovery)return;try{if(hasChanges())sessionStorage.setItem(DRAFT,JSON.stringify({schema:2,slots,settings}));else sessionStorage.removeItem(DRAFT)}catch{message('This browser could not store a recovery draft. Save your changes before closing.',true)}}
// In-page alert dialog in the style of shadcn/ui AlertDialog. Resolves to true/false,
// or to the entered text (null when cancelled) when `input` is given.
function ask({title,text='',ok='Continue',cancel='Cancel',danger=false,input=null}){
 const dialog=$('ask'),field=$('ask-input'),error=$('ask-error'),okButton=$('ask-ok');
 $('ask-title').textContent=title;$('ask-text').textContent=text;$('ask-text').hidden=!text;
 okButton.textContent=ok;$('ask-cancel').textContent=cancel;okButton.classList.toggle('danger-action',danger);okButton.classList.toggle('primary',!danger);
 $('ask-field').hidden=!input;error.hidden=true;error.textContent='';
 if(input){$('ask-label').textContent=input.label||'Name';field.value=input.value||'';field.placeholder=input.placeholder||''}
 return new Promise(resolve=>{
  const finish=value=>{dialog.onclose=null;$('ask-form').onsubmit=null;$('ask-cancel').onclick=null;if(dialog.open)dialog.close();resolve(value)};
  $('ask-cancel').onclick=()=>finish(input?null:false);
  dialog.onclose=()=>finish(input?null:false);
  dialog.oncancel=event=>{event.preventDefault();finish(input?null:false)};
  $('ask-form').onsubmit=event=>{event.preventDefault();if(!input){finish(true);return}const value=field.value.trim(),problem=input.validate?.(value);if(problem){error.textContent=problem;error.hidden=false;field.focus();return}finish(value)};
  dialog.showModal();(input?field:okButton).focus();if(input)field.select()})}
function presetNameProblem(value,except=''){if(!value)return 'Enter a name.';if(value.length>32||/[\u0000-\u001f\u007f]/.test(value))return 'Use 1-32 characters.';if(value.toLowerCase()==='custom')return '“Custom” is reserved for controls that match no preset.';if(value.toLowerCase()!==except.toLowerCase()&&(presets.presets||[]).some(item=>item.name.toLowerCase()===value.toLowerCase()))return 'A preset with this name already exists.';return ''}
function actionLabel(action){return !action?'Device default':action==='none'?'No action':action==='open_playlists'?'Open playlists':action.startsWith('script.')?'Run script':'Run automation'}
function nativePress(entity){return /^(fan|number|input_number|select|input_select|scene|button|input_button)\./.test(entity)}
function choices(slot){const d=slot.entity.split('.')[0];return d==='light'?['Light (On/Off)','Dimmable Light','Color Temperature Light','RGB Light']:d==='switch'?['Switch','Plug']:d==='cover'?['Cover (Preset Off)','Cover (Preset On)']:['Automatic']}
function slotPayload(index,slot){return {op:'save',slot:index,entity:slot.entity,action:slot.action,name:slot.name,area:slot.area,action_name:slot.actionName,type:slot.typeOption,icon:slot.icon,icon_override:slot.iconOverride,secondary:slot.secondary,secondary_text:slot.secondaryText,sensor_graph:slot.sensorGraph,timer_hidden:slot.timerHidden,gestures:JSON.stringify(slot.gestures),playlists:JSON.stringify(slot.playlists)}}
async function fetchJson(url,options={}){
 const controller=new AbortController(),timer=setTimeout(()=>controller.abort(),10000);
 try{const response=await fetch(url,{...options,cache:'no-store',signal:controller.signal});const body=await response.json();if(!response.ok||body.error)throw Error(body.error||'The knob could not complete this request');return {response,body}}
 catch(error){if(error.name==='AbortError')throw Error('The knob did not respond. Check its Wi-Fi connection and retry.');throw error}
 finally{clearTimeout(timer)}
}
async function rpc(values){
 const {body:queued}=await fetchJson('/knob/api',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded','X-Onx-Token':window.ONX_TOKEN},body:new URLSearchParams(values)});
 for(let i=0;i<60;i++){await new Promise(resolve=>setTimeout(resolve,150));const {response,body}=await fetchJson('/knob/result?ticket='+queued.ticket);if(response.status!==202)return body}
 throw Error('The knob did not confirm this change. Refresh status before retrying.');
}
let changingHA=false;function haView(){const auth=ha.read('onx.ha.auth'),show=!!auth&&!changingHA;$('ha-connected').hidden=!show;$('ha-setup').hidden=show;$('ha-cancel-change').hidden=!(auth&&changingHA);if(!show)return;const link=$('ha-link');link.href=auth.base;link.textContent=auth.base.replace(/^https?:\/\//,'').replace(/\/$/,'');const knob=!!device.ha_connected,pill=$('ha-pill');pill.textContent=knob&&ha.ready?'Connected':knob?'Knob connected':'Knob not connected';pill.dataset.state=knob&&ha.ready?'ok':knob?'warn':'off';const facts=$('ha-facts');facts.replaceChildren();for(const [k,v] of [['Knob → Home Assistant',knob?'Connected (ESPHome API)':'Not connected'],['Browser → Home Assistant',ha.ready?'Entity list loaded':'Signed in'],['Entities available',ha.ready?String(ha.items.length):'—'],['Last refreshed',lastLoaded?lastLoaded.toLocaleTimeString():'—']]){const row=document.createElement('div');row.append(element('dt',k),element('dd',v));facts.append(row)}}$('ha-change').onclick=()=>{changingHA=true;haView();void discover(false)};$('ha-cancel-change').onclick=()=>{changingHA=false;haView()};function browserStatus(){const loggedIn=!!ha.read('onx.ha.auth');$('browser-status').textContent='Browser → Home Assistant: '+(ha.ready?'entity list loaded':loggedIn?'signed in':'disconnected');$('browser-status').dataset.ok=String(ha.ready);haView();$('catalogue-time').textContent=lastLoaded?'Entity list loaded '+lastLoaded.toLocaleTimeString()+'. '+ha.items.length+' available entities.':'No entity list loaded in this browser.'}
function deviceStatus(online){$('device-status').textContent=online?'Knob: reachable':'Knob: unreachable';$('device-status').dataset.ok=String(online);$('ha-status').textContent='Knob → Home Assistant: '+(!online?'unknown':device.ha_connected?'connected':'not connected');$('ha-status').dataset.ok=String(online&&device.ha_connected);if(typeof haView==='function')haView();const info=$('device-info');info.replaceChildren();for(const [key,value] of [['Model','ONX2424G013'],['Firmware',device.firmware||'Unknown'],['Uptime',Number.isFinite(device.uptime_ms)?Math.floor(device.uptime_ms/60000)+' minutes':'Unknown'],['Wi-Fi signal',Number.isFinite(device.wifi_rssi_dbm)?Math.round(device.wifi_rssi_dbm)+' dBm':'Unavailable on this firmware'],['Wi-Fi disconnects',device.wifi_disconnects_since_boot??'Unknown'],['Last reset',device.reset_reason_text||'Unknown'],['Internal heap',Number.isFinite(device.internal_heap_free)?Math.round(device.internal_heap_free/1024)+' KB free / '+Math.round(device.internal_heap_minimum/1024)+' KB minimum':'Unavailable on this firmware'],['Artwork',device.artwork_error||device.artwork_status||'Unknown'],['Wi-Fi',online?(device.wifi_connected?'connected':'disconnected'):'unknown'],['Home Assistant',online?(device.ha_connected?'connected':'disconnected'):'unknown']])info.append(element('dt',key),element('dd',value))}
function page(name){document.querySelectorAll('[id^=page-]').forEach(e=>e.hidden=e.id!=='page-'+name);if(name==='connection'&&(!ha.read('onx.ha.auth')||changingHA))discover(true);document.querySelectorAll('[data-page]').forEach(e=>{if(e.dataset.page===name)e.setAttribute('aria-current','page');else e.removeAttribute('aria-current')})}
let discovering=false,discoverRounds=0;
const HA_LOGO='<svg class="ha-logo" viewBox="0 0 40 40" aria-hidden="true"><path fill="#46BDF4" d="M18.1 3.3a2.7 2.7 0 0 1 3.7 0l14.5 14.2a6.8 6.8 0 0 1 2 4.6v13.3c0 1.2-1 2.1-2.2 2.1H21.4v-4.6l6.8-6.7a3.1 3.1 0 1 0-1.9-2l-4.9 4.9V16.7a3 3 0 1 0-2.9 0v17.6l-4.9-4.8a3.1 3.1 0 1 0-1.9 1.9l6.3 6.1H3.8c-1.2 0-2.1-1-2.1-2.1V22.1c0-1.7.7-3.4 1.9-4.6z"/></svg>';
async function discover(auto){
 if(discovering||document.hidden)return;if(!auto)discoverRounds=0;discovering=true;$('ha-scanner').classList.add('loading');$('discover').disabled=true;$('discovery-text').textContent='Looking for Home Assistant on your network…';
 let data=null;try{for(let i=0;i<40;i++){const r=await fetch('/knob/discover'+(i?'':'?scan=1'),{cache:'no-store',headers:{'X-Onx-Token':window.ONX_TOKEN}});data=await r.json();if(!r.ok)throw Error(data.error||'Discovery unavailable');if(!data.scanning)break;await new Promise(x=>setTimeout(x,250))}}catch(error){data={items:[],error:error.message}}
 discovering=false;const items=Array.isArray(data?.items)?data.items:[],list=$('ha-results');list.replaceChildren();
 const seen=new Set();for(const item of items){const key=item.uuid||item.url;if(seen.has(key))continue;seen.add(key);const b=document.createElement('button');b.type='button';b.innerHTML=HA_LOGO;const t=document.createElement('span');t.append(element('strong',item.name||'Home Assistant'),element('small',item.url+(item.version?' · '+item.version:'')));b.append(t);b.insertAdjacentHTML('beforeend','<svg class="go" viewBox="0 0 24 24" aria-hidden="true"><path d="m9 6 6 6-6 6"/></svg>');b.onclick=()=>{$('ha-url').value=item.url;$('ha-connect').click()};list.append(b)}
 const onPage=!$('page-connection').hidden;
 if(data?.supported===false||data?.error){$('ha-scanner').classList.remove('loading');$('discover').disabled=false;$('discovery-text').textContent=data.error?'Automatic discovery is unavailable: '+data.error:'This firmware cannot search the network. Enter the address below.';return}
 if(seen.size){$('ha-scanner').classList.remove('loading');$('discover').disabled=false;$('discovery-text').textContent=seen.size===1?'Found 1 Home Assistant. Select it to sign in.':'Found '+seen.size+' Home Assistant servers. Select one to sign in.';return}
 if(onPage&&++discoverRounds<5){$('discovery-text').textContent='Still looking… Make sure Home Assistant is on the same network.';setTimeout(()=>{if(!$('page-connection').hidden)discover(true)},1500);return}
 $('ha-scanner').classList.remove('loading');$('discover').disabled=false;$('discovery-text').textContent='No Home Assistant found automatically. Search again or enter its address below.'}
$('discover').onclick=()=>discover(false);
document.querySelectorAll('[data-page]').forEach(e=>e.onclick=()=>page(e.dataset.page));
const svgNS='http://www.w3.org/2000/svg',measure=document.createElement('canvas').getContext('2d');
function svgNode(tag,attrs={}){const node=document.createElementNS(svgNS,tag);for(const [key,value] of Object.entries(attrs))node.setAttribute(key,String(value));return node}
function fitted(text,size,width){measure.font=size+'px Arial';let out=String(text);if(measure.measureText(out).width<=width)return out;while(out&&measure.measureText(out+'…').width>width)out=out.slice(0,-1);return out+'…'}
function drawPreview(slot){
 clearTimeout(overlayTimer);
 const svg=$('device-preview');let view=liveViews.find(item=>item.entity===slot.entity);
 if(view&&$('preview-screen').value==='main')view={...view,...view.carousel};
 svg.replaceChildren(svgNode('circle',{cx:120,cy:120,r:120,fill:'#000'}));
 svg.setAttribute('aria-label',(slot.name||slot.entity||'Empty slot')+' device display preview');
 const hex=color=>'#'+Number(color??0xffffff).toString(16).padStart(6,'0');
 const text=(content,y,size,width=196,color=0xffffff,x=0,wrap=false,backing=false)=>{
  const words=String(content).split(' '),rows=wrap?['']:String(content).split('\n');
  if(wrap){measure.font=size+'px Arial';for(const word of words){const i=rows.length-1,candidate=(rows[i]+' '+word).trim();if(measure.measureText(candidate).width>width&&rows[i]&&rows.length<2)rows.push(word);else rows[i]=candidate}}
  for(const [i,row] of rows.slice(0,2).entries()){
   const shown=fitted(row,size,backing?width-12:width),top=y+i*(size+2);
   if(backing&&shown){measure.font=size+'px Arial';const w=Math.min(width,measure.measureText(shown).width+12);svg.append(svgNode('rect',{x:120+x-w/2,y:top,width:w,height:size+4,rx:7,fill:'#14171d',opacity:.7}));}
   const line=svgNode('text',{x:120+x,y:top+size*.85+(backing?2:0),'text-anchor':'middle','font-size':size,fill:hex(color)});line.textContent=shown;svg.append(line);
  }
 };
 if(!view){text(slot.entity?'Save to load':'Choose an entity',88,18);if(slot.entity)text('live device data',112,16);$('preview-status').textContent=slot.entity?'No live view for this unsaved entity.':'Choose what this slot displays.';return}
 const material=view.layout==='media'&&settings.media_view==='material';
 if(material){const defs=svgNode('defs'),clip=svgNode('clipPath',{id:'media-art-circle'});clip.append(svgNode('circle',{cx:120,cy:120,r:120}));defs.append(clip);svg.append(defs);}
 if(view.layout==='graph'){
  const points=view.graph||[],now=view.graph_now||0,values=points.map(p=>p.value),low=Math.min(...values),high=Math.max(...values);
  const bottom=view.graph_min_label??'',top=view.graph_max_label??'';
  measure.font='12px Arial';const gutter=Math.min(66,Math.max(measure.measureText(bottom).width,measure.measureText(top).width)+5),left=27+gutter;
  if(points.length)for(const [label,y] of [[top,104],[bottom,156]]){const node=svgNode('text',{x:left-5,y:y+10,'text-anchor':'end','font-size':12,fill:'#d2d2d2'});node.textContent=label;svg.append(node);}
  for(const y of [104,136,168])svg.append(svgNode('line',{x1:left,y1:y,x2:213,y2:y,stroke:'#344653','stroke-width':1}));
  for(let i=1;i<points.length;i++){const a=points[i-1],b=points[i];if(b.t-a.t>1200)continue;
   const x=p=>213-(now-p.t)*(186-gutter-1)/43200,y=p=>104+(high>low?64-(p.value-low)*64/(high-low):32);
   svg.append(svgNode('line',{x1:x(a),y1:y(a),x2:x(b),y2:y(b),stroke:settings.media_color||'#62B0FF','stroke-width':2}));}
 }
 if(view.icon&&/^mdi:[a-z0-9-]+$/.test(view.icon)){
  const size=view.layout==='media'?80:view.icon_size;
  const icon=svgNode('image',{href:'https://api.iconify.design/mdi/'+view.icon.slice(4)+'.svg?color=%23ffffff',x:120+(view.icon_x||0)-size/2,y:view.icon_y,width:size,height:size});svg.append(icon);
 }
 if(view.layout==='media'&&view.artwork){try{const url=new URL(view.artwork);if(['http:','https:'].includes(url.protocol))svg.append(svgNode('image',{href:url.href,x:material?0:70,y:material?0:18,width:material?240:100,height:material?240:100,preserveAspectRatio:material?'xMidYMid slice':'xMidYMid meet','clip-path':material?'url(#media-art-circle)':'none'}))}catch{}}
 const ringValue=view.layout==='media'?view.progress:view.value_ring;
 if(ringValue>=0){
  svg.append(svgNode('circle',{cx:120,cy:120,r:118,fill:'none',stroke:'#344653','stroke-width':4}));
  const ring=svgNode('circle',{cx:120,cy:120,r:118,fill:'none',stroke:view.layout==='light'?hex(view.accent):settings.media_color||hex(view.ring_color??0x62b0ff),'stroke-width':4,'stroke-linecap':'round',pathLength:1000,'stroke-dasharray':ringValue+' '+(1000-ringValue),transform:'rotate(-90 120 120)',class:'preview-ring','data-playing':String(view.layout==='media'&&!!view.playing),opacity:view.layout!=='media'||view.playing?1:.6});svg.append(ring);
 }
 if(view.layout==='light'&&view.selector_value>=0){
  const rgb=view.light_mode===2,start=rgb?0:135,sweep=rgb?360:270;
  const point=angle=>[120+114*Math.cos(angle*Math.PI/180),120+114*Math.sin(angle*Math.PI/180)];
  for(let i=0;i<36;i++){
   const a=point(start+i*sweep/36),b=point(start+(i+1)*sweep/36),t=i/35;
   const color=rgb?'hsl('+(i*10)+',100%,50%)':'rgb('+[220+(255-220)*t,235+(179-235)*t,255+(71-255)*t].map(Math.round).join(',')+')';
   svg.append(svgNode('path',{d:'M'+a.join(' ')+' A114 114 0 0 1 '+b.join(' '),fill:'none',stroke:color,'stroke-width':10}));
  }
  const p=point(start+sweep*view.selector_value/1000);svg.append(svgNode('circle',{cx:p[0],cy:p[1],r:7,fill:'#fff',stroke:'#111','stroke-width':2}));
 }
 if(view.layout==='media'&&view.overlay&&view.overlay_path){
  const paint=(kind,path)=>{const group=svgNode('g',{'data-transport-overlay':kind});group.append(svgNode('circle',{cx:120,cy:material?80:68,r:24,fill:'#000',opacity:.7}),svgNode('path',{d:path,transform:material?'translate(104 64)':'translate(104 52)',fill:'#fff'}));svg.append(group);return group};
  const group=paint(view.overlay,view.overlay_path);
  if(view.overlay!=='pause'&&view.overlay_ms>0)overlayTimer=setTimeout(()=>{if(!group.isConnected)return;group.remove();if(view.paused&&view.pause_path)paint('pause',view.pause_path)},view.overlay_ms);
 }
 if(view.layout==='carousel')for(const [i,item] of (view.navigator||[]).entries()){
  if(!item.visible)continue;
  const angle=(item.offset||0)*17*Math.PI/180,x=120+102*Math.sin(angle),y=120+102*Math.cos(angle);
  if(item.selected)svg.append(svgNode('circle',{cx:x,cy:y,r:12,fill:'#20384E'}));
  if(/^mdi:[a-z0-9-]+$/.test(item.icon||''))svg.append(svgNode('image',{href:'https://api.iconify.design/mdi/'+item.icon.slice(4)+'.svg?color='+encodeURIComponent(item.selected?'#62B0FF':'#ffffff'),x:x-9,y:y-9,width:18,height:18,opacity:item.selected?1:.55}));
 }
 for(const [i,original] of (view.lines||[]).entries()){const line=material?{...original,y:[36,184,136,160,206][i],size:i===1||i===4?14:original.size,width:[156,160,200,188,112][i]}:original;const name=i===4;text(name&&!slot.secondary?(slot.name||line.text):line.text,line.y,line.size,line.width,line.color,line.x||0,name&&view.layout!=='media',material&&i>0)}
 $('preview-status').textContent=view.available?'Live device view':'Device view · waiting for entity data';
}
async function refreshPreview(){if(previewBusy||busy||!initialized||document.hidden||$('entity-picker').open)return;previewBusy=true;lastPreviewAt=Date.now();try{const data=await rpc({op:'preview',entity:slots[active].entity});liveViews=Array.isArray(data.slots)?data.slots:[];drawPreview(slots[active])}catch{$('preview-status').textContent='Live preview unavailable. Check the knob connection.'}finally{previewBusy=false}}
function preview(){const s=slots[active],d=s.entity.split('.')[0];drawPreview(s);
 const rotates={light:'Adjust the selected light control',cover:'Browse; hold and rotate to adjust position',climate:'Adjust the selected setting; hold and turn to choose a setting',fan:'Adjust speed; hold and turn for presets, oscillation or direction',number:'Adjust value within minimum, maximum and step',input_number:'Adjust value within minimum, maximum and step',select:'Choose an option',input_select:'Choose an option',media_player:'Adjust volume; press + turn for next/previous track; hold 0.5s and release for playlists'};
 $('rotate-hint').textContent=s.gestures.cw||s.gestures.ccw||s.gestures.events==='1'?'Run configured gesture actions':s.entity?(rotates[d]||'No adjustment; hold to return'):'Browse your devices';
 const presses={light:'Toggle power',cover:'Use the cover’s normal controls',climate:'Cycle supported HVAC modes; confirm a previewed option',fan:'Toggle power; confirm a previewed option',select:'Confirm option',input_select:'Confirm option',number:'Value sent automatically',input_number:'Value sent automatically',scene:'Activate scene',button:'Press button',input_button:'Press button',media_player:'Play/pause when loaded; run the selected action when idle',script:'Run script',automation:'Use the automation’s normal controls',sensor:'Send sensor press event',binary_sensor:'Send sensor press event',weather:'Read only',timer:'Read only'};
 $('press-hint').textContent=d==='media_player'?('Playing/paused: play/pause. Idle: '+(s.action==='none'?'no action':s.action?(s.actionName||actionLabel(s.action)):'choose an automation or script')):!s.entity?'Open the selected device':nativePress(s.entity)?presses[d]:s.action==='none'?'No action':s.action?(s.actionName||actionLabel(s.action)):presses[d]||'Toggle power';
}
function iconButton(label,kind){
 const b=element('button','','icon-button');b.type='button';b.title=label;b.setAttribute('aria-label',label);
 const paths={up:'M12 19V5m-6 6 6-6 6 6',down:'M12 5v14m-6-6 6 6 6-6',remove:'m6 6 12 12M18 6 6 18'};
 const svg=svgNode('svg',{viewBox:'0 0 24 24','aria-hidden':'true',focusable:'false'});svg.append(svgNode('path',{d:paths[kind]}));b.append(svg);return b;
}
function markSlotChanges(text){
 persistDraft();const count=slots.filter((_,i)=>dirtySlot(i)).length;
 $('save').disabled=busy||!initialized||!dirtySlot(active);$('save-all').disabled=busy||!initialized||!count;$('discard').disabled=busy||!count;
 $('unsaved-count').textContent=count?count+' unsaved slot'+(count===1?'':'s'):'';message(text);
}
function shortPlaylistName(value){
 let out='';const encoder=new TextEncoder();for(const char of value){if(encoder.encode(out+char).length>48)break;out+=char}return out;
}
function renderEditorTabs(){
 const media=!!slots[active].entity;$('slot-tab-playlists').hidden=!media;
 if(slotTab==='playlists'&&!media)slotTab='display';
 for(const button of document.querySelectorAll('[data-slot-tab]')){
  const chosen=button.dataset.slotTab===slotTab;button.setAttribute('aria-selected',String(chosen));button.tabIndex=chosen?0:-1;button.disabled=busy;
  $('slot-panel-'+button.dataset.slotTab).hidden=!chosen;
 }
}
for(const button of document.querySelectorAll('[data-slot-tab]')){
 button.onclick=()=>{slotTab=button.dataset.slotTab;renderEditorTabs()};
 button.onkeydown=event=>{
  if(!['ArrowLeft','ArrowRight','Home','End'].includes(event.key))return;event.preventDefault();
  const tabs=[...document.querySelectorAll('[data-slot-tab]')].filter(b=>!b.hidden&&!b.disabled),index=tabs.indexOf(button);
  const next=event.key==='Home'?0:event.key==='End'?tabs.length-1:(index+(event.key==='ArrowRight'?1:-1)+tabs.length)%tabs.length;
  if(tabs[next]){slotTab=tabs[next].dataset.slotTab;renderEditorTabs();tabs[next].focus()}
 };
}
function renderPlaylists(){
 const s=slots[active];$('playlist-options').hidden=!s.entity;$('playlist-count').textContent=s.playlists.length+' of 8';
 $('playlist-entries').replaceChildren();
 if(!s.playlists.length)$('playlist-entries').append(element('p','Add a quick action, then choose the script or automation it runs.','empty'));
 s.playlists.forEach((entry,index)=>{
  const row=element('article','','playlist-row'),head=element('div','','playlist-row-head'),tools=element('div','','playlist-row-tools');
  row.setAttribute('aria-label','Quick action '+(index+1));head.append(element('span',String(index+1),'playlist-order'));
  for(const [label,delta,icon] of [['Move up',-1,'up'],['Move down',1,'down'],['Remove',0,'remove']]){
   const b=iconButton(label+' quick action '+(index+1),icon);if(!delta)b.classList.add('danger');
   b.disabled=busy||!initialized||(delta<0&&index===0)||(delta>0&&index===s.playlists.length-1);
   b.onclick=()=>{if(delta)[s.playlists[index],s.playlists[index+delta]]=[s.playlists[index+delta],s.playlists[index]];else s.playlists.splice(index,1);changed()};tools.append(b);
  }
  head.append(tools);row.append(head);
  const fields=element('div','','playlist-fields'),nameField=element('label','Display name','field'),name=element('input','');
  name.value=entry.name;name.maxLength=48;name.placeholder='Use the chosen action’s name';name.setAttribute('aria-label','Quick action '+(index+1)+' name');name.disabled=busy||!initialized;
  name.oninput=()=>{entry.name=name.value;markSlotChanges('Quick action changes not saved.')};nameField.append(name);
  const action=element('div','','playlist-action'),selected=ha.items.find(i=>i.entity===entry.action);
  action.append(element('span','Runs','field-caption'),element('strong',entry.action?(selected?.name||entry.action):'No action selected'));
  if(entry.action)action.append(element('small',entry.action));
  const choose=element('button',entry.action?'Change action':'Choose action');choose.type='button';choose.dataset.choosePlaylist=String(index);
  choose.setAttribute('aria-label','Choose action for quick action '+(index+1));choose.disabled=busy||!initialized;choose.onclick=()=>selectMode('playlist',index);action.append(choose);
  fields.append(nameField,action);row.append(fields);$('playlist-entries').append(row);
 });
 $('add-playlist').disabled=busy||!initialized||s.playlists.length>=8;
}
$('add-playlist').onclick=()=>selectMode('playlist',slots[active].playlists.length);
function isActionPicker(){return mode==='action'||mode==='playlist'||mode==='gesture'}
function selectedPickerEntity(){const s=slots[active];return mode==='timer'?'':mode==='gesture'?s.gestures[gestureTarget]:mode==='gestureFeedback'?s.gestures.feedback:mode==='playlist'?s.playlists[playlistTarget]?.action:mode==='secondary'?s.secondary:mode==='action'?s.action:s.entity}
function closePicker(){if($('entity-picker').open)$('entity-picker').close()}
$('close-picker').onclick=closePicker;
$('entity-picker').addEventListener('click',event=>{if(event.target!==$('entity-picker'))return;const r=event.target.getBoundingClientRect();if(event.clientX<r.left||event.clientX>r.right||event.clientY<r.top||event.clientY>r.bottom)closePicker()});
function slotIcon(slot){
 const holder=element('span','','slot-icon');holder.setAttribute('aria-hidden','true');
 const domain=slot.entity.split('.')[0];
 const paths={
  sensor:'M3 3v18h18v-2H5V3H3m4 12 4-4 4 3 5-7-2-1-4 5-3-3-5 5 1 2Z',
  media_player:'M3 4v14h7v2h4v-2h7V4H3m2 2h14v10H5V6m4 2v6l6-3-6-3Z',
  weather:'M6 10a6 6 0 0 1 11-3 5 5 0 0 1 0 10H6a4 4 0 0 1 0-8v1m0 2a2 2 0 0 0 0 4h11a3 3 0 0 0 0-6h-1l-1-2a4 4 0 0 0-7 3v1H6Z',
  climate:'M10 3a3 3 0 0 1 6 0v10a5 5 0 1 1-6 0V3m2 0v11l-1 1a3 3 0 1 0 4 0l-1-1V3a1 1 0 0 0-2 0Z',
  timer:'M9 1h6v2H9V1m3 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18m0 2a7 7 0 1 1 0 14 7 7 0 0 1 0-14m-1 2h2v6h-2V8Z'
 };
 const fallback=svgNode('svg',{viewBox:'0 0 24 24',focusable:'false'});
 fallback.append(svgNode('path',{d:paths[domain]||'M4 4h6v6H4V4m10 0h6v6h-6V4M4 14h6v6H4v-6m10 0h6v6h-6v-6Z'}));holder.append(fallback);
 const defaults={sensor:'chart-line',binary_sensor:'checkbox-marked-circle-outline',media_player:'music-note',weather:'weather-partly-cloudy',climate:'thermostat',timer:'timer-outline',light:'lightbulb',switch:'toggle-switch',cover:'window-shutter',fan:'fan',script:'script-text',automation:'robot',number:'numeric',input_number:'numeric',select:'format-list-bulleted',input_select:'format-list-bulleted',button:'gesture-tap-button',input_button:'gesture-tap-button',scene:'palette'};
 const icon=slot.icon||ha.items.find(item=>item.entity===slot.entity)?.icon||'mdi:'+(defaults[domain]||'view-grid-outline');
 if(slot.entity && /^mdi:[a-z0-9-]{1,76}$/.test(icon)){
  const img=document.createElement('img');img.alt='';img.width=20;img.height=20;img.hidden=true;img.decoding='async';
  img.onload=()=>{fallback.style.display='none';img.hidden=false};img.onerror=()=>img.remove();
  img.src='https://api.iconify.design/mdi/'+icon.slice(4)+'.svg?color=%2394a3b8';holder.append(img);
 }
 return holder;
}
// Timers section: slots kept off the carousel (timerHidden) and the Room
// Companion integration's timer feeds, which sync with its "Timer feeds" option
// through room_companion.set_timer_feeds (saved in Home Assistant at once).
function isTimerSlot(s){return !!s&&!!s.entity&&s.timerHidden==='1'}
let timerFeeds={known:false,sources:[],max:4,error:''},feedBusy=false;
const entityName=e=>ha.items.find(i=>i.entity===e)?.name||e;
// The feed sensor behind a catalogue item, else '': a Zero profile (timers +
// count attributes), a voice satellite's *_timer_feed, any JSON {"timers":[…]}
// state, or the integration's countdown of one of them (its feed_source).
function feedSource(item){
 if(!item||!/^sensor\./.test(item.entity))return '';
 const a=item.attributes||{};
 if(typeof a.feed_source==='string'&&/^sensor\.[a-z0-9_]+$/.test(a.feed_source))return a.feed_source;
 if(/_countdown$/.test(item.entity)&&Array.isArray(a.timers))return '';  // An older integration's countdown: source unknown.
 if(/_timer_feed$/.test(item.entity))return item.entity;
 if(Array.isArray(a.timers)&&typeof a.count==='number')return item.entity;
 try{const v=JSON.parse(item.state);if(v&&typeof v==='object'&&Array.isArray(v.timers))return item.entity}catch{}
 return '';
}
// Drops slot i; the list keeps its length with an empty slot at the end (the
// saved empty one, so it is not marked unsaved).
function dropSlot(i){slots.splice(i,1);const last=saved[slots.length];slots.push(last&&!last.entity?copy(last):empty())}
// Removes a slot and moves the later ones up, so no gap is left on the knob.
function removeSlotAt(i){
 if(busy||i<0||i>=MAX_SLOTS)return;
 dropSlot(i);visibleSlots=Math.max(1,visibleSlots-1);
 if(active>i||active>=visibleSlots)active=Math.max(0,active-1);
 if(isTimerSlot(slots[active]))active=Math.max(0,slots.findIndex(s=>!isTimerSlot(s)));
 slotTab='display';playlistTarget=-1;changed();search();refreshPreview();
}
// Timers registered before the sync existed: once Home Assistant's entity list
// is loaded and nothing is unsaved, feeds move to the integration and their
// slots are removed from the knob.
const moved=new Set();
async function migrateTimers(){
 if(!timerFeeds.known||feedBusy||busy||!initialized||editTarget||!ha.ready||hasChanges())return;
 const moves=[];
 for(const [i,s] of slots.entries()){
  if(!isTimerSlot(s)||moved.has(s.entity))continue;
  const src=feedSource(ha.items.find(item=>item.entity===s.entity));if(src)moves.push({entity:s.entity,src});
 }
 if(!moves.length)return;
 for(const m of moves)moved.add(m.entity);
 for(const src of new Set(moves.map(m=>m.src)))if(!timerFeeds.sources.includes(src))await changeFeed('add',src,true);
 const done=moves.filter(m=>timerFeeds.sources.includes(m.src));
 if(!done.length||hasChanges())return;
 for(const m of done){const i=slots.findIndex(s=>s.entity===m.entity&&isTimerSlot(s));if(i>=0){dropSlot(i);visibleSlots=Math.max(1,visibleSlots-1);if(active>i)active--}}
 changed();
 await saveSlots(slots.map((_,i)=>i).filter(i=>dirtySlot(i)));
 message('Moved '+done.length+' registered timer'+(done.length===1?'':'s')+' to the Room Companion timer feeds.');
}
function removeIcon(label){const b=element('button','');b.type='button';b.className='icon-button';b.title=label;b.setAttribute('aria-label',label);const svg=svgNode('svg',{viewBox:'0 0 24 24','aria-hidden':'true'});svg.append(svgNode('path',{d:'m6 6 12 12M18 6 6 18'}));b.append(svg);return b}
function renderTimers(){
 const rows=slots.map((s,i)=>[s,i]).filter(([s])=>isTimerSlot(s)).map(([s,i])=>{
  const li=element('li',''),b=element('button','');b.type='button';const text=element('span','');text.append(element('span',s.name||s.entity),element('small',s.entity));b.append(slotIcon(s),text);
  if(dirtySlot(i))b.append(element('span','●','dirty-dot'));b.setAttribute('aria-current',String(i===active));b.disabled=busy;
  b.onclick=()=>{active=i;slotTab='display';playlistTarget=-1;render();search();refreshPreview()};
  const rm=removeIcon('Remove timer '+(s.name||s.entity));rm.dataset.timer=s.entity;rm.disabled=busy||!initialized;rm.onclick=()=>removeTimer(i);li.append(b,rm);return li});
 const feeds=timerFeeds.sources.map(f=>{
  const li=element('li',''),b=element('button','');b.type='button';const text=element('span','');text.append(element('span',entityName(f)),element('small','Home Assistant feed · '+f));b.append(slotIcon({entity:f,icon:'mdi:timer-sync-outline'}),text);b.setAttribute('aria-current','false');
  b.onclick=()=>message('A timer feed of the Room Companion integration. Its timers show on the timer screen; removing it here also removes it there.');
  const rm=removeIcon('Remove timer feed '+entityName(f));rm.dataset.feed=f;rm.disabled=feedBusy;rm.onclick=()=>changeFeed('remove',f);li.append(b,rm);return li});
 $('timer-list').replaceChildren(...rows,...feeds);
 $('add-timer').disabled=busy||!initialized||feedBusy;
}
function removeTimer(i){if(busy||!isTimerSlot(slots[i]))return;const name=slots[i].name||slots[i].entity;removeSlotAt(i);message(name+' removed from Timers. Save all to apply.')}
function addTimer(item){
 if(!item||!/^(timer|sensor)\./.test(item.entity))return;
 const src=feedSource(item);if(src){if(timerFeeds.sources.includes(src))message(entityName(src)+' is already a timer feed.');else changeFeed('add',src);return}
 let i=slots.findIndex(s=>s.entity===item.entity);
 if(i>=0&&isTimerSlot(slots[i])){active=i;render();message((slots[i].name||item.entity)+' is already in Timers.');return}
 if(i>=0){slots[i].timerHidden='1';message((slots[i].name||item.entity)+' moved from the carousel to Timers. Save to apply.')}
 else{const last=slots.reduce((n,x,k)=>x.entity?k+1:n,0);i=slots.findIndex((x,k)=>!x.entity&&k>=last);if(i<0)i=slots.findIndex(x=>!x.entity);if(i<0){message('Every slot is in use. Remove one first.',true);return}
  slots[i]={...empty(),entity:item.entity,name:item.name||item.entity,area:item.area||'',icon:item.icon||'',iconOverride:item.iconOverride||'0',timerHidden:'1'};}
 active=i;slotTab='display';changed();refreshPreview();
}
async function loadFeeds(){
 try{const r=await rpc({op:'timer_feeds'});timerFeeds={known:!!r.known,sources:Array.isArray(r.sources)?r.sources.filter(x=>typeof x==='string'):[],max:Number(r.max)||4,error:r.error||''}}catch{}
 renderTimers();
 if(!feedBusy)void migrateTimers();
}
async function changeFeed(action,entity,quiet=false){
 const want=action==='add';feedBusy=true;renderTimers();
 try{
  await rpc({op:'timer_feeds_set',action,entity});
  message((want?'Adding ':'Removing ')+entityName(entity)+(want?' to':' from')+' the Room Companion timer feeds…');
  for(const wait of [1000,2000,3000,4000]){await new Promise(r=>setTimeout(r,wait));await loadFeeds();if(timerFeeds.error||timerFeeds.sources.includes(entity)===want)break}
  if(!quiet||timerFeeds.error)message(timerFeeds.error||(timerFeeds.sources.includes(entity)===want?entityName(entity)+(want?' is now a timer feed in Home Assistant.':' is no longer a timer feed.'):'Home Assistant has not confirmed the change yet.'),!!timerFeeds.error);
 }catch(error){message(error.message,true)}
 finally{feedBusy=false;renderTimers()}
}
function render(){
 const icon=slots[active].icon;$('icon-hint').textContent=!slots[active].entity?'':icon?'Home Assistant icon: '+icon:'Using the entity default. Sign in and refresh the entity list to sync Home Assistant icons.';
 visibleSlots=Math.max(visibleSlots,active+1,slots.reduce((last,s,i)=>s.entity?i+1:last,1));
 $('add-slot').disabled=busy||!initialized||visibleSlots>=MAX_SLOTS;
 $('slot-capacity').textContent=slots.filter(s=>s.entity).length+' configured · up to '+MAX_SLOTS;
 $('slots').replaceChildren(...slots.slice(0,visibleSlots).map((s,i)=>{if(isTimerSlot(s))return null;const b=element('button','');b.append(element('b',String(i+1)),slotIcon(s),element('span',s.name||s.entity||'Empty slot'));b.title=s.name||s.entity||'Empty slot';if(dirtySlot(i))b.append(element('span','●','dirty-dot'));b.setAttribute('aria-label','Slot '+(i+1)+': '+(s.name||s.entity||'Empty')+(dirtySlot(i)?', unsaved':''));b.setAttribute('aria-current',String(i===active));b.disabled=busy;b.onclick=()=>{active=i;slotTab='display';playlistTarget=-1;render();search();refreshPreview()};return b}).filter(Boolean));
 renderTimers();
 const s=slots[active],restricted=nativePress(s.entity),count=slots.filter((_,i)=>dirtySlot(i)).length;
 $('slot-title').textContent=(isTimerSlot(slots[active])?'Timer · '+(slots[active].name||slots[active].entity):'Slot '+(active+1))+(editTarget?' · '+editTarget.name:'');$('unsaved-count').textContent=count?count+' unsaved slot'+(count===1?'':'s'):'';
 $('action-binding').querySelector('h3').textContent=s.entity.startsWith('media_player.')?'When idle':'When pressed';
 renderEditorTabs();renderPlaylists();renderGestures();renderPresetCard();
 const switchPower=s.entity.startsWith('switch.');$('sensor-options').hidden=!(s.entity.startsWith('sensor.')||switchPower);$('secondary-heading').textContent=switchPower?'Power & energy':'Secondary reading';$('choose-secondary').textContent=switchPower?'Choose power or energy sensor':'Choose secondary entity';$('secondary-help').textContent=switchPower?'Choose a power sensor in W or energy sensor in kWh. Its reading appears beside On/Off on the main view; opening the switch shows its 12-hour graph.':'Replaces the sensor name below the value. Use {value}, {unit}, {relative}, {time}, {date}, or {datetime}.';$('sensor-presentation').closest('label').hidden=switchPower;$('secondary-text').closest('label').hidden=switchPower;$('secondary-entity').value=s.secondary;$('secondary-text').value=s.secondaryText;$('sensor-presentation').value=s.sensorGraph;
 $('entity-name').textContent=s.name||s.entity||'Empty slot';$('entity-id').textContent=s.entity;$('display-name').value=s.name;
 $('action-name').textContent=s.actionName||actionLabel(s.action);$('action-id').textContent=s.action&&s.action!=='none'?s.action:s.action==='none'?'Ignore a short press':'Use the entity’s normal controls';
 if(s.entity)$('action-id').textContent=s.action==='open_playlists'?(s.playlists.length?'Open the quick actions list':'Add entries in the Quick actions tab first'):s.action&&s.action!=='none'?s.action:s.action==='none'?'Do nothing when idle':'Choose an automation or script to run when nothing is playing';
 if(restricted&&s.action)$('action-id').textContent='This saved action is not used by the device. Clear it with Default.';
 $('open-playlists').hidden=!s.entity;$('open-playlists').disabled=busy||!s.entity;
 $('gesture-pressResponses').disabled=busy||restricted||!/^(script|automation)\./.test(s.action);
 $('action-limit').hidden=!restricted;$('choose-action').disabled=busy||restricted||!s.entity;$('none').disabled=busy||restricted||!s.entity;$('default').disabled=busy||!s.entity;
 $('save').disabled=busy||!initialized||!dirtySlot(active);$('save-all').disabled=busy||!initialized||!count;$('discard').disabled=busy||!count;
 $('move-up').disabled=busy||active===0||isTimerSlot(s);$('move-down').disabled=busy||active===MAX_SLOTS-1||isTimerSlot(s);$('duplicate').disabled=busy||!s.entity||!slots.some(s=>!s.entity);$('remove-slot').disabled=busy||!initialized||(!s.entity&&active>=slots.reduce((last,x,i)=>x.entity?i+1:last,0));
 for(const id of ['add-timer','choose-secondary','secondary-entity','secondary-text','sensor-presentation','choose-entity','clear','display-name','import','export','ha-connect','ha-disconnect','discard-settings'])$(id).disabled=busy||!initialized;
 $('save-settings').disabled=busy||!initialized||!dirtySettings();
 $('display-binding').classList.toggle('active',slotTab==='display');$('action-binding').classList.toggle('active',slotTab==='action');$('action-hint').hidden=!isActionPicker();$('search-title').textContent=isActionPicker()?'Automations & scripts':mode==='timer'?'Timers and timer sensors':mode==='secondary'?'Secondary entities':'Available entities';$('picker-title').textContent=mode==='timer'?'Choose a timer':mode==='gesture'?'Choose a gesture action':mode==='gestureFeedback'?'Choose a feedback entity':mode==='playlist'?'Choose a quick action':mode==='action'?'Choose a press action':mode==='secondary'?'Choose a secondary entity':'Choose a display entity';$('picker-context').textContent=mode==='timer'?'Timers section':mode==='playlist'?(slots[active].playlists[playlistTarget]?.name||'Playlist '+(playlistTarget+1)):slots[active].name||'Slot '+(active+1);
 $('filters').replaceChildren(...(isActionPicker()?[['actions','All actions'],['automation','Automations'],['script','Scripts']]:domains).map(([value,title])=>{const b=element('button',title);b.setAttribute('aria-pressed',String(value===domain));b.onclick=()=>{domain=value;render();search()};return b}));preview();
}
function changed(){if(recovery){recovery=null;$('draft-notice').hidden=true}persistDraft();render();message('Changes not saved. Review and save when ready.')}
function selectMode(value,index=-1){
 if(busy||!initialized)return;mode=value;playlistTarget=value==='playlist'?index:-1;domain=isActionPicker()?'actions':'';
 $('search').value='';$('room').value='';render();search();
 if(!$('entity-picker').open)$('entity-picker').showModal();$('search').focus();
}
function choose(item){
 if(busy)return;
 if(mode==='timer'){closePicker();mode='entity';addTimer(item);search();return}
 const s=slots[active];
 if(isActionPicker()&&!/^(automation|script)\./.test(item.entity))return;
 const target=playlistTarget,chosenMode=mode;
 if(mode==='gesture')s.gestures[gestureTarget]=item.entity;
 else if(mode==='gestureFeedback')s.gestures.feedback=item.entity;
 else if(mode==='playlist'){
  if(target<0||target>s.playlists.length||target>=8)return;
  if(target===s.playlists.length)s.playlists.push({name:'',action:''});
  const entry=s.playlists[target],old=ha.items.find(i=>i.entity===entry.action);
  if(!entry.name.trim()||entry.name===shortPlaylistName(old?.name||entry.action))entry.name=shortPlaylistName(item.name||item.entity);
  entry.action=item.entity;slotTab='playlists';
 }else if(mode==='secondary'){s.secondary=item.entity;if(s.entity.startsWith('switch.'))s.sensorGraph='1';}
 else if(mode==='entity'){
  if(s.entity!==item.entity){s.action='';s.actionName='';s.secondary='';s.secondaryText='{value}';s.sensorGraph='0';s.timerHidden='0';s.gestures=emptyGestures();s.playlists=[];s.typeOption=''}
  Object.assign(s,{entity:item.entity,name:item.name||item.entity,area:item.area||'',icon:item.icon||'',iconOverride:item.iconOverride||'0'});slotTab='display';
 }else{if(!s.entity||nativePress(s.entity))return;s.action=item.entity;s.actionName=item.name||actionLabel(item.entity)}
 closePicker();mode='entity';playlistTarget=-1;changed();search();
 if(chosenMode==='playlist')document.querySelector('[data-choose-playlist="'+target+'"]')?.focus();
 else if(chosenMode==='gesture'||chosenMode==='gestureFeedback')document.querySelector('[data-gesture-choose="'+(chosenMode==='gestureFeedback'?'feedback':gestureTarget)+'"]')?.focus();
 else $(chosenMode==='action'?'choose-action':chosenMode==='secondary'?'choose-secondary':'choose-entity').focus();
}
function isManualEntity(value){return /^[a-z0-9_]+\.[a-z0-9_]+$/.test(value)&&value.length<=128&&/^(sensor|binary_sensor|light|switch|climate|media_player|timer|weather|cover|automation|script|fan|number|input_number|select|input_select|scene|button|input_button|siren|event)\./.test(value)&&mode!=='playlist'&&(!isActionPicker()||/^(automation|script)\./.test(value))&&(mode!=='timer'||/^(timer|sensor)\./.test(value))}
function search(append=false){const mine=++revision,offset=append?next:0,query=$('search').value.trim();if(!append)$('results').replaceChildren();$('manual').replaceChildren();$('more').hidden=true;
 const available=isActionPicker()?ha.items.filter(i=>/^(automation|script)\./.test(i.entity)):mode==='timer'?ha.items.filter(i=>/^(timer|sensor)\./.test(i.entity)):mode==='secondary'&&slots[active].entity.startsWith('switch.')?ha.items.filter(i=>i.entity.startsWith('sensor.')&&(i.unit===undefined||['W','kWh'].includes(i.unit))):ha.items;const items=$('room').value?available.filter(i=>i.area===$('room').value):available,data=OnxHA.search(items,query,domain,offset);if(mine!==revision)return;$('count').textContent=data.total+' matches';
 if(!data.items.length&&!append){$('results').append(element('p',ha.ready?'No matches. Try another name, room, or entity type.':mode==='playlist'?'Sign in on the Home Assistant page to choose a script or automation.':'Sign in on the Home Assistant page to browse entities, or enter a full entity ID.','empty'));if(!ha.ready){const b=element('button','Open Home Assistant setup');b.onclick=()=>{closePicker();page('connection')};$('results').append(b)}}
 for(const item of data.items){const row=element('button','','result'),text=element('span','');text.append(element('strong',item.name||item.entity),element('small',item.entity));row.append(text,element('em',item.area||item.entity.split('.')[0]));row.classList.toggle('selected',selectedPickerEntity()===item.entity);row.disabled=busy||(mode==='action'&&(!slots[active].entity||nativePress(slots[active].entity)));row.onclick=()=>choose(item);$('results').append(row)}
 next=data.next;$('more').hidden=next<0;if(isManualEntity(query)&&!ha.items.some(i=>i.entity===query)){const b=element('button','Use entity ID: '+query);b.disabled=busy;b.onclick=()=>choose({entity:query,name:query});$('manual').append(b)}
}

// Searchable select (shadcn-style combobox). The hidden <select> keeps the value.
function combo(select){
 const box=select.parentElement;if(box.dataset.ready){comboLabel(select);return}box.dataset.ready='1';
 const trigger=element('button','');trigger.type='button';trigger.className='combo-trigger';trigger.setAttribute('aria-haspopup','listbox');trigger.setAttribute('aria-labelledby',select.getAttribute('aria-labelledby'));trigger.append(element('span',''));
 const pop=element('div','','combo-pop');pop.hidden=true;const input=element('input','');input.className='combo-search';input.placeholder='Search sensors…';input.setAttribute('aria-label','Search');const list=element('ul','','combo-list');list.setAttribute('role','listbox');pop.append(input,list);box.append(trigger,pop);
 let shown=[],hl=0;
 const close=()=>{pop.hidden=true;trigger.setAttribute('aria-expanded','false')};
 const pick=o=>{select.value=o.value;comboLabel(select);close();trigger.focus();select.dispatchEvent(new Event('input',{bubbles:true}))};
 const draw=()=>{const q=input.value.trim().toLowerCase();shown=[...select.options].filter(o=>!q||(o.textContent+' '+o.value).toLowerCase().includes(q)).slice(0,200);hl=Math.min(hl,Math.max(0,shown.length-1));list.replaceChildren(...shown.map((o,i)=>{const [name,id]=o.textContent.split(' · ');const li=element('li',name);li.setAttribute('role','option');li.setAttribute('aria-selected',String(o.value===select.value));if(i===hl)li.classList.add('hl');if(id)li.append(element('small',id));li.onmousedown=e=>{e.preventDefault();pick(o)};return li}));if(!shown.length)list.append(element('li','No sensors found.','combo-empty'));list.querySelector('.hl')?.scrollIntoView({block:'nearest'})};
 trigger.onclick=()=>{if(!pop.hidden){close();return}document.querySelectorAll('.combo-pop').forEach(p=>p.hidden=true);pop.hidden=false;trigger.setAttribute('aria-expanded','true');input.value='';hl=Math.max(0,[...select.options].findIndex(o=>o.value===select.value));draw();input.focus()};
 input.oninput=()=>{hl=0;draw()};
 input.onkeydown=e=>{if(e.key==='ArrowDown'||e.key==='ArrowUp'){e.preventDefault();hl=Math.max(0,Math.min(shown.length-1,hl+(e.key==='ArrowDown'?1:-1)));draw()}else if(e.key==='Enter'){e.preventDefault();if(shown[hl])pick(shown[hl])}else if(e.key==='Escape'){e.preventDefault();close();trigger.focus()}};
 input.onblur=()=>setTimeout(()=>{if(!box.contains(document.activeElement))close()},100);
 comboLabel(select);
}
function comboLabel(select){const t=select.parentElement.querySelector('.combo-trigger span');if(t){const o=select.selectedOptions[0];t.textContent=o?o.textContent.split(' · ')[0]:'Choose a sensor';t.title=o?.value||''}const b=select.parentElement.querySelector('.combo-trigger');if(b)b.disabled=select.disabled}
function weatherOptions(){const value=settings.weather||'',items=ha.items.filter(i=>i.entity.startsWith('weather.'));if(value&&!items.some(i=>i.entity===value))items.push({entity:value,name:value});$('standby-weather').replaceChildren(...[{entity:'',name:'None'},...items].map(item=>{const o=element('option',item.name||item.entity);o.value=item.entity;return o}));$('standby-weather').value=value;for(const [id,key,cls] of [['clock-temperature','clock_temperature','temperature'],['clock-humidity','clock_humidity','humidity']]){const current=settings[key]||'',sensors=ha.items.filter(i=>i.entity.startsWith('sensor.')).sort((a,b)=>(a.name||a.entity).localeCompare(b.name||b.entity));if(current&&!sensors.some(i=>i.entity===current))sensors.unshift({entity:current,name:current});$(id).replaceChildren(...[{entity:'',name:'Weather '+cls+' (default)'},...sensors].map(item=>{const o=element('option',item.name&&item.name!==item.entity?item.name+' · '+item.entity:item.entity||item.name);o.value=item.entity;return o}));$(id).value=current;combo($(id))}}
function colorPicker(){const color=settings.media_color||'#62B0FF';$('media-color').value=color;$('color-value').textContent=color;$('ring-sample').style.setProperty('--ring-color',color);document.querySelectorAll('[data-ring-color]').forEach(button=>button.setAttribute('aria-pressed',String(button.dataset.ringColor===color)))}
function sleepFields(){for(const key of ['sleep-start','sleep-end','sleep-timeout'])$(key).disabled=settings.sleep_enabled!=='1'}
function settingsForm(){colorPicker();$('clock-seconds-ring').checked=settings.clock_seconds_ring==='1';$('hold-cue').checked=settings.hold_cue!=='0';$('media-clock').checked=settings.media_clock!=='0';$('assist-close').value=settings.assist_close||'4';$('assist-countdown').checked=settings.assist_countdown!=='0';$('notifications-cover-timers').checked=settings.notifications_cover_timers!=='0';$('orientation').value=settings.orientation||'0';$('fine-angle').value=settings.fine_angle||'0';$('media-view').value=settings.media_view||'classic';$('date-format').value=settings.date_format||'dd-mm';$('hour-format').value=settings.hour_format||'24';$('show-ampm').checked=settings.show_ampm!=='0';$('show-ampm').disabled=settings.hour_format!=='12';$('standby-scope').value=settings.standby_scope||'main';$('idle-view').value=settings.idle_view||'clock';for(const key of ['brightness','standby','sensitivity'])$(key).value=settings[key];$('sleep-enabled').checked=settings.sleep_enabled==='1';$('sleep-start').value=settings.sleep_start;$('sleep-end').value=settings.sleep_end;$('sleep-timeout').value=settings.sleep_timeout;sleepFields();weatherOptions()}
function roomOptions(){const value=$('room').value;$('room').replaceChildren(...['',...new Set(ha.items.map(i=>i.area).filter(Boolean).sort())].map(room=>{const o=element('option',room||'All rooms');o.value=room;return o}));$('room').value=value;if(!$('room').value)$('room').value=''}
function validatePlaylists(entries,entity){
 if(!Array.isArray(entries)||entries.length>8||entries.length&&!entity)throw Error('Quick actions need an entity and allow at most eight entries.');
 return entries.map(entry=>{if(!entry||typeof entry.name!=='string'||!entry.name.trim()||/[\r\n]/.test(entry.name)||new TextEncoder().encode(entry.name).length>48||typeof entry.action!=='string'||entry.action.length>128||!/^(automation|script)\.[a-z0-9_]+$/.test(entry.action))throw Error('Each quick action needs a name (up to 48 UTF-8 bytes) and a script or automation entity ID.');return {name:entry.name,action:entry.action}});
}
function validateGestures(input){
 const value={...emptyGestures(),...(input||{})},result={};
 for(const key of ['cw','ccw','holdCw','holdCcw']){const action=value[key];if(typeof action!=='string'||action.length>128||action&&!/^(none|(?:automation|script)\.[a-z0-9_]+)$/.test(action))throw Error('Choose a script, automation, Default or No action for each gesture.');result[key]=action}
 if(typeof value.feedback!=='string'||value.feedback.length>128||value.feedback&&!/^[a-z_]+\.[a-z0-9_]+$/.test(value.feedback))throw Error('Choose a valid feedback entity.');result.feedback=value.feedback;
 for(const key of ['popup','responses','events','pressResponses']){if(!['0','1'].includes(value[key]))throw Error('Invalid gesture feedback option.');result[key]=value[key]}
 if(typeof value.step!=='string'||!/^\d{1,3}$/.test(value.step)||+value.step<1||+value.step>100)throw Error('Gesture step must be 1–100.');result.step=value.step;return result;
}
function renderGestures(){
 const gesture=slots[active].gestures;
 for(const key of ['cw','ccw','holdCw','holdCcw']){
  $('gesture-'+key).value=gesture[key];$('gesture-'+key).disabled=busy||!initialized||!slots[active].entity;
 }
 $('gesture-feedback').value=gesture.feedback;$('gesture-step').value=gesture.step;
 for(const key of ['popup','responses','events','pressResponses'])$('gesture-'+key).checked=gesture[key]==='1';
 for(const node of document.querySelectorAll('[data-gesture-choose],[data-gesture-reset],#gesture-feedback,#gesture-step,#gesture-popup,#gesture-responses,#gesture-pressResponses,#gesture-events'))node.disabled=busy||!initialized||!slots[active].entity;
}
for(const key of ['cw','ccw','holdCw','holdCcw']){
 $('gesture-'+key).onchange=()=>{slots[active].gestures[key]=$('gesture-'+key).value.trim();changed()};
}
for(const button of document.querySelectorAll('[data-gesture-choose]'))button.onclick=()=>{gestureTarget=button.dataset.gestureChoose;selectMode(gestureTarget==='feedback'?'gestureFeedback':'gesture')};
for(const button of document.querySelectorAll('[data-gesture-reset]'))button.onclick=()=>{slots[active].gestures[button.dataset.gestureReset]='';changed()};
$('gesture-feedback').onchange=()=>{slots[active].gestures.feedback=$('gesture-feedback').value.trim();changed()};
$('gesture-step').onchange=()=>{slots[active].gestures.step=$('gesture-step').value;changed()};
for(const key of ['popup','responses','events','pressResponses'])$('gesture-'+key).onchange=()=>{slots[active].gestures[key]=$('gesture-'+key).checked?'1':'0';changed()};
function validateSlots(input){if(!Array.isArray(input)||input.length<1||input.length>MAX_SLOTS)throw Error('A configuration must contain between 1 and '+MAX_SLOTS+' slots.');input=[...input,...Array.from({length:MAX_SLOTS-input.length},empty)];return input.map(s=>{if(!s||typeof s!=='object')throw Error('Invalid slot in configuration.');const result=empty();for(const key of Object.keys(result)){if(key==='playlists'||key==='gestures')continue;const value=s[key]??(['iconOverride','sensorGraph','timerHidden'].includes(key)?'0':key==='secondaryText'?'{value}':'');if(typeof value!=='string'||value.length>(['entity','action','secondary'].includes(key)?128:key==='secondaryText'?160:key==='typeOption'?32:192)||new TextEncoder().encode(value).length>(['entity','action','secondary'].includes(key)?128:key==='secondaryText'?160:key==='typeOption'?32:192))throw Error('Invalid or oversized slot field: '+key);result[key]=value}if(!['0','1'].includes(result.timerHidden))throw Error('Invalid timer visibility.');result.gestures=validateGestures(s.gestures);if(result.entity.startsWith('switch.')&&result.secondary){const reading=ha.items.find(i=>i.entity===result.secondary);if(!result.secondary.startsWith('sensor.')||reading?.unit&&!['W','kWh'].includes(reading.unit))throw Error('Choose a power sensor in W or energy sensor in kWh.');result.sensorGraph='1';}result.playlists=validatePlaylists(s.playlists??[],result.entity);if(result.secondary&&!/^[a-z_]+\.[a-z0-9_]+$/.test(result.secondary)||!['0','1'].includes(result.sensorGraph))throw Error('Choose a valid secondary entity and sensor display.');if(result.icon&&!/^mdi:[a-z0-9-]{1,76}$/.test(result.icon)||!['0','1'].includes(result.iconOverride))throw Error('Invalid entity icon.');if(result.entity&&!isSupported(result.entity))throw Error('Unsupported entity: '+result.entity);if(result.action&&!(result.action==='open_playlists'&&result.entity)&&!/^(none|(?:automation|script)\.[a-z0-9_]+)$/.test(result.action))throw Error('Unsupported press action.');if(!result.entity&&result.action)throw Error('An empty slot cannot have a press action.');if(result.typeOption&&!choices(result).includes(result.typeOption))throw Error('Display type does not match its entity.');return result})}
function isSupported(value){return /^\[Local\] HMI IO(10|11|17|18)$/.test(value)||/^(sensor|binary_sensor|light|switch|climate|media_player|timer|weather|cover|automation|script|fan|number|input_number|select|input_select|scene|button|input_button|siren|event)\.[a-z0-9_]+$/.test(value)}
function validateSettings(value){if(!value||typeof value!=='object')throw Error('Device settings are missing.');value={clock_seconds_ring:'0',hold_cue:'1',media_clock:'1',assist_close:'4',assist_countdown:'1',clock_temperature:'',clock_humidity:'',notifications_cover_timers:'1',orientation:'0',fine_angle:'0',media_view:'classic',idle_view:'clock',media_color:'#62B0FF',standby_scope:'main',date_format:'dd-mm',hour_format:'24',show_ampm:'1',...value};const result={};for(const key of ['clock_seconds_ring','hold_cue','media_clock','assist_close','assist_countdown','clock_temperature','clock_humidity','notifications_cover_timers','orientation','fine_angle','media_view','idle_view','show_ampm','date_format','hour_format','media_color','standby_scope','brightness','standby','sensitivity','sleep_enabled','sleep_start','sleep_end','sleep_timeout','weather']){if(typeof value[key]!=='string')throw Error('Invalid device setting: '+key);result[key]=value[key]}if(!['0','1'].includes(result.clock_seconds_ring))throw Error('Choose a valid clock seconds option.');if(!['0','1'].includes(result.assist_countdown))throw Error('Choose a valid Assist countdown option.');if(!/^\d{1,2}$/.test(result.assist_close)||+result.assist_close<1||+result.assist_close>30)throw Error('Keep the Assist reply on screen for 1 to 30 seconds.');if(!['0','1'].includes(result.notifications_cover_timers))throw Error('Choose a valid notification priority.');if(!/^-?\d{1,2}$/.test(result.fine_angle)||Math.abs(+result.fine_angle)>25)throw Error('Choose a fine rotation from −25° to +25°.');if(!['0','90','180','270'].includes(result.orientation))throw Error('Choose a hardware display orientation.');if(!['classic','material'].includes(result.media_view))throw Error('Choose a valid media player view.');if(!['clock','media'].includes(result.idle_view))throw Error('Choose a valid idle screen.');if(!/^#[0-9a-f]{6}$/i.test(result.media_color)||!['main','all','never'].includes(result.standby_scope))throw Error('Choose a valid progress color and weather timeout behavior.');if(!['0','1'].includes(result.show_ampm)||!['dd-mm','mm-dd','yyyy-mm-dd','dd-mmm','mmm-dd','yyyy-mmm-dd','dd/mm/yyyy'].includes(result.date_format)||!['12','24'].includes(result.hour_format))throw Error('Choose a valid date and clock format.');result.media_color=result.media_color.toUpperCase();for(const [key,min,max] of [['brightness',10,100],['standby',1,900],['sleep_timeout',1,3600]])if(!/^\d+$/.test(result[key])||+result[key]<min||+result[key]>max)throw Error('Invalid value for '+key);if(!['1','2','4'].includes(result.sensitivity)||!['0','1'].includes(result.sleep_enabled)||!/^([01]\d|2[0-3]):[0-5]\d$/.test(result.sleep_start)||!/^([01]\d|2[0-3]):[0-5]\d$/.test(result.sleep_end)||result.weather&&!/^weather\.[a-z0-9_]+$/.test(result.weather)||!['0','1'].includes(result.hold_cue)||!['0','1'].includes(result.media_clock)||[result.clock_temperature,result.clock_humidity].some(v=>v&&!/^sensor\.[a-z0-9_]+$/.test(v)))throw Error('Invalid sleep, sensitivity, or weather setting.');return result}
function validateDocument(value){if(![1,2].includes(value?.schema))throw Error('Unsupported configuration version.');return {slots:validateSlots(value.slots),settings:validateSettings(value.settings)}}
async function saveSlots(indices){if(busy||!initialized)return;busy=true;render();search();let completed=0;const pendingPreset=new Map();try{for(const i of indices){const snapshot=copy(slots[i]),item=ha.items.find(item=>item.entity===snapshot.entity);if(item&&Object.hasOwn(item,'icon')){snapshot.icon=item.icon||'';snapshot.iconOverride=item.iconOverride||'0';slots[i].icon=snapshot.icon;slots[i].iconOverride=snapshot.iconOverride;}validateSlots([snapshot,...Array.from({length:MAX_SLOTS-1},empty)]);if(nativePress(snapshot.entity)&&snapshot.action)throw Error('Choose Default for the press action on slot '+(i+1)+'.');if(item?.types&&snapshot.typeOption&&!item.types.includes(snapshot.typeOption))throw Error('Slot '+(i+1)+' uses an unsupported control type. Choose a type detected by Home Assistant.');if(editTarget){pendingPreset.set(i,snapshot);continue}message('Saving slot '+(i+1)+'…');await rpc(slotPayload(i,snapshot));saved[i]=snapshot;completed++;persistDraft()}if(editTarget){message('Saving preset “'+editTarget.name+'”…');await putPreset(editTarget.name,saved.map((s,i)=>pendingPreset.get(i)||s));for(const [i,snapshot] of pendingPreset)saved[i]=snapshot;completed=pendingPreset.size;const created=editTarget.isNew;editTarget.isNew=false;await loadPresets();message(created?'Preset “'+editTarget.name+'” created. The knob is unchanged.':'Preset “'+editTarget.name+'” saved ('+completed+' slot'+(completed===1?'':'s')+' changed). The knob is unchanged.');return}message(completed+' slot'+(completed===1?'':'s')+' saved.')}catch(error){message(error.message+' '+completed+' slots saved; remaining changes are still marked unsaved.',true)}finally{busy=false;persistDraft();render();search()}}
$('save').onclick=()=>saveSlots([active]);$('save-all').onclick=()=>saveSlots(slots.map((_,i)=>i).filter(i=>dirtySlot(i)||editTarget?.isNew));
$('discard').onclick=async()=>{if(!await ask({title:'Discard unsaved changes?',text:'All slot changes that are not saved will be lost.',ok:'Discard changes',danger:true}))return;slots=copy(saved);changed();search();message('Unsaved slot changes discarded.')};
$('choose-secondary').onclick=()=>selectMode('secondary');
$('choose-entity').onclick=()=>selectMode('entity');$('choose-action').onclick=()=>selectMode('action');$('open-playlists').onclick=()=>{if(!slots[active].entity)return;slots[active].action='open_playlists';slots[active].actionName='';changed()};$('default').onclick=()=>{slots[active].action='';slots[active].actionName='';changed()};$('none').onclick=()=>{slots[active].action='none';slots[active].actionName='';changed()};$('clear').onclick=()=>{slots[active]=empty();changed();search()};
$('display-name').oninput=()=>{slots[active].name=$('display-name').value;persistDraft();$('save').disabled=busy||!dirtySlot(active);$('save-all').disabled=busy||!slots.some((_,i)=>dirtySlot(i));$('discard').disabled=!slots.some((_,i)=>dirtySlot(i));$('unsaved-count').textContent='Unsaved changes';preview();message('Display name not saved.')};$('display-name').onchange=()=>render();
$('add-timer').onclick=()=>selectMode('timer');
$('remove-slot').onclick=()=>{const s=slots[active],name=s.name||s.entity||'Empty slot';removeSlotAt(active);message((isTimerSlot(s)?name+' removed from Timers.':'Slot removed; the later slots moved up.')+' Save all to apply.')};
for(const field of ['secondary-entity','secondary-text','sensor-presentation'])$(field).oninput=()=>{slots[active].secondary=$('secondary-entity').value.trim();slots[active].secondaryText=$('secondary-text').value;slots[active].sensorGraph=slots[active].entity.startsWith('switch.')?(slots[active].secondary?'1':'0'):$('sensor-presentation').value;changed()};
function move(delta){if(busy)return;const target=active+delta;[slots[active],slots[target]]=[slots[target],slots[active]];active=target;changed();search()}
$('add-slot').onclick=()=>{if(busy||visibleSlots>=MAX_SLOTS)return;active=visibleSlots++;slotTab='display';render();search();refreshPreview()};
$('move-up').onclick=()=>move(-1);$('move-down').onclick=()=>move(1);$('duplicate').onclick=()=>{const target=slots.findIndex(s=>!s.entity);if(target<0||busy)return;slots[target]=copy(slots[active]);active=target;changed();search()};
$('search').oninput=()=>{clearTimeout(debounce);debounce=setTimeout(()=>search(),200)};$('room').onchange=()=>search();$('more').onclick=()=>search(true);
$('preview-screen').onchange=()=>drawPreview(slots[active]);
document.querySelectorAll('[data-ring-color]').forEach(button=>button.onclick=()=>{$('media-color').value=button.dataset.ringColor;$('settings-form').dispatchEvent(new Event('input',{bubbles:true}))});
$('settings-form').oninput=()=>{if(!initialized)return;settings={clock_seconds_ring:$('clock-seconds-ring').checked?'1':'0',hold_cue:$('hold-cue').checked?'1':'0',media_clock:$('media-clock').checked?'1':'0',assist_close:$('assist-close').value,assist_countdown:$('assist-countdown').checked?'1':'0',notifications_cover_timers:$('notifications-cover-timers').checked?'1':'0',orientation:$('orientation').value,fine_angle:$('fine-angle').value,media_view:$('media-view').value,idle_view:$('idle-view').value,show_ampm:$('show-ampm').checked?'1':'0',date_format:$('date-format').value,hour_format:$('hour-format').value,media_color:$('media-color').value.toUpperCase(),standby_scope:$('standby-scope').value,brightness:$('brightness').value,standby:$('standby').value,sensitivity:$('sensitivity').value,sleep_enabled:$('sleep-enabled').checked?'1':'0',sleep_start:$('sleep-start').value,sleep_end:$('sleep-end').value,sleep_timeout:$('sleep-timeout').value,weather:$('standby-weather').value,clock_temperature:$('clock-temperature').value,clock_humidity:$('clock-humidity').value};$('show-ampm').disabled=settings.hour_format!=='12';sleepFields();colorPicker();drawPreview(slots[active]);persistDraft();$('save-settings').disabled=busy||!dirtySettings();message('Device settings not saved.')};
$('discard-settings').onclick=()=>{settings=copy(savedSettings);settingsForm();persistDraft();render();message('Unsaved device settings discarded.')};
$('settings-form').onsubmit=async event=>{event.preventDefault();if(busy||!initialized)return;try{validateSettings(settings)}catch(error){message(error.message,true);return}busy=true;render();const snapshot=copy(settings);try{message('Saving device settings…');await rpc({op:'settings',...snapshot,clock_temperature:snapshot.clock_temperature||'none',clock_humidity:snapshot.clock_humidity||'none'});savedSettings={...snapshot,weather:savedWeather};persistDraft();if(snapshot.weather!==savedWeather){const item=ha.items.find(i=>i.entity===snapshot.weather)||{};await rpc({op:'weather',entity:snapshot.weather,name:item.name||snapshot.weather,area:item.area||''});savedWeather=snapshot.weather}savedSettings=snapshot;message('Device settings saved.')}catch(error){message(error.message+' Review the settings and retry any unsaved changes.',true)}finally{busy=false;persistDraft();render()}};
async function syncIconMetadata(){
 let count=0;if(editTarget)return count;
 for(let i=0;i<saved.length;i++){
  const source=saved[i],item=ha.items.find(item=>item.entity===source.entity);
  if(!source.entity||!item||!Object.hasOwn(item,'icon'))continue;
  const icon=item.icon||'',iconOverride=item.iconOverride||'0';
  if(source.icon===icon&&source.iconOverride===iconOverride)continue;
  await rpc({op:'icon',slot:i,entity:source.entity,icon,icon_override:iconOverride});
  source.icon=icon;source.iconOverride=iconOverride;
  if(slots[i].entity===source.entity){slots[i].icon=icon;slots[i].iconOverride=iconOverride}
  count++;
 }
 return count;
}
async function refreshCatalogue(){
 if(busy)return;$('refresh').disabled=true;message('Loading entities from Home Assistant…');
 try{
  await ha.load();lastLoaded=new Date();setTimeout(()=>{if(!feedBusy)void migrateTimers()},0);
  const icons=await syncIconMetadata();persistDraft();weatherOptions();roomOptions();render();search();
  message('Entity list refreshed.'+(icons?' '+icons+' device icon'+(icons===1?'':'s')+' synced.':'')+' Unsaved slot edits are preserved.');
 }catch(error){message(error.message+' Check the address and sign in again if needed.',true)}
 finally{$('refresh').disabled=false;browserStatus()}
}
$('refresh').onclick=refreshCatalogue;$('ha-connect').onclick=async()=>{persistDraft();try{const origin=OnxHA.baseUrl($('ha-url').value);await rpc({op:'ha_host',q:origin});await ha.login(origin)}catch(error){message(error.message,true)}};$('ha-disconnect').onclick=()=>{ha.disconnect();lastLoaded=null;roomOptions();weatherOptions();browserStatus();render();search();message('Browser disconnected. The knob’s Home Assistant connection is unchanged.')};
async function refreshStatus(){if(statusBusy||busy||!initialized)return;statusBusy=true;try{device=await rpc({op:'state'});deviceStatus(true)}catch(error){deviceStatus(false);message(error.message,true)}finally{statusBusy=false}}
$('check-status').onclick=refreshStatus;
$('retry-states').onclick=async()=>{if(busy)return;$('retry-states').disabled=true;try{await rpc({op:'retry'});message('Entity state refresh queued. Waiting for Home Assistant…');await refreshStatus()}catch(error){message(error.message,true)}finally{$('retry-states').disabled=false}};
function download(name,value){const url=URL.createObjectURL(new Blob([JSON.stringify(value,null,2)],{type:'application/json'})),a=element('a','');a.href=url;a.download=name;document.body.append(a);a.click();a.remove();setTimeout(()=>URL.revokeObjectURL(url),1000)}
async function getPreset(name){let text='',offset=0,total=1;while(offset<total){const part=await rpc({op:'preset_get',name,offset});total=part.total;if(!part.data||!(part.next>offset))break;text+=part.data;offset=part.next}const preset=JSON.parse(text);return {name:preset.name||name,slots:preset.slots}}
async function exportPresets(){const list=await rpc({op:'presets'}),out=[];for(const item of list.presets||[])out.push(await getPreset(item.name));return out}
$('export').onclick=async()=>{let presetList=[],knobSlots=saved;try{if(editTarget)knobSlots=validateSlots((await rpc({op:'state'})).slots);presetList=await exportPresets()}catch(error){if(!await ask({title:'Presets could not be read',text:error.message+' Download the configuration without presets?',ok:'Download without presets'}))return}download('onx2424g013-config.json',{schema:2,model:'ONX2424G013',exported_at:new Date().toISOString(),slots:knobSlots,settings:savedSettings,presets:presetList});message('Configuration downloaded'+(presetList.length?' with '+presetList.length+' preset'+(presetList.length===1?'':'s'):'')+'.')};
function validatePresets(input){if(input===undefined)return [];if(!Array.isArray(input)||input.length>8)throw Error('A backup can contain up to 8 presets.');const names=new Set();return input.map(p=>{const name=typeof p?.name==='string'?p.name.trim():'';if(!name||name.length>32||/[\u0000-\u001f\u007f]/.test(name)||name.toLowerCase()==='custom'||names.has(name.toLowerCase()))throw Error('Invalid or duplicate preset name in backup.');names.add(name.toLowerCase());return {name,slots:validateSlots(p.slots)}})}
// Upload in chunks the knob accepts: offsets and totals count UTF-8 bytes, chunks
// never split a character, and each encoded request stays well under 8 KB.
async function putPreset(name,list){
 let last=0;for(let i=list.length-1;i>=0;--i)if(list[i]?.entity||list[i]?.name){last=i;break}
 const body=Array.from(JSON.stringify({slots:list.slice(0,last+1)})),utf8=new TextEncoder(),total=utf8.encode(body.join('')).length;
 let index=0,offset=0;
 while(index<body.length){
  let end=Math.min(body.length,index+1500);
  while(end>index+1&&encodeURIComponent(body.slice(index,end).join('')).length>3000)end=index+Math.max(1,Math.floor((end-index)*0.75));
  const data=body.slice(index,end).join('');
  await rpc({op:'preset_put',name,offset,total,data});
  offset+=utf8.encode(data).length;index=end}}
async function importPresets(list){let done=0;for(const preset of list){message('Restoring preset “'+preset.name+'”…');await putPreset(preset.name,preset.slots);done++}await loadPresets();return done}
$('diagnostics').onclick=async()=>{try{const icons=await rpc({op:'icon_status'});download('onx2424g013-diagnostics.json',{model:'ONX2424G013',firmware:device.firmware||'unknown',uptime_ms:device.uptime_ms,reset_reason:device.reset_reason,reset_reason_text:device.reset_reason_text,internal_heap_free:device.internal_heap_free,internal_heap_minimum:device.internal_heap_minimum,internal_heap_largest_block:device.internal_heap_largest_block,psram_free:device.psram_free,artwork_status:device.artwork_status,artwork_error:device.artwork_error,artwork_stats:device.artwork_stats,wifi_rssi_dbm:device.wifi_rssi_dbm,wifi_disconnects_since_boot:device.wifi_disconnects_since_boot,last_wifi_disconnect_ms:device.last_wifi_disconnect_ms,last_event_before_boot:device.last_event_before_boot,wifi_connected:device.wifi_connected,ha_connected:device.ha_connected,browser_catalogue_ready:ha.ready,captured_at:new Date().toISOString(),icons:icons.slots||[]});}catch(error){message('Could not load icon diagnostics: '+error.message,true)}};
$('import').onclick=()=>{if(editTarget){message('Choose “On the knob” in Display & actions before importing a configuration.',true);return}$('import-file').click()};$('import-file').onchange=async()=>{const file=$('import-file').files[0];try{if(!file)return;if(file.size>1048576)throw Error('Configuration file is too large (maximum 1 MB).');const value=JSON.parse(await file.text());if(value.model!=='ONX2424G013')throw Error('This configuration belongs to a different device model.');const draft=validateDocument(value),presetList=validatePresets(value.presets);if(hasChanges()&&!await ask({title:'Replace your unsaved draft?',text:'The imported configuration replaces the changes you have not saved yet.',ok:'Replace draft',danger:true}))return;slots=draft.slots;settings=draft.settings;settingsForm();changed();search();page('entities');let restored=0;if(presetList.length&&await ask({title:'Restore presets from this backup?',text:presetList.length+' preset'+(presetList.length===1?'':'s')+' will be stored on the knob now. Presets with the same name are replaced; the knob keeps its current controls.',ok:'Restore presets',cancel:'Skip'}))restored=await importPresets(presetList);message('Configuration imported as a draft'+(restored?' and '+restored+' preset'+(restored===1?'':'s')+' restored':'')+'. Review and save the slots and device settings to apply.')}catch(error){message('Import failed: '+error.message,true)}finally{$('import-file').value=''}};
let presets={presets:[],active:'',applying:'',capacity:8},presetBusy=false;
const dirtyAny=()=>slots.some((_,i)=>dirtySlot(i));
// The Preset card: what the slot editor below is editing, and what can be done with it.
function renderPresetCard(){
 const select=$('preset-target'),items=presets.presets||[],names=items.map(item=>item.name),locked=busy||presetBusy||!initialized||!!presets.applying;
 if(editTarget?.isNew&&!names.includes(editTarget.name))names.push(editTarget.name);
 const knob=element('option','On the knob (live)');knob.value='';
 const group=document.createElement('optgroup');group.label=names.length?'Saved presets':'No saved presets yet';
 group.append(...names.map(name=>{const o=element('option',name+(name===presets.active?' · active':'')+(editTarget?.isNew&&editTarget.name===name?' · new':''));o.value=name;return o}));
 select.replaceChildren(knob,group);select.value=editTarget?editTarget.name:'';select.disabled=locked;
 const full=names.length>=(presets.capacity||8);
 $('preset-new').disabled=locked||full;$('preset-new').title=full?'All '+(presets.capacity||8)+' presets are in use':'New preset';
 const badge=$('preset-badge'),mode=!editTarget?'live':editTarget.isNew?'new':editTarget.name===presets.active?'active':'preset';
 badge.dataset.mode=mode;badge.textContent={live:'Live',new:'New',active:'Active',preset:'Saved'}[mode];
 $('preset-summary').textContent=editTarget?editTarget.name:'On the knob';
 $('preset-mode').textContent=presets.applying?'Applying “'+presets.applying+'” to the knob… '+(presets.remaining||0)+' step'+(presets.remaining===1?'':'s')+' left.':
  !editTarget?'Slots below are on the knob now. Saving a slot changes the knob right away.'+(presets.active?' They match the “'+presets.active+'” preset.':''):
  editTarget.isNew?'New preset. Add controls below, then Save all to create it. The knob does not change.':
  'Editing this preset. Saving stores the preset only; the knob changes when you apply it.';
 $('preset-save-as').hidden=!!editTarget;$('preset-apply').hidden=!editTarget;$('preset-rename').hidden=!editTarget||editTarget.isNew;$('preset-delete').hidden=!editTarget||editTarget.isNew;
 for(const id of ['preset-save-as','preset-rename','preset-delete'])$(id).disabled=locked;
 const applyBlocked=editTarget&&(editTarget.isNew||dirtyAny());
 $('preset-apply').disabled=locked||applyBlocked;$('preset-apply').title=applyBlocked?'Save the preset before applying it':'Replace the knob’s controls with this preset';
 $('preset-save-as').disabled=locked||full&&!presets.active}
async function loadPresets(){if(!initialized)return;try{presets=await rpc({op:'presets'});renderPresetCard()}catch(error){message('Could not load presets: '+error.message,true)}}
async function presetOp(values,done){if(presetBusy||busy||!initialized)return false;presetBusy=true;renderPresetCard();try{presets=await rpc(values);message(done);return true}catch(error){message(error.message,true);return false}finally{presetBusy=false;renderPresetCard()}}
function fullSlots(list){const out=(Array.isArray(list)?list:[]).slice(0,MAX_SLOTS);while(out.length<MAX_SLOTS)out.push(empty());return validateSlots(out)}
async function switchTarget(name,isNew=false,force=false){
 if(!force&&dirtyAny()&&!await ask({title:'Discard unsaved changes?',text:'Switching loses the slot changes you have not saved.',ok:'Discard changes',danger:true})){renderPresetCard();return}
 if(busy||!initialized){renderPresetCard();return}
 busy=true;render();
 try{
  if(!name){device=await rpc({op:'state'});slots=validateSlots(device.slots);editTarget=null}
  else if(isNew){slots=Array.from({length:MAX_SLOTS},empty);editTarget={name,isNew:true}}
  else{const preset=await getPreset(name);slots=fullSlots(preset.slots);editTarget={name:preset.name,isNew:false}}
  saved=copy(slots);active=0;visibleSlots=1;slotTab='display';
  message(!editTarget?'Showing the controls on the knob.':editTarget.isNew?'New preset “'+name+'”. Add controls, then Save all to create it.':'Editing preset “'+editTarget.name+'”. The knob does not change until you apply it.');
 }catch(error){message(error.message,true)}
 finally{busy=false;render();search();refreshPreview()}}
$('preset-target').onchange=()=>switchTarget($('preset-target').value);
// Collapsed by default; the choice is remembered in this browser only.
function setPresetExpanded(open){$('preset-toggle').setAttribute('aria-expanded',String(open));$('preset-body').hidden=!open;try{localStorage.setItem('onx.presets.expanded',open?'1':'0')}catch{}}
$('preset-toggle').onclick=()=>setPresetExpanded($('preset-toggle').getAttribute('aria-expanded')!=='true');
try{setPresetExpanded(localStorage.getItem('onx.presets.expanded')==='1')}catch{setPresetExpanded(false)}
$('preset-new').onclick=async()=>{
 const name=await ask({title:'New preset',text:'Starts empty. Add controls, then Save all to create it. The knob keeps its current controls.',ok:'Create',input:{label:'Preset name',placeholder:'Evening',validate:value=>presetNameProblem(value)}});
 if(name)switchTarget(name,true)};
$('preset-save-as').onclick=async()=>{
 const name=await ask({title:'Save as preset',text:'Stores the controls on the knob under a name, so you can switch back to them later.'+(dirtyAny()?' Unsaved slot changes are not included.':''),ok:'Save preset',input:{label:'Preset name',value:presets.active||'',placeholder:'Evening',validate:value=>{const problem=presetNameProblem(value,value);return problem||(!(presets.presets||[]).some(item=>item.name.toLowerCase()===value.toLowerCase())&&(presets.presets||[]).length>=(presets.capacity||8)?'All '+(presets.capacity||8)+' presets are in use; delete one first.':'')}}});
 if(!name)return;
 if((presets.presets||[]).some(item=>item.name.toLowerCase()===name.toLowerCase())&&!await ask({title:'Replace “'+name+'”?',text:'The preset’s controls are replaced with the controls on the knob.',ok:'Replace preset',danger:true}))return;
 await presetOp({op:'preset_save',name},'Saved the knob’s controls as “'+name+'”.')};
$('preset-rename').onclick=async()=>{
 const name=editTarget?.name;if(!name)return;
 const to=await ask({title:'Rename preset',text:'Home Assistant shows the new name in the knob’s Preset select.',ok:'Rename',input:{label:'Preset name',value:name,validate:value=>presetNameProblem(value,name)}});
 if(!to||to===name)return;
 if(await presetOp({op:'preset_rename',name,q:to},'Renamed “'+name+'” to “'+to+'”.')){editTarget.name=to;render()}};
$('preset-delete').onclick=async()=>{
 const name=editTarget?.name;if(!name)return;
 if(!await ask({title:'Delete preset “'+name+'”?',text:'This cannot be undone. The knob keeps its current controls.',ok:'Delete preset',danger:true}))return;
 if(await presetOp({op:'preset_delete',name},'Deleted preset “'+name+'”.'))await switchTarget('',false,true)};
$('preset-apply').onclick=async()=>{
 const name=editTarget?.name;if(!name||editTarget.isNew||dirtyAny())return;
 if(!await ask({title:'Apply “'+name+'” to the knob?',text:'The knob’s controls are replaced with this preset. Only slots that differ are rewritten.',ok:'Apply preset'}))return;
 if(!await presetOp({op:'preset_apply',name},'Applying “'+name+'”…'))return;
 presetBusy=true;renderPresetCard();
 try{for(let i=0;i<240&&presets.applying;i++){await new Promise(resolve=>setTimeout(resolve,500));presets=await rpc({op:'presets'});renderPresetCard()}}
 catch(error){message('Could not confirm the preset: '+error.message,true)}
 finally{presetBusy=false}
 await switchTarget('',false,true);
 message(presets.active===name?'Preset “'+name+'” applied. Showing the knob’s controls.':'Preset “'+name+'” was applied with errors; check the slots and the device log.',presets.active!==name)};
$('restore-draft').onclick=()=>{if(!recovery)return;if(editTarget){message('Choose “On the knob” in Display & actions before restoring the draft.',true);return}slots=recovery.slots;settings=recovery.settings;recovery=null;$('draft-notice').hidden=true;settingsForm();changed();search();message('Draft restored. Review and save to apply it to the knob.')};$('dismiss-draft').onclick=()=>{recovery=null;$('draft-notice').hidden=true;try{sessionStorage.removeItem(DRAFT)}catch{}};
window.addEventListener('beforeunload',event=>{if(hasChanges()||busy){event.preventDefault();event.returnValue=''}});
try{const theme=localStorage.getItem('onx.theme')||'system';$('theme').value=['light','dark','system'].includes(theme)?theme:'system';if($('theme').value!=='system')document.documentElement.dataset.theme=$('theme').value}catch{}
$('theme').onchange=()=>{const theme=$('theme').value;if(theme==='system')delete document.documentElement.dataset.theme;else document.documentElement.dataset.theme=theme;try{localStorage.setItem('onx.theme',theme)}catch{}};
(async()=>{render();search();try{
 device=await rpc({op:'state'});if(Number.isInteger(device.max_slots)&&device.max_slots>=20)MAX_SLOTS=device.max_slots;slots=validateSlots(device.slots);saved=copy(slots);savedWeather=device.weather||'';const data=await rpc({op:'settings_state'});settings=validateSettings({...data,weather:savedWeather});savedSettings=copy(settings);initialized=true;deviceStatus(true);$('ha-url').value=device.ha_url||'';settingsForm();loadPresets();
 const draft=safeRead(DRAFT);if(draft){try{recovery=validateDocument(draft);$('draft-notice').hidden=false}catch{message('An older recovery draft could not be read. Your saved configuration is unchanged.',true)}}
 await ha.finishLogin();const auth=ha.read('onx.ha.auth');if(auth)$('ha-url').value=auth.base;browserStatus();render();search();if(auth)await refreshCatalogue();else message('Knob settings loaded. Sign in to Home Assistant to browse entities.');await refreshPreview();
 }catch(error){if(!initialized)deviceStatus(false);message(error.message,true);render();browserStatus()}
 document.addEventListener('visibilitychange',()=>{if(!document.hidden){refreshStatus();refreshPreview()}});setInterval(()=>{if(slots[active].entity.startsWith('media_player.')||Date.now()-lastPreviewAt>=2000)refreshPreview()},500);setInterval(()=>{if(!document.hidden)refreshStatus()},30000);
 loadFeeds();setInterval(()=>{if(!document.hidden&&!feedBusy)loadFeeds()},15000);
})();
})();
)ONXJS";
}
