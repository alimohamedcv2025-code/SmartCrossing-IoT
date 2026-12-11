(function(root,factory){const api=factory();if(typeof module!=="undefined"&&module.exports)module.exports=api;else root.Crossing=api;})(globalThis,()=>{
"use strict";
const phases={idle:"Idle",waiting:"Waiting",confirmed:"Confirmed",crossing:"Crossing"};
const sensors=[
{key:"approachNear",name:"Ultrasonic 1",role:"Train approach",pin:"TRIG 5 · ECHO 4"},
{key:"lane1Near",name:"Ultrasonic 2",role:"Lane A vehicle",pin:"TRIG 19 · ECHO 18"},
{key:"lane2Near",name:"Ultrasonic 3",role:"Lane B vehicle",pin:"TRIG 13 · ECHO 12"},
{key:"hall",name:"Hall effect",role:"Magnet confirmation",pin:"GPIO 25"},
{key:"irEnter",name:"IR entry",role:"Track entry",pin:"GPIO 15"},
{key:"irExit",name:"IR exit",role:"Track exit",pin:"GPIO 2"}];
const health=["Normal","Warning","Suspected fault"],reason=["Valid / recovered","Clear / no target","No signal","Stuck HIGH","Out of range","Unstable"];
const bools=[...sensors.map(s=>s.key),"buzzer","manualCloseA","manualCloseB","entryWithoutHall","waitingForExit"];
const actions=["open_a","close_a","auto_a","open_b","close_b","auto_b","test_buzzer"];
const uint=v=>Number.isInteger(v)&&v>=0&&v<=0xffffffff;
const arr=(v,n,check)=>Array.isArray(v)&&v.length===n&&v.every(check);
function normalize(d,{archive=false}={}){
 if(!d||typeof d!=="object"||!Object.hasOwn(phases,d.phase)||!["open","closed"].includes(d.gate1)||!["open","closed"].includes(d.gate2)||!bools.every(k=>typeof d[k]==="boolean"))return null;
 if(!archive&&(!/^[a-f0-9]{16}$/.test(d.session||"")||!uint(d.stamp)))return null;
 const n={phase:d.phase,gate1:d.gate1,gate2:d.gate2,...Object.fromEntries(bools.map(k=>[k,d[k]]))};
 n.session=typeof d.session==="string"&&/^[a-f0-9]{16}$/.test(d.session)?d.session:null;n.stamp=uint(d.stamp)?d.stamp:null;
 n.commandStamp=uint(d.commandStamp)?d.commandStamp:null;n.commandResult=["applied","blocked","expired","none"].includes(d.commandResult)?d.commandResult:null;
 n.distanceMm=arr(d.distanceMm,3,v=>Number.isInteger(v)&&v>=-1&&v<=2000)?d.distanceMm.slice():null;
 n.sensorHealth=arr(d.sensorHealth,6,v=>Number.isInteger(v)&&v>=0&&v<=2)?d.sensorHealth.slice():null;
 n.echoReason=arr(d.echoReason,3,v=>Number.isInteger(v)&&v>=0&&v<=5)?d.echoReason.slice():null;
 for(const k of ["entryTimeout","exitTimeout"])n[k]=typeof d[k]==="boolean"?d[k]:null;
 return n;
}
function sensorView(s,i){
 let d=s?.distanceMm?.[i],h=s?.sensorHealth?.[i],r=s?.echoReason?.[i];
 return{reading:!s?"—":i<3?d>=0&&d!==undefined?(d/10).toFixed(1)+" cm":d===-1?"Unavailable":"Not reported":s[sensors[i].key]?i===3?"Magnet detected":"Active":"Clear",active:s?.[sensors[i].key],health:h===undefined?"Unknown":health[h],severity:h===2?"danger":h===1?"warning":h===0?"success":"neutral",reason:i<3?r===undefined?"Not reported":reason[r]:h===2?"Check input / timing":h===1?"Check detection sequence":h===0?"No detected warning":"Not reported"};
}
function alerts(s){
 if(!s)return[{severity:"warning",title:"Telemetry unavailable",detail:"Last state is not treated as current. Controls disabled."}];
 const a=[];if(s.entryWithoutHall)a.push({severity:"warning",title:"Train detected without Hall",detail:"IR entry fallback was used."});
 if(s.waitingForExit)a.push({severity:"warning",title:"Waiting for exit / track clear",detail:"Crossing logic is holding for sensor evidence."});
 if(s.entryTimeout)a.push({severity:"danger",title:"IR entry timeout",detail:"Expected entry event was not observed."});
 if(s.exitTimeout)a.push({severity:"danger",title:"IR exit timeout",detail:"Exit event or clearance not completed."});
 if(!s.sensorHealth)a.push({severity:"warning",title:"Diagnostics not reported",detail:"Firmware does not include valid V3 health telemetry."});
 else sensors.forEach((x,i)=>{if(s.sensorHealth[i]>0){let v=sensorView(s,i);a.push({severity:v.severity,title:x.name+" · "+v.health,detail:v.reason});}});
 return a;
}
const FRESH_MS=3500, OFFLINE_MS=15000;
function connectionStatus({started,broker,subscription,age,hasState,waitAge,awaitingFresh=false}){
 if(!started)return {key:"disconnected",label:"Disconnected",severity:"neutral",detail:"Connect to MQTT in Settings."};
 if(!broker)return {key:"broker",label:"Broker reconnecting",severity:"danger",detail:"Browser-to-EMQX connection is unavailable. Check browser internet and broker connectivity."};
 if(subscription==="rejected")return {key:"subscription",label:"Subscription rejected",severity:"danger",detail:"EMQX refused the state topic subscription. Check username permissions and topic."};
 if(subscription!=="accepted")return {key:"subscribing",label:"Subscribing",severity:"warning",detail:"Broker online; waiting for subscription acknowledgement."};
 if(!hasState)return waitAge>=OFFLINE_MS?{key:"offline",label:"No device telemetry",severity:"danger",detail:"Broker and subscription are online, but no valid ESP32 packet has arrived. Check device connection, topic and packet counters."}:{key:"waiting",label:"Waiting for first packet",severity:"warning",detail:"Broker online; waiting for the first valid device packet."};
 if(awaitingFresh&&age<FRESH_MS)return {key:"waiting",label:"Waiting after reconnect",severity:"warning",detail:"Broker has reconnected; waiting for a new valid device packet. Last known readings are stale."};
 if(age<FRESH_MS)return {key:"live",label:"● Live",severity:"success",detail:"Receiving valid device telemetry."};
 if(age<OFFLINE_MS)return {key:"delayed",label:"Delayed",severity:"warning",detail:"Broker online; valid ESP32 telemetry is delayed. Showing last known readings."};
 return {key:"offline",label:"Device telemetry offline",severity:"danger",detail:"Broker online, but no valid device telemetry for at least 15 seconds. Showing last known readings."};
}
function canCommand(s,action,age,operator,pending,consumed){if(!s||!actions.includes(action)||!operator||pending||consumed||age<0||age>=2000||!s.session||!uint(s.stamp))return false;if(action.startsWith("open")||action==="test_buzzer"||action.startsWith("auto"))return s.phase==="idle"&&!s.hall&&!s.irEnter&&!s.irExit&&!s.approachNear;return true;}
function event(at,category,message,extra={}){return {id:globalThis.crypto?.randomUUID?.()||String(at)+Math.random(),at,category,message,...extra};}
function transitions(prev,s,at){if(!prev)return[];const out=[],add=(c,m,x)=>out.push(event(at,c,m,x));
 if(prev.phase!==s.phase){add("train",phases[prev.phase]+" → "+phases[s.phase],{from:prev.phase,to:s.phase});}
 for(const [key,label] of [["gate1","Gate A"],["gate2","Gate B"]])if(prev[key]!==s[key])add("gate",label+" commanded "+s[key]);
 for(const [key,label] of [["manualCloseA","Gate A"],["manualCloseB","Gate B"]])if(prev[key]!==s[key])add("gate",label+(s[key]?" manual hold set":" automatic mode"));
 if(prev.buzzer!==s.buzzer)add("system",s.buzzer?"Buzzer alarm requested":"Buzzer alarm ended");
 sensors.forEach((x,i)=>{if(prev[x.key]!==s[x.key])add("sensor",x.name+(s[x.key]?" detected":" clear"));let a=prev.sensorHealth?.[i],b=s.sensorHealth?.[i];if(a!==b&&b!==undefined)add("sensor",x.name+" health: "+health[b],{fault:b===2});});
 for(const [k,m] of [["entryWithoutHall","Entry detected without Hall"],["entryTimeout","IR entry timeout"],["exitTimeout","IR exit timeout"],["waitingForExit","Waiting for exit / track clear"]])if(prev[k]!==s[k]&&s[k]!==null)add("system",m+(s[k]?"":" cleared"));
 return out;
}
function stats(events,day=new Date()){
 const date=new Date(day);date.setHours(0,0,0,0);const start=+date;date.setDate(date.getDate()+1);const end=+date;
 let trains=0,falseApproach=0,faults=0,sum=0,timed=0,begin=null;const hours=Array(24).fill(0);
 for(const e of [...events].sort((a,b)=>a.at-b.at)){const today=e.at>=start&&e.at<end;
 if(e.category==="system"&&e.gap)begin=null;
 if(e.category==="train"&&e.to==="crossing")begin=e.at;
 if(e.category==="train"&&e.to==="idle"){if(e.from==="crossing"&&today){trains++;hours[new Date(e.at).getHours()]++;if(begin!==null&&e.at>=begin){sum+=(e.at-begin)/1000;timed++;}}else if(e.from==="waiting"&&today)falseApproach++;begin=null;}
 if(today&&e.fault)faults++;
 }
 return{trains,falseApproach,faults,avg:timed?sum/timed:null,hours};
}
return{phases,sensors,health,reason,actions,normalize,sensorView,alerts,canCommand,event,transitions,stats,FRESH_MS,OFFLINE_MS,connectionStatus};
});
