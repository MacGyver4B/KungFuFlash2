// SPDX-License-Identifier: MIT
// Shared firmware/menu builder. Wire protocol remains P20 / ABI 8.
import fs from 'node:fs';
import path from 'node:path';
import assert from 'node:assert/strict';
import {spawnSync} from 'node:child_process';
const root=path.resolve(import.meta.dirname,'..');
export function buildFirmware({out,version='2.P24'}){
 const arm=process.env.ARM_PREFIX??'arm-none-eabi-';
 const cc65=process.env.CC65_HOME;assert(cc65,"Set CC65_HOME to the cc65 SDK");
 const sd=path.join(out,'SD');fs.mkdirSync(sd,{recursive:true});
 const cpu=['-mcpu=cortex-m7','-mthumb','-mfpu=fpv5-d16','-mfloat-abi=hard'];
 const write=(p,b)=>{fs.mkdirSync(path.dirname(p),{recursive:true});fs.writeFileSync(p,b);};
 function run(exe,args,cwd=root){const r=spawnSync(exe,args,{cwd,env:{...process.env,CC65_HOME:cc65,PATH:process.env.PATH},windowsHide:true,encoding:'utf8',maxBuffer:8e6});if(r.status!==0)throw Error(`${path.basename(exe)} failed\n${r.error??''}${r.stdout}${r.stderr}`);return r.stdout;}
// Compile the maintained KFF2 menu and PRG loader from their source.
const launch=path.join(root,'launcher'),lb=path.join(launch,'build');fs.mkdirSync(lb,{recursive:true});
const cc=name=>path.join(cc65,'bin',name+(process.platform==='win32'?'.exe':'')),inc=path.join(root,'3rd_party/libef3usb/src');
const objects=[];
for(const f of ['main','base','screen','dir','kff_data']){const asm=path.join(lb,f+'.s'),obj=path.join(lb,f+'.o');run(cc('cc65'),['-t','c64','-T','-O','--static-locals','-g','-I',launch,'-I',inc,'-DKFF_VER="'+version+'"','-o',asm,f+'.c'],launch);run(cc('ca65'),['-t','c64','-g','-I',launch,'-I',inc,'-o',obj,asm],launch);objects.push(obj);}
for(const f of ['crt0.crt','disk','ef3usb_loader','launcher_asm']){const obj=path.join(lb,f+'.o');run(cc('ca65'),['-t','c64','-g','-I',launch,'-I',inc,'-o',obj,f+'.s'],launch);objects.push(obj);}
const lib=path.join(root,'3rd_party/libef3usb/libef3usb.lib'),libObjects=[];fs.mkdirSync(path.join(out,'libef3usb'),{recursive:true});
for(const f of ['ef3usb_check_cmd','ef3usb_discard_rx','ef3usb_send_data','ef3usb_send_str','ef3usb_fread','ef3usb_fload','ef3usb_fclose']){const obj=path.join(out,'libef3usb',f+'.o');run(cc('ca65'),['-I',inc,'-t','c64','-o',obj,path.join(inc,f+'.s')]);libObjects.push(obj);}
if(fs.existsSync(lib))fs.unlinkSync(lib);run(cc('ar65'),['a',lib,...libObjects]);
const launcherBin=path.join(lb,'KungFuLauncher_v'+version+'.bin');run(cc('ld65'),['-o',launcherBin,'-Ln',launcherBin+'.lbl','-m',launcherBin+'.map','-C','ld.crt.cfg',...objects,'--lib',lib,'-L',path.join(cc65,'lib'),'--lib','c64.lib'],launch);
const fw=path.join(root,'firmware'),fb=path.join(fw,'build');fs.mkdirSync(fb,{recursive:true});
const flags=[...cpu,'-Os','-fwhole-program','-Wall','-ffreestanding','-fsingle-precision-constant','-fomit-frame-pointer','-fdata-sections','-ffunction-sections','-Wno-unused-function','-DSTM32H7xx','-DSTM32H7B0xx','-DKFF_VER="'+version+'"',...['.','stm32h7b0xx','stm32h7b0xx/cmsis','stm32h7b0xx/libusb_stm32','fatfs','cartridges'].map(p=>'-I'+p)];
run(arm+'gcc'+(process.platform==='win32'?'.exe':''),['-c',...flags,'main.c','-o',path.join(fb,'main.o')],fw);
run(arm+'gcc'+(process.platform==='win32'?'.exe':''),['-c',...cpu,'-x','assembler-with-cpp','stm32h7b0xx/startup_stm32h7b0xx.s','-o',path.join(fb,'startup.o')],fw);
const firmwareElf=path.join(fb,'KungFuFlash_v'+version+'.elf');
run(arm+'gcc'+(process.platform==='win32'?'.exe':''),[...cpu,'-nostdlib',path.join(fb,'main.o'),path.join(fb,'startup.o'),'-Wl,--gc-sections','-Tstm32h7b0xx/STM32H7B0VBTx_FLASH.ld','-Wl,-Map='+path.join(fb,'KungFuFlash_v'+version+'.map'),' -o'.trim(),firmwareElf],fw);
const firmwareBin=path.join(fb,'KungFuFlash_v'+version+'.bin');run(arm+'objcopy'+(process.platform==='win32'?'.exe':''),['-O','binary','-S',firmwareElf,firmwareBin]);
const f=fs.readFileSync(firmwareBin),l=fs.readFileSync(launcherBin);assert(f.length<=96*1024);assert.equal(l.length,16*1024);
const upd=Buffer.alloc(128*1024,255);f.copy(upd);l.copy(upd,112*1024);write(path.join(sd,'KungFuFlash_v'+version+'.upd'),upd);
write(path.join(out,'firmware-size.txt'),run(arm+'size'+(process.platform==='win32'?'.exe':''),['-A',firmwareElf]));

return {firmwareBytes:f.length,updater:path.join(sd,'KungFuFlash_v'+version+'.upd')};
}
