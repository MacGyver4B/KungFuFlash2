// SPDX-License-Identifier: MIT
// Production browser logic; the fixture contains no original game resources.
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {spawnSync} from 'node:child_process';
import {fileURLToPath} from 'node:url';
import crypto from 'node:crypto';
const root=path.resolve(import.meta.dirname,'..');
const child=(p,n)=>path.join(p,n),regular=p=>fs.readFileSync(p);
const sha256=b=>crypto.createHash('sha256').update(b).digest('hex');
const writeJson=(p,v)=>fs.writeFileSync(p,JSON.stringify(v,null,2)+'\n');

export function qualifyBrowser(out,source=root) {
  fs.mkdirSync(out,{recursive:true});
  function body(file,name) {
    const text=regular(child(source,file)).toString();
    const match=new RegExp('^static [^;\\n]*\\b'+name+'\\([^;]*?\\)\\s*\\{','m').exec(text);
    assert(match,'Missing production function '+name);
    const start=match.index,brace=text.indexOf('{',start);
    let end=brace+1,depth=1;
    for(;depth;end++){assert(end<text.length);if(text[end]==='{')depth++;else if(text[end]==='}')depth--;}
    return text.slice(start,end);
  }
  fs.writeFileSync(path.join(out,'filesystem-browser.inc'),['dir_open','dir_read','dir_close'].map(n=>body('firmware/filesystem.c',n)).join('\n'));
  fs.writeFileSync(path.join(out,'browser-wire.inc'),['kff_receive_byte','kff_send_byte'].map(n=>body('firmware/cartridges/kff.c',n)).join('\n')+'\n'+['c64_receive_byte','c64_send_byte','c64_send_data'].map(n=>body('firmware/commands.c',n)).join('\n'));
  fs.writeFileSync(path.join(out,'menu-browser.inc'),['sd_format_size','sd_format_element','sd_send_not_found','sd_send_page','sd_dir_open','sd_handle_dir_next_page','sd_handle_dir_prev_page','sd_handle_select'].map(n=>body('firmware/menu_sd.c',n)).join('\n'));
  fs.writeFileSync(path.join(out,'print-element.inc'),body('launcher/main.c','printElement'));
  fs.writeFileSync(path.join(out,'conio.h'),'#define COLOR_LIGHTGREEN 13\n#define COLOR_LIGHTBLUE 14\n#define COLOR_YELLOW 7\nunsigned char textcolor(unsigned char);\nunsigned char revers(unsigned char);\nvoid cputsxy(unsigned char,unsigned char,const char*);\n');
  const compiler=process.env.CC??(process.platform==='win32'?'C:/msys64/mingw64/bin/gcc.exe':'gcc'),exe=path.join(out,'browser-tests'+(process.platform==='win32'?'.exe':''));
  function run(command,args) {
    const r=spawnSync(command,args,{cwd:root,windowsHide:true,encoding:'utf8',timeout:60000,maxBuffer:2e6,env:{...process.env,PATH:path.dirname(compiler)+path.delimiter+process.env.PATH}});
    assert.ifError(r.error); assert.equal(r.status,0,r.stdout+r.stderr); return r.stdout.trim();
  }
  run(compiler,['-std=gnu11','-O2','-Wall','-Wextra','-funsigned-char','-D__fastcall__=','-I'+source,'-I'+out,child(source,'mpe/tests/browser-test.c'),'-o',exe]);
  const result=run(exe,[]); console.log(result);
  const names=['firmware/menu_sd_sort.h','firmware/menu_sd_sort.c','firmware/menu_sd.h','firmware/menu_sd.c','firmware/filesystem.c','firmware/commands.h','firmware/commands.c','firmware/cartridges/kff.c','launcher/dir.c','launcher/main.c','launcher/screen.h'];
  const report={passed:true,result,sourceHashes:Object.fromEntries(names.map(n=>[n,sha256(regular(child(source,n)))])),physicalAcceptance:false};
  writeJson(path.join(out,'browser-verification.json'),report);
  return report;
}
if (process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)) {
  const out=child(root,'.build/tests/browser');
  const report=qualifyBrowser(out); 
}
