const assert = require('node:assert/strict');
const js=require('fs').readFileSync('frontend/ui/ui_assets.h','utf8').split('<script>')[1].split('</script>')[0];
new Function(js);
const els={};
const draw=new Function('s','document','send',js.slice(js.indexOf('  const bg = !!s.backgroundReplay'),js.indexOf("  const setSw =",js.indexOf('  const bg = !!s.backgroundReplay'))));
let cmd;
const render=(state)=>draw({replayEnabled:true,recordingState:2,...state},{getElementById(id){return els[id]??={}}},r=>cmd=r.cmd);
render({recordingState:0});
assert.equal(els.loopState.textContent,'OFF');assert(els.saveClip.disabled);
els.ovTileReplay.onclick();assert.equal(cmd,'instant_replay_action');
render({backgroundReplay:true});assert(els.saveClip.disabled);
render({backgroundReplay:true,replayReady:true});assert(!els.saveClip.disabled);
els.ovTileReplay.onclick();assert.equal(cmd,'end_background_replay');
render({backgroundReplay:true,replayReady:true,fileActive:true});assert(els.ovTileReplay.disabled);assert.match(els.ovRecLbl.innerHTML,/Stop/);
render({backgroundReplay:true,fileClosing:true});assert(els.ovTileRec.disabled);
render({backgroundReplay:true,replayEnding:true});
assert.equal(els.ovRecLbl.innerHTML,'Record');
assert.equal(els.ovStateTxt.textContent,'Stopping replay');
assert(els.ovTileRec.disabled && els.saveClip.disabled);
render({recordingState:0,backgroundReplay:false});
assert(!els.ovTileRec.disabled);
assert.equal(els.loopState.textContent,'OFF');
console.log('PASS overlay and replay source loss');

// Exercise the actual gallery renderer without opening or recording the desktop.
class Element {
  children=[];
  value='';
  append(...items){this.children.push(...items);}
  appendChild(child){this.children.push(child);}
  replaceChildren(...items){this.children=items;}
  add(item){this.appendChild(item);}
  get childElementCount(){return this.children.length;}
  firstChild={dataset:{}};
  querySelector(){return {};}
}
const elements={gameFilter:new Element(),recentList:new Element(),library:new Element()};
const doc={getElementById:id=>elements[id],createElement:()=>new Element()};
const gallery=new Function('document','window','IntersectionObserver','Option','send',
  'let galleryOpen=false;'+js.slice(js.indexOf('let media=[]'),js.indexOf('function renderGamesUi'))+
  ';return {renderRecentClips,open(){galleryOpen=true;drawMedia()},drawMedia}')(
  doc,{},class {observe(){} disconnect(){}},class{},event=>cmd=event);
const items=Array.from({length:10},(_,i)=>({name:i+'.mkv',key:String(i),game:i%2?'FiveM':'Desktop',time:1234,size:'1 MB'}));
gallery.renderRecentClips(items);
assert.equal(elements.recentList.childElementCount,5);
gallery.open();
assert.equal(elements.library.childElementCount,10);
assert.equal(elements.gameFilter.childElementCount,3);
elements.gameFilter.value='FiveM';
gallery.drawMedia();
assert.equal(elements.library.childElementCount,5);
elements.library.children[0].onclick();
assert.equal(cmd.name,'1.mkv');
assert.equal(cmd.cmd,'play_recording');
console.log('PASS recent five, full gallery, filtering and playback dispatch');

const source = new Function('s','document', js.slice(js.indexOf('function renderGamesUi'),js.indexOf('function showToast'))+';renderGamesUi(s)');
const controls = {};
const runSource = state=>source(state,{getElementById:id=>controls[id]??={style:{},classList:{toggle(){}},setAttribute(){}}});
runSource({captureMode:'desktop',recordingState:0});
assert.equal(controls.activeGameBar.style.display,'none');
runSource({captureMode:'game',recordingState:0});
assert.match(controls.agText.textContent,/Focus/);
runSource({captureMode:'game',targetPid:34,targetExe:'FiveM.exe',recordingState:2});
assert.equal(controls.agText.textContent,'Locked · FiveM');
assert(controls.btnModeDesktop.disabled);
console.log('PASS desktop and game modes');

const rules={autoFull:{setAttribute(){}},autoGameRows:new Element()};
const ruleView=new Function('document','send',js.slice(js.indexOf("let rulesKey="),js.indexOf("function toggleSettingsView"))+';return renderRules')(
  {getElementById:id=>rules[id],createElement:()=>({append(){},setAttribute(){},appendChild(){}})},e=>cmd=e);
