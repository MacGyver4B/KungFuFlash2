// SPDX-License-Identifier: MIT
// Synthetic MGC1 directory and target assets. These bytes are never executed.
import {crc} from '../../../scripts/kff-package.mjs';
import {compressBlock} from '../../../scripts/kff-lz4.mjs';
export const PREFIX=0x6070,DESCRIPTOR=0x4070;
export function nativeModule(){
  const code=Buffer.from([0x70,0x47,0,0]),header=Buffer.alloc(64);
  [0x314d464b,8,64,4,0,0,0x24000001,0x24000000,0x24020000,crc(code),0,0,0,0,0,0].forEach((value,i)=>header.writeUInt32LE(value>>>0,i*4));
  header.writeUInt32LE(crc(header),40);return Buffer.concat([header,code]);
}
export function gameBytes(){
  const game=Buffer.alloc(73729,0x5a);let random=123;
  for(let i=32768;i<40960;i++){random=(Math.imul(random,1664525)+1013904223)>>>0;game[i]=random>>>24;}return game;
}
export function portableFixture({target=true,id='MONKEY',nativeId='MONKEY',distinct=false}={}){
  const game=gameBytes(),content=id==='SCI0VM'?'SQ3.SCI':'MONKEY.SC4';
  const native=Buffer.from(game);if(distinct)native[12]^=1;
  const targetContent=distinct?'targets/kff2/game.bin':content;
  const manifest=Buffer.alloc(128);manifest.write('MPT1');manifest.writeUInt16LE(1,4);manifest.writeUInt16LE(128,6);
  manifest.writeUInt32LE(0x3246464b,8);manifest.writeUInt32LE(8,12);manifest.write(nativeId,16);manifest.write(targetContent,32);manifest.write('2.H16-portable',96);manifest.writeUInt32LE(crc(manifest),124);
  const entries=[{name:'engine.mvm',data:Buffer.from('SYNTHETIC FOREIGN ENGINE'),blocked:false},{name:content,data:game,blocked:true}];
  if(target){
    if(distinct)entries.push({name:targetContent,data:native,blocked:true});
    entries.push({name:'targets/kff2/client.prg',data:Buffer.from([1,8,0x60]),blocked:false},{name:'targets/kff2/engine.kfm',data:nativeModule(),blocked:false},{name:'targets/kff2/target.bin',data:manifest,blocked:false});
  }
  entries.sort((a,b)=>a.name.toUpperCase()<b.name.toUpperCase()?-1:1);
  const index=Buffer.alloc(entries.length*128),parts=[],locations=[];let cursor=PREFIX+index.length;
  for(let i=0;i<entries.length;i++){
    const entry=entries[i],at=i*128;index.write(entry.name,at);index.writeUInt32LE(entry.data.length,at+68);index.writeUInt32LE(crc(entry.data),at+80);
    if(entry.blocked){
      const blocks=[];for(let off=0;off<entry.data.length;off+=4096){const raw=entry.data.subarray(off,off+4096),packed=compressBlock(raw);blocks.push({raw,bytes:packed.length<raw.length?packed:raw,compressed:packed.length<raw.length});}
      const table=Buffer.alloc(blocks.length*16);index.writeUInt32LE(1,at+64);index.writeUInt32LE(blocks.length,at+84);index.writeUInt32LE(cursor,at+88);cursor+=table.length;
      const offset=cursor;
      for(let j=0;j<blocks.length;j++){const block=blocks[j];table.writeUInt32LE(cursor,j*16);table.writeUInt32LE((block.bytes.length|(block.compressed?0:0x80000000))>>>0,j*16+4);table.writeUInt32LE(block.raw.length,j*16+8);table.writeUInt32LE(crc(block.raw),j*16+12);cursor+=block.bytes.length;}
      index.writeUInt32LE(offset,at+72);index.writeUInt32LE(cursor-offset,at+76);index.writeUInt32LE(crc(table),at+92);parts.push(table,...blocks.map(block=>block.bytes));locations.push({name:entry.name,offset,bytes:entry.data.length,index:i});
    }else{index.writeUInt32LE(cursor,at+72);index.writeUInt32LE(entry.data.length,at+76);locations.push({name:entry.name,offset:cursor,bytes:entry.data.length,index:i});parts.push(entry.data);cursor+=entry.data.length;}
  }
  const prefix=Buffer.alloc(PREFIX);prefix.write('C64 CARTRIDGE   ');prefix.writeUInt32BE(64,16);prefix.writeUInt16BE(0x100,20);prefix.writeUInt16BE(32,22);prefix[24]=1;
  for(let i=0;i<3;i++){const at=64+i*8208;prefix.write('CHIP',at);prefix.writeUInt32BE(8208,at+4);prefix.writeUInt16BE(i===2?1:0,at+10);prefix.writeUInt16BE(i===1?0xa000:0x8000,at+12);prefix.writeUInt16BE(8192,at+14);}
  const header=prefix.subarray(DESCRIPTOR,DESCRIPTOR+256);header.write('MGC1');header.writeUInt16LE(1,4);header.writeUInt16LE(256,6);
  header.writeUInt32LE(cursor,8);header.writeUInt32LE(1,12);header.writeUInt32LE(4096,16);header.writeUInt32LE(entries.length,20);header.writeUInt32LE(PREFIX,24);header.writeUInt32LE(128,28);header.writeUInt32LE(crc(index),32);
  header.writeUInt32LE(crc(Buffer.concat([prefix.subarray(80,8272),prefix.subarray(8288,16480)])),36);header.writeUInt32LE(entries.findIndex(entry=>entry.name==='engine.mvm'),40);header.writeUInt32LE(entries.findIndex(entry=>entry.name===content),44);
  header.write(id,64);header.write('Synthetic portable package',88);header.write(content,152);header.write('MGC1-enabled firmware',216);header.writeUInt32LE(crc(header),56);
  return {bytes:Buffer.concat([prefix,index,...parts]),content:native,locations};
}
export function repairDirectory(bytes){
  const count=bytes.readUInt32LE(DESCRIPTOR+20);bytes.writeUInt32LE(crc(bytes.subarray(PREFIX,PREFIX+count*128)),DESCRIPTOR+32);
  bytes.writeUInt32LE(0,DESCRIPTOR+56);bytes.writeUInt32LE(crc(bytes.subarray(DESCRIPTOR,DESCRIPTOR+256)),DESCRIPTOR+56);
}
export function mutateMember(fixture,name,change){
  const bytes=Buffer.from(fixture.bytes),entry=fixture.locations.find(entry=>entry.name===name),member=bytes.subarray(entry.offset,entry.offset+entry.bytes);
  change(member);bytes.writeUInt32LE(crc(member),PREFIX+entry.index*128+80);repairDirectory(bytes);return bytes;
}
