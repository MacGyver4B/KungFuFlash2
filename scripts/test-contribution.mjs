// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {spawnSync} from 'node:child_process';
const root=path.resolve(import.meta.dirname,'..'),out=path.join(root,'.build/tests');
fs.mkdirSync(out,{recursive:true});
const text=p=>fs.readFileSync(path.join(root,p),'utf8');
const between=(s,a,b)=>{const start=s.indexOf(a),end=s.indexOf(b,start+a.length);assert(start>=0&&end>start,a);return s.slice(start,end);};
const loader=text('firmware/loader.c').replace(/^__attribute__\(\(section\("\.flash"\),noinline\)\)\r?\n/gm,'');
fs.writeFileSync(path.join(out,'easyflash-loader-under-test.h'),
  between(loader,'static bool crt_load_header(','static bool crt_write_header(')+
  between(loader,'static bool crt_load_chip_header(','static bool crt_write_chip_header(')+
  between(loader,'static void easyflash_rom_close_file(','static void easyflash_rom_cache_loop('));
fs.writeFileSync(path.join(out,'manual-loader-under-test.h'),between(loader,'static bool auto_boot(','static inline bool persist_basic_selection('));
assert(!loader.includes('hos_autoboot_select')&&!loader.includes('#include "mpe_desktop_autoboot.c"'));
const reports=[];
for(const name of ['md16','easyflash','storage','dma-bus','desktop-iec','manual-boot','package-reader']){
  const exe=path.join(out,name+(process.platform==='win32'?'.exe':''));
  const compiler=process.env.CC??(process.platform==='win32'?'C:/msys64/mingw64/bin/gcc.exe':'gcc');
  const run=(command,args)=>{
    const r=spawnSync(command,args,{cwd:root,encoding:'utf8',windowsHide:true,maxBuffer:8e6,
      env:{...process.env,PATH:path.dirname(compiler)+path.delimiter+process.env.PATH}});
    assert.equal(r.status,0,String(r.error??'')+r.stdout+r.stderr);return r.stdout.trim();
  };
  run(compiler,['-O2','-static','-UNDEBUG','-Wno-int-to-pointer-cast','-Wno-pointer-to-int-cast','-I'+root,'-I'+out,'-Ifirmware/fatfs','-Ifirmware/stm32h7b0xx','mpe/tests/'+name+'-test.c','-o',exe]);
  const scope=run(exe,[]);reports.push({name,scope});console.log(scope);
}
fs.writeFileSync(path.join(out,'report.json'),JSON.stringify({passed:true,reports},null,2)+'\n');