ruleView({autoFullscreen:false,autoGames:[{key:'game.exe',name:'Game.exe',rule:'default'}]});
assert.match(rules.autoFull.innerHTML,/OFF/);
rules.autoFull.onclick();
assert.equal(cmd.value,'on');
assert.equal(cmd.key,'*');
assert.equal(rules.autoGameRows.childElementCount,1);
console.log('PASS auto replay preferences');

const requests=[];
const fields={manualPanel:{hidden:true},gameName:{value:' FiveM.exe ',focus(){}}};
const actions=new Function('document','send',js.slice(js.indexOf('function manualMenu()'),js.indexOf('let rulesKey='))+
  ';return {scanRules,manualMenu,addReplayGame}')({getElementById:id=>fields[id]},event=>requests.push(event));
actions.scanRules(true);
assert.deepEqual(requests,[{cmd:'show_replay_rules',visible:'yes'}]);
actions.manualMenu();
assert.equal(fields.manualPanel.hidden,false);
actions.addReplayGame();
assert.deepEqual(requests.at(-1),{cmd:'manual_replay_game',exe:'FiveM.exe'});
const html=require('fs').readFileSync('frontend/ui/ui_assets.h','utf8');
const scan=html.match(/onclick="([^"]+)">Scan<\/button>/);
assert(scan);
new Function('send',scan[1])(event=>requests.push(event));
assert.equal(requests.at(-1).cmd,'scan_replay_games');
console.log('PASS settings without scan, Manual Add and explicit Scan');

