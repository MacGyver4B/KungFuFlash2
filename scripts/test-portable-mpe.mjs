// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {spawnSync} from 'node:child_process';
import {crc,packMpe} from './kff-package.mjs';
import {PREFIX,DESCRIPTOR,nativeModule,gameBytes,portableFixture,repairDirectory,mutateMember} from '../mpe/tests/helpers/portable-mpe-fixture.mjs';
const root=path.resolve(import.meta.dirname,'..'),out=path.join(root,'.build/tests/portable-mpe');fs.mkdirSync(out,{recursive:true});
const compiler=process.env.CC??(process.platform==='win32'?'C:/msys64/mingw64/bin/gcc.exe':'gcc'),exe=path.join(out,'reader'+(process.platform==='win32'?'.exe':''));
function run(command,args){const result=spawnSync(command,args,{cwd:root,encoding:'utf8',windowsHide:true,maxBuffer:4e6,timeout:60000,env:{...process.env,PATH:path.dirname(compiler)+path.delimiter+process.env.PATH}});assert.ifError(result.error);assert.equal(result.status,0,result.stdout+result.stderr);return result.stdout.trim();}
run(compiler,['-std=c11','-O2','-static','-UNDEBUG','mpe/tests/portable-mpe-test.c','-o',exe]);
const fixtures=[];
function check(name,bytes,mode='accept'){const file=path.join(out,name+'.MPE');fs.writeFileSync(file,bytes);const scope=run(exe,[file,mode]);fixtures.push({name,mode,bytes:bytes.length,scope});}
for(const compress of [false,true])check('legacy-kfp-'+(compress?'v2':'v1'),packMpe(Buffer.from([1,8,0x60]),nativeModule(),gameBytes(),'MONKEY',{compress}));
const base=portableFixture();check('shared-compressed-and-raw',base.bytes);
check('distinct-target-content',portableFixture({distinct:true}).bytes);
check('sci-title-alias',portableFixture({id:'SCI0VM',nativeId:'SQ3'}).bytes);
check('legacy-teensy-without-kff-target',portableFixture({target:false}).bytes,'reject');
for(const [name,change]of [['wrong-cpu',member=>member.writeUInt32LE(0x56534952,8)],['wrong-abi',member=>member.writeUInt32LE(9,12)],['wrong-title',member=>{member.fill(0,16,32);member.write('LOOM',16);}],['missing-content',member=>{member.fill(0,32,96);member.write('missing.bin',32);}]] )
  check(name,mutateMember(base,'targets/kff2/target.bin',member=>{change(member);member.writeUInt32LE(0,124);member.writeUInt32LE(crc(member),124);}), 'reject');
check('bad-native-entry',mutateMember(base,'targets/kff2/engine.kfm',member=>{member.writeUInt32LE(0x20000001,24);member.writeUInt32LE(0,40);member.writeUInt32LE(crc(member.subarray(0,64)),40);}), 'reject');
const badDescriptor=Buffer.from(base.bytes);badDescriptor[DESCRIPTOR+20]^=1;check('bad-descriptor',badDescriptor,'reject');
const overflow=Buffer.from(base.bytes);overflow.writeUInt32LE(0xfffffff0,PREFIX+68);repairDirectory(overflow);check('entry-overflow',overflow,'reject');
check('truncated',base.bytes.subarray(0,base.bytes.length-1),'reject');
const damaged=Buffer.from(base.bytes);damaged[base.locations.find(entry=>entry.name==='MONKEY.SC4').offset]^=0x80;check('bad-content',damaged,'bad-game');
for(const file of process.argv.slice(2)){
  assert(!fs.realpathSync(file).startsWith(path.join(root,'.build')+path.sep),'Use preserved input packages outside generated test output');
  const scope=run(exe,[fs.realpathSync(file),'accept']);fixtures.push({name:path.basename(file),privateInput:true,scope});
}
const report={passed:true,cases:fixtures.length,fixtures,physicalAcceptance:false};fs.writeFileSync(path.join(out,'report.json'),JSON.stringify(report,null,2)+'\n');console.log('PASS portable MGC1 and legacy KFP1: '+fixtures.length+' fixture cases');
