// SPDX-License-Identifier: MIT
// Run the production EF/EF3 callbacks and SD loader against synthetic CRTs.
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import {spawnSync} from 'node:child_process';
const root=path.resolve(import.meta.dirname,'..'),out=path.join(root,'.build/tests/easyflash-extended');
fs.mkdirSync(out,{recursive:true});
const sha=b=>crypto.createHash('sha256').update(b).digest('hex');
const text=name=>fs.readFileSync(path.join(root,name),'utf8');
function body(source,name){
  const start=source.indexOf('static ',source.lastIndexOf('\n',source.indexOf(name+'(')));
  assert(start>=0,name);const brace=source.indexOf('{',start);let end=brace+1,depth=1;
  for(;depth;end++){assert(end<source.length);if(source[end]==='{')depth++;else if(source[end]==='}')depth--;}
  return source.slice(start,end);
}
const loader=text('firmware/loader.c');
for(const [file,names]of [['easyflash-header-functions.inc',['crt_load_header','crt_load_chip_header','crt_get_offset','crt_load_file']],['easyflash-close-function.inc',['magic_desk_16_close_file']],['easyflash-cache-functions.inc',['magic_desk_16_cache_poll','crt_install_eapi']]])
  fs.writeFileSync(path.join(out,file),names.map(name=>body(loader,name)).join('\n'));
fs.appendFileSync(path.join(out,'easyflash-cache-functions.inc'),'\n'+body(text('firmware/cartridges/cartridge.c'),'crt_install_handler'));
const compiler=process.env.CC??(process.platform==='win32'?'C:/msys64/mingw64/bin/gcc.exe':'gcc');
const exe=path.join(out,'reader'+(process.platform==='win32'?'.exe':''));
function run(command,args){
  const result=spawnSync(command,args,{cwd:root,encoding:'utf8',windowsHide:true,maxBuffer:4e6,timeout:60000,env:{...process.env,PATH:path.dirname(compiler)+path.delimiter+process.env.PATH}});
  assert.ifError(result.error);assert.equal(result.status,0,result.stdout+result.stderr);return result.stdout.trim();
}
run(compiler,['-std=gnu11','-O2','-static','-UNDEBUG','-Wall','-I'+root,'-I'+out,'mpe/tests/easyflash-extended-test.c','-o',exe]);
const fixtures=[];
for(const banks of [64,128,256]){
  const crt=Buffer.alloc(64+banks*2*8208);crt.write('C64 CARTRIDGE   ');crt.writeUInt32BE(64,16);crt.writeUInt16BE(0x100,20);crt.writeUInt16BE(32,22);crt[24]=1;
  for(let bank=0;bank<banks;bank++)for(let half=0;half<2;half++){
    const at=64+(bank*2+half)*8208;crt.write('CHIP',at);crt.writeUInt32BE(8208,at+4);crt.writeUInt16BE(bank,at+10);crt.writeUInt16BE(0x8000+half*8192,at+12);crt.writeUInt16BE(8192,at+14);
    for(let i=0;i<8192;i++)crt[at+16+i]=(bank*29+(i+half*8192)*13+(half?71:0))&255;
  }
  const variants=[{name:'complete',bytes:crt}];
  if(banks>64){
    const chunks=[crt.subarray(0,64)];
    for(let at=64;at<crt.length;at+=8208){
      const bank=crt.readUInt16BE(at+10),low=crt.readUInt16BE(at+12)===0x8000;
      if(bank===70||bank===90||bank===2&&low)continue;
      const packet=Buffer.from(crt.subarray(at,at+8208));
      if(bank===64&&!low){packet.writeUInt16BE(0xe000,12);packet.writeUInt16BE(2,8);}chunks.push(packet);
    }
    variants.push({name:'sparse',bytes:Buffer.concat(chunks)});
  }
  for(const variant of variants){
    const file=path.join(out,'easyflash-'+banks+'-'+variant.name+'.crt');fs.writeFileSync(file,variant.bytes);
    const scope=run(exe,[file,String(banks)]);console.log(variant.name+': '+scope);
    fixtures.push({banks,variant:variant.name,bytes:variant.bytes.length,sha256:sha(variant.bytes),scope});
  }
}
const sources=['firmware/loader.c','firmware/easyflash_extended_loader.c','firmware/cartridges/magic_desk_16.c','firmware/cartridges/easyflash.c','firmware/cartridges/easyflash_3.c','firmware/cartridges/cartridge.c','firmware/main.c','firmware/menu_sd.c','firmware/file_types.h'];
fs.writeFileSync(path.join(out,'report.json'),JSON.stringify({passed:true,fixtures,sourceHashes:Object.fromEntries(sources.map(name=>[name,sha(fs.readFileSync(path.join(root,name)))])),physicalAcceptance:false},null,2)+'\n');