// Exercise the settings editor, including the payload sent to the native host.
const advControls={};
class Control extends Element {
 options=[]; hidden=false; type=''; disabled=false;
 querySelectorAll(){return [new Control(),new Control()];}
 matches(){return false;}
 add(o){this.options.push(o);}
}
const settingsDoc={
 getElementById(id){return advControls[id]??=new Control();},
 createElement(){return new Control();},
 querySelectorAll(){return [];}
};
const prefs=new Function('document','Option','send',
 'let listeningBtn=null; function cancelListeningHotkey(){} function scanRules(){}'+
 js.slice(js.indexOf('const advFields ='),js.indexOf('let settingsOpen ='))+
 ';for(const [key,,opts] of advFields) latestAdv[key]=opts.split("|")[0];Object.assign(latestAdv,shortcuts);renderAdvanced();return {syncMeters,paintLevels,adv,prefPage,stage,rows,pending,latestAdv,applyResponse,renderAdvanced,labelFor};'
)(settingsDoc,function(label,value){Object.assign(this,{label,value});},e=>cmd=e);
assert.equal(advControls.prefIndex.children.length,9);
assert.equal(prefs.adv.perfWarnings.checked,false);
prefs.adv.perfWarnings.checked=true;
prefs.adv.perfWarnings.onchange();
advControls.advApply.onclick();
assert.deepEqual(cmd,{cmd:'apply_advanced',perfWarnings:'true'});
advControls.advCancel.onclick();
assert.equal(prefs.adv.perfWarnings.checked,false);
prefs.prefPage('recording');
assert.equal(advControls['pref-recording'].hidden,false);
assert.equal(advControls['pref-general'].hidden,true);
for(const [id,fps,rate] of [['performance','30','5Mbps'],['balanced','30','8Mbps'],['quality','60','15Mbps']]){
 advControls.preset.onchange({target:{value:id}});
 assert.equal(prefs.adv.fps.value,fps);
 assert.equal(prefs.adv.br.value,rate);
}
prefs.stage('encoder','hevc_qsv');
assert.equal(prefs.rows.speed.hidden,false);
assert.equal(prefs.rows.nvPreset.hidden,true);
prefs.stage('toggle_replay','F3');
assert.equal(advControls.advApply.disabled,true);
advControls.advCancel.onclick();
assert.equal(advControls.prefBar.hidden,true);
prefs.prefPage('audio');
assert.deepEqual(cmd,{cmd:'settings_info',page:'audio'});
assert.equal(Number(prefs.adv.micGain.max),300);
assert.equal(Number(prefs.adv.systemGain.max),100);
prefs.stage('micGain','60');
prefs.stage('sysTrack','2');
advControls.advApply.onclick();
assert.deepEqual(cmd,{cmd:'apply_advanced',micGain:'60',sysTrack:'2'});
console.log('PASS category navigation, presets, warnings, encoder controls, shortcut collision, gain and tracks');
advControls.advCancel.onclick();
const nativeFields=require('fs').readFileSync('frontend/ui/replaybyte_ui.cpp','utf8');
for(const id of ['performance','balanced','quality']){
 advControls.preset.onchange({target:{value:id}});
 advControls.advApply.onclick();
 for(const [key,value] of Object.entries(prefs.pending)){
  const line=nativeFields.split('\n').find(l=>l.trim().startsWith('{"'+key+'",'));
  assert(line?.includes('|'+value+'|'),key+' rejected '+value);
 }
 advControls.advCancel.onclick();
}
prefs.latestAdv.ram='1024';
prefs.stage('ram','0');
assert.equal(prefs.labelFor('ram','0'),'No limit');
advControls.advApply.onclick();
assert.deepEqual(cmd,{cmd:'apply_advanced',ram:'0'});
prefs.applyResponse({applying:true});prefs.renderAdvanced();
assert(advControls.advApply.disabled);
prefs.applyResponse({applyDone:true,toast:'Failed to save settings'});prefs.renderAdvanced();
assert.equal(prefs.pending.ram,'0');
assert(!advControls.advApply.disabled);
advControls.advApply.onclick();
prefs.stage('seconds','60');
prefs.latestAdv.ram='0';
prefs.applyResponse({applyDone:true,toast:'Settings saved'});prefs.renderAdvanced();
assert.deepEqual(prefs.pending,{seconds:'60'});
advControls.advCancel.onclick();
assert.equal(prefs.adv.ram.value,'0');
assert.equal(advControls.splitAudio.checked,false);
assert.equal(advControls.trackRows.hidden,true);
advControls.splitAudio.checked=true;
advControls.splitAudio.onchange();
assert.equal(advControls.trackRows.hidden,false);
assert.equal(prefs.adv.sysTrack.value,'1');
assert.equal(prefs.adv.micTrack.value,'2');
prefs.latestAdv.micTrack='2';
advControls.advCancel.onclick();
advControls.splitAudio.checked=false;
advControls.splitAudio.onchange();
advControls.advApply.onclick();
assert.deepEqual(cmd,{cmd:'apply_advanced',micTrack:'1'});
console.log('PASS default mix and separate audio tracks');
console.log('PASS preset validation, No limit, failed save, retry and edits during Apply');
for(const id of ['micGainBar','systemGainBar'])settingsDoc.getElementById(id).style={};
prefs.syncMeters(true);
assert.equal(cmd.state,'on');
prefs.adv.systemGain.value='50';
prefs.adv.micGain.value='200';
prefs.paintLevels([1,.5]);
assert.equal(advControls.systemGainDb.textContent,'-6.0 dB');
assert.equal(advControls.micGainDb.textContent,'0.0 dB');
prefs.adv.micGain.value='0';
prefs.paintLevels([1,1]);
assert.equal(advControls.micGainBar.style.clipPath,'inset(0 100% 0 0)');
prefs.prefPage('');
assert.equal(cmd.state,'off');
console.log('PASS independent meters, gain preview, mute and stop');
advControls.stableCheck.onclick();
assert.deepEqual(cmd,{cmd:'updates',action:'stable'});
advControls.betaCheck.onclick();
assert.deepEqual(cmd,{cmd:'updates',action:'beta'});
advControls.updateAuto.onchange({target:{checked:false}});
assert.deepEqual(cmd,{cmd:'updates',action:'auto',value:'off'});
const summary={updates:{}};
const renderUpdate=new Function('byId','summaries','pending','send',
 js.slice(js.indexOf('function showUpdates('),js.indexOf("byId('stableCheck').onclick"))+';return showUpdates;'
)(id=>settingsDoc.getElementById(id),summary,{},v=>cmd=v);
let dot=false;
settingsDoc.getElementById('btnSettingsToggle').classList={toggle(k,v){dot=v;}};
const offer={current:'0.1.0-beta.1',build:5,automatic:true,available:false,busy:false,blocked:false,ready:false,status:'Beta available',version:'0.2.0-beta.1',notes:'<b>plain text</b>'};
renderUpdate(offer);
assert.equal(dot,false);
assert.equal(advControls.updateNotes.textContent,offer.notes);
assert.equal(advControls.updateAction.textContent,'Download beta');
renderUpdate({...offer,available:true,version:'0.1.0',blocked:true});
assert(dot && advControls.stableCheck.disabled && advControls.updateAction.disabled);
renderUpdate({...offer,version:'0.1.0',ready:true});
advControls.updateAction.onclick();
assert.deepEqual(cmd,{cmd:'updates',action:'install',version:'0.1.0'});
console.log('PASS update channels, stable dot, release notes and capture lockout');
