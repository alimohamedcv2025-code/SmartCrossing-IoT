const {test}=require('node:test'),assert=require('node:assert/strict'),vm=require('node:vm'),fs=require('node:fs'),C=require('../src/core');
class Element {
 constructor(tag="div"){this.tag=tag;this.dataset={};this.children=[];this.listeners={};this.attrs={};this.hidden=false;this.disabled=false;this.value="";this.textContent="";this.className="";this.classList={contains:c=>this.className.split(" ").includes(c),toggle:(c,v)=>{if(v&&!this.classList.contains(c))this.className+=" "+c;else if(!v)this.className=this.className.split(" ").filter(x=>x!==c).join(" ")}}}
 append(...children){this.children.push(...children)}replaceChildren(...children){this.children=children}get lastChild(){return this.children.at(-1)}setAttribute(k,v){this.attrs[k]=v}removeAttribute(k){delete this.attrs[k]}toggleAttribute(k,v){v?this.setAttribute(k,""):this.removeAttribute(k)}addEventListener(k,f){this.listeners[k]=f}click(){this.listeners.click?.({target:this})}
}
test('browser application integration: MQTT, freshness, confirmed commands, all pages',()=>{
 let elements={},root=new Element('html'),html=fs.readFileSync(require.resolve('../src/index.html'),'utf8');
 for(const m of html.matchAll(/<([\w-]+)[^>]*\bid="([^"]+)"[^>]*>/g)){let n=new Element(m[1]);if(m[0].includes('class="page"'))n.className="page";if(m[0].includes('hidden'))n.attrs.hidden="";n.id=m[2];elements[m[2]]=n}
 const pages=['overview','sensors','control','diagnostics','analytics','history','settings'];const nav=pages.map(p=>{let n=new Element('button');n.dataset.page=p;n.append(new Element('span'));n.lastChild.textContent=p;return n});let steps=['idle','waiting','confirmed','crossing'].map(p=>{let n=new Element();n.dataset.step=p;return n});let alerts=[new Element(),new Element()],feedback=[new Element(),new Element()];let storage=new Map(),now=0,interval;
 const walk=n=>[n,...n.children.flatMap(walk)], created=()=>Object.values(elements).flatMap(walk);
 const doc={documentElement:root,getElementById:id=>elements[id],createElement:tag=>new Element(tag),querySelector:q=>nav.find(n=>q.includes('"'+n.dataset.page+'"'))?.lastChild,querySelectorAll(q){if(q==='[data-page],[data-go]'||q==='[data-page]')return nav;if(q==='[data-step]')return steps;if(q==='.page')return pages.map(p=>elements[p]);if(q==='.alerts')return alerts;if(q==='.command-feedback')return feedback;if(q==='[data-action]')return created().filter(n=>n.dataset.action);if(q==='.gate-status')return created().filter(n=>n.classList.contains("gate-status"));if(q==='.buzzer-status')return created().filter(n=>n.classList.contains("buzzer-status"));throw Error("Unexpected selector: "+q)}};
 elements["event-filter"].value="all";elements["operator-mode"].value="read";elements["topic"].value="crossing/demo01";elements["host"].value="example.test";elements["user"].value="test";elements["password"].value="not-real";
 let handlers={},sent,conn={connected:true,on(k,f){handlers[k]=f},subscribe(t,o,cb){cb(null,[{qos:0}])},publish(t,p,o,cb){sent={t,p,o};cb(null)},end(){this.connected=false}};
 let ctx={window:{Crossing:C,mqtt:{connect(){return conn}},addEventListener(){}},document:doc,localStorage:{getItem:k=>storage.get(k),setItem:(k,v)=>storage.set(k,v)},performance:{now:()=>now},setInterval:f=>interval=f,setTimeout:()=>{},Date,console,confirm:()=>false};
 vm.runInNewContext(fs.readFileSync(require.resolve('../src/app.js'),'utf8'),ctx);
 assert.equal(doc.querySelectorAll('[data-action]').every(n=>n.disabled),true);
 elements.connect.listeners.submit({preventDefault(){}});handlers.connect();assert.equal(elements.password.value,"");
 const base={phase:'idle',gate1:'open',gate2:'open',buzzer:false,hall:false,irEnter:false,irExit:false,approachNear:false,lane1Near:false,lane2Near:false,entryWithoutHall:false,waitingForExit:false,manualCloseA:false,manualCloseB:false,session:'abcdef0123456789',stamp:1000,commandStamp:0,commandResult:'none',distanceMm:[-1,85,265],sensorHealth:[0,0,2,0,0,0],echoReason:[1,0,2],entryTimeout:false,exitTimeout:false};
 const send=d=>handlers.message("crossing/demo01/state",JSON.stringify(d),{retain:false});
 send(base);assert.match(elements.connection.textContent,/Live/);assert.equal(doc.querySelectorAll('[data-action]').every(n=>n.disabled),true);
 elements["operator-mode"].value="operator";elements["operator-mode"].listeners.change();let buttons=doc.querySelectorAll('[data-action]');buttons.find(n=>n.dataset.action==='close_a').click();assert.equal(sent.p,"abcdef0123456789:1000:close_a");assert.equal(sent.o.retain,false);
 send({...base,stamp:2000,gate1:'closed',manualCloseA:true,commandStamp:1000,commandResult:'applied'});assert.match(elements.feedback.textContent,/applied/);
 send({...base,phase:"waiting",stamp:3000,approachNear:true});assert.equal(elements.object.attrs.hidden,undefined);assert.equal(buttons.find(n=>n.dataset.action==='open_a').disabled,true);
 send({...base,phase:"confirmed",stamp:4000,gate1:"closed",gate2:"closed"});assert.equal(elements.train.attrs.hidden,undefined);
 send({...base,phase:"crossing",stamp:5000,gate1:"closed",gate2:"closed",irExit:true,exitTimeout:true});assert.equal(elements.map.dataset.exit,"true");
 for(const p of pages){nav.find(n=>n.dataset.page===p).click();assert.equal(elements[p].hidden,false)}
 assert.equal(elements["sensor-grid"].children.length,6);assert.ok(alerts[0].children.some(n=>n.children[0].children[0].textContent==="IR exit timeout"));
 send({...base,stamp:6000});nav.find(n=>n.dataset.page==="analytics").click();assert.equal(elements["stat-trains"].textContent,1);assert.equal(elements.train.attrs.hidden,"");
 now=3700;interval();assert.equal(buttons.every(n=>n.disabled),true);assert.match(elements.connection.textContent,/Delayed/);assert.equal(elements.phase.textContent,"Idle");assert.match(elements["phase-sub"].textContent,/Last known/);assert.equal(elements["diag-gaps"].textContent,1);
 now=16000;interval();assert.match(elements.connection.textContent,/offline/i);
 send({...base,stamp:6000});assert.equal(elements["diag-ignored"].textContent,1);assert.match(elements.connection.textContent,/offline/i);
 handlers.message("crossing/demo01/state","invalid",{retain:false});assert.match(elements["diag-packets"].textContent,/\/ 1$/);
 send({...base,stamp:22000});assert.match(elements.connection.textContent,/Live/);assert.equal(elements["diag-last-gap"].textContent,"16.0 s");assert.match(elements["diag-recovery"].textContent,/Same ESP32 MQTT session/);
 now=17000;send({...base,stamp:23000,session:"1234567890abcdef"});assert.equal(elements["diag-sessions"].textContent,1);assert.match(elements["diag-recovery"].textContent,/New ESP32 MQTT session/);
 conn.connected=false;handlers.close();assert.match(elements.connection.textContent,/Broker reconnecting/);assert.equal(buttons.every(n=>n.disabled),true);
 conn.connected=true;handlers.connect();assert.match(elements.connection.textContent,/Waiting after reconnect/);assert.equal(elements["diag-reconnects"].textContent,1);assert.equal(buttons.every(n=>n.disabled),true);
 now=18000;send({...base,stamp:24000,session:"1234567890abcdef"});assert.match(elements.connection.textContent,/Live/);assert.match(elements["diag-recovery"].textContent,/Browser broker connection was interrupted/);
 assert.equal([...storage.values()].some(v=>v.includes('not-real')),false);
});
