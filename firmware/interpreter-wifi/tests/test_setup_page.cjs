// Exercise the actual inline setup-page script with a minimal DOM and mocked API.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const html = fs.readFileSync(require('node:path').join(__dirname,'../main/setup.html'),'utf8');
const script = html.match(/<script>([\s\S]*?)<\/script>/)[1];
const elements = {};
for (const id of html.matchAll(/id="([^"]+)"/g)) elements[id[1]]={value:'',textContent:'',checked:false,disabled:id[1]==='save_urls'};
let requests=[],refresh;
let cfg={setup_token:'mock-token',mac:'28:84:85:56:8A:EC',ssid:'original',connected:true,
 upload_interval_sec:20,state_interval_sec:20,heartbeat_interval_sec:300,headway_threshold_sec:1.4,
 primary_upload_interval_sec:20,secondary_upload_interval_sec:60,
 firmware_version:'0.3.0',ota_max_bytes:3145728,ota_busy:false,
 remote_ota:{enabled:false,state:'idle',sequence:0,error:''},
 upload_enabled:true,primary_url:'https://old.example/api',secondary_url:'https://other.example/api'};
const context=vm.createContext({URL,TextEncoder,document:{getElementById:id=>elements[id]},
 setInterval:f=>{refresh=f;},fetch:async(path,options)=>{if(options?.method==='POST'){let body=JSON.parse(options.body);requests.push({path,body,headers:options.headers});cfg={...cfg,...body};}return {ok:true,json:async()=>({...cfg})};}});
vm.runInContext(script,context);
(async()=>{
 for(let i=0;i<40 && elements.save_urls.disabled;i++) await new Promise(resolve=>setTimeout(resolve,5));
 assert.equal(elements.message.textContent,'', 'initial load failed: '+elements.message.textContent);
 assert.equal(elements.primary_url.value,cfg.primary_url);
 assert.equal(elements.secondary_url.value,cfg.secondary_url);
 assert.equal(elements.save_urls.disabled,false);
 elements.vehicle_no.value=' ABC-1234 ';await elements.save_vehicle.onclick();
 assert.deepEqual(requests.at(-1).body,{vehicle_no:'ABC-1234'});
 requests=[];
 elements.primary_url.value='https://destination.example/api';
 elements.secondary_url.value=' https://office.example/ingest/fake-key ';
 await refresh(); // Poll status must not overwrite the user's partially edited fields.
 assert.equal(elements.primary_url.value,'https://destination.example/api');
 await elements.save_urls.onclick();
 assert.deepEqual(requests[0].body,{primary_url:'https://destination.example/api',secondary_url:'https://office.example/ingest/fake-key'});
 assert.equal(requests[0].headers['X-Setup-Token'],'mock-token');
 assert.equal(cfg.ssid,'original');assert.equal(cfg.upload_interval_sec,20);
 const n=requests.length;
 for(const bad of ['http://example.com/api','','https://example.com/a b','https://user:pass@example.com/api','https://example.com/api#x','https://example.com/'+ 'x'.repeat(200)]){
  elements.secondary_url.value=bad;await elements.save_urls.onclick();assert.equal(requests.length,n);assert.equal(elements.save_urls.disabled,false);
 }
 elements.secondary_url.value='https://office.example/ingest/fake-key';
 await elements.save.onclick();
 assert.equal(Object.hasOwn(requests.at(-1).body,'primary_url'),false);
 assert.equal(Object.hasOwn(requests.at(-1).body,'secondary_url'),false);
 assert.equal(requests.at(-1).body.primary_upload_interval_sec,20);
 assert.equal(requests.at(-1).body.secondary_upload_interval_sec,60);
 assert.equal(Object.hasOwn(requests.at(-1).body,'headway_threshold_sec'),false);
 assert.match(elements.firmware_info.textContent,/0.3.0/);
 assert.equal(elements.upload_firmware.disabled,false);
 assert.equal(elements.remote_ota_enabled.checked,false);
 context.confirm=()=>true;
 elements.remote_ota_enabled.checked=true;await elements.save_remote_ota.onclick();
 assert.equal(requests.at(-1).path,'/api/remote-ota');assert.deepEqual(requests.at(-1).body,{enabled:true});
 let sent,headers={},xhr;
 context.confirm=()=>true;
 context.XMLHttpRequest=function(){xhr=this;this.upload={};this.open=(method,path)=>{assert.equal(method,'POST');assert.equal(path,'/api/firmware');};this.setRequestHeader=(k,v)=>headers[k]=v;this.send=f=>sent=f;};
 elements.firmware_file.files=[{name:'bootloader.txt',size:1000}];elements.upload_firmware.onclick();assert.equal(sent,undefined);
 elements.firmware_file.files=[{name:'mobileye_wifi.bin',size:4000000}];elements.upload_firmware.onclick();assert.equal(sent,undefined);
 const binary={name:'mobileye_wifi.bin',size:1100000};elements.firmware_file.files=[binary];elements.upload_firmware.onclick();
 assert.equal(sent,binary);assert.equal(headers['X-Setup-Token'],'mock-token');assert.equal(headers['Content-Type'],'application/octet-stream');
 assert.equal(elements.save.disabled,true);xhr.upload.onprogress({lengthComputable:true,loaded:50,total:100});assert.equal(elements.ota_progress.value,50);
 xhr.status=400;xhr.responseText='Wrong firmware project';xhr.onload();assert.equal(elements.upload_firmware.disabled,false);assert.equal(elements.ota_message.textContent,'Wrong firmware project');
 elements.upload_firmware.onclick();xhr.onerror();assert.match(elements.ota_message.textContent,/結果未知/);assert.equal(elements.save.disabled,false);
 elements.upload_firmware.onclick();xhr.status=200;xhr.responseText='{"ok":true,"rebooting":true}';xhr.onload();assert.match(elements.ota_message.textContent,/驗證成功/);assert.equal(elements.upload_firmware.disabled,true);
 context.fetch=async()=>({ok:false,text:async()=>'NVS write failed'});
 await elements.save_urls.onclick();assert.equal(elements.save_urls.disabled,false);
 assert.equal(elements.message.textContent,'NVS write failed');
 elements.networks.children=[];
 elements.networks.replaceChildren=()=>elements.networks.children=[];
 elements.networks.append=o=>elements.networks.children.push(o);
 context.document.createElement=()=>({value:'',textContent:''});
 context.fetch=async()=>({ok:true,json:async()=>[{ssid:'',rssi:-50},{ssid:'test-ap',rssi:-40}]});
 await elements.scan.onclick();assert.equal(elements.ssid.value,'test-ap');
 assert.equal(elements.networks.children.length,1);assert.match(elements.message.textContent,/找到 1/);
 elements.ssid.value='typed-ap';context.fetch=async()=>({ok:true,json:async()=>[]});
 await elements.scan.onclick();assert.equal(elements.ssid.value,'typed-ap');assert.match(elements.message.textContent,/沒有搜尋到/);
 context.fetch=async()=>{throw new Error('scan busy');};
 await elements.scan.onclick();assert.match(elements.message.textContent,/搜尋失敗/);
 assert.equal(elements.ssid.value,'typed-ap');assert.equal(elements.scan.disabled,false);
 console.log('PASS scan list / hidden name filtering / empty+failure feedback / preserve typed SSID / re-enable');
 console.log('Setup page tests passed: load/save URLs, partial-update isolation, no poll overwrite, validation, API failure.');
})().catch(e=>{console.error(e);process.exitCode=1;});
