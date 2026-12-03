const assert=require('node:assert/strict'),fs=require('node:fs'),vm=require('node:vm'),path=require('node:path');
const html=fs.readFileSync(path.join(__dirname,'../main/setup.html'),'utf8');
const elements={};for(const m of html.matchAll(/id="([^"]+)"/g))elements[m[1]]={value:'',textContent:'',disabled:false,checked:false};
const cfg={setup_token:'0123456789abcdef0123456789abcdef',management_hostname:'adas-568aec',management_lan_url:'http://192.168.1.20/',management_default_password:true,
 firmware_version:'0.5.0',ota_max_bytes:3145728,remote_ota:{enabled:false,state:'idle',sequence:0,error:''},primary_url:'https://one.example/api',secondary_url:'https://two.example/api'};
let posts=[],refresh,fail=false;
const context=vm.createContext({URL,TextEncoder,document:{getElementById:id=>elements[id]},confirm:()=>true,setInterval:f=>refresh=f,
 fetch:async(url,options)=>{
  if(options?.method==='POST'){posts.push({url,options,body:JSON.parse(options.body)});if(fail)return {ok:false,text:async()=>'NVS write failed'};return {ok:true,json:async()=>({ok:true,reload_required:true})};}
  return {ok:true,json:async()=>cfg};
 }});
vm.runInContext(html.match(/<script>([\s\S]*?)<\/script>/)[1],context);
(async()=>{
 await new Promise(r=>setTimeout(r,10));
 assert.match(elements.lan_access.textContent,/192\.168\.1\.20/);assert.match(elements.lan_access.textContent,/adas-568aec\.local/);assert.match(elements.lan_access.textContent,/預設/);
 assert.equal(elements.save_admin_password.disabled,false);
 elements.admin_old_password.value='admin123456';elements.admin_new_password.value='short';elements.admin_confirm_password.value='short';
 await elements.save_admin_password.onclick();assert.equal(posts.length,0);assert.equal(elements.admin_new_password.value,'');
 elements.admin_old_password.value='admin123456';elements.admin_new_password.value='new-password-123';elements.admin_confirm_password.value='different-password';
 await elements.save_admin_password.onclick();assert.equal(posts.length,0);
 fail=true;elements.admin_old_password.value='admin123456';elements.admin_new_password.value=elements.admin_confirm_password.value='new-password-123';
 await elements.save_admin_password.onclick();assert.match(elements.message.textContent,/NVS write failed/);assert.equal(elements.save_admin_password.disabled,false);
 fail=false;elements.admin_old_password.value='admin123456';elements.admin_new_password.value=elements.admin_confirm_password.value='new-password-123';
 await elements.save_admin_password.onclick();
 assert.equal(posts.at(-1).url,'/api/admin/password');assert.deepEqual(posts.at(-1).body,{old_password:'admin123456',new_password:'new-password-123'});
 assert.equal(posts.at(-1).options.headers['X-Setup-Token'],cfg.setup_token);
 assert.equal(elements.admin_old_password.value,'');assert.equal(elements.admin_new_password.value,'');assert.equal(elements.admin_confirm_password.value,'');
 assert.equal(elements.upload_firmware.disabled,true);assert.equal(elements.save_admin_password.disabled,true);assert.match(elements.message.textContent,/重新整理/);
 await refresh();assert.equal(elements.save_admin_password.disabled,true);
 console.log('PASS LAN URL display / password mismatch+length / API failure / password save+CSRF / clear fields+reload');
})().catch(e=>{console.error(e);process.exitCode=1;});
