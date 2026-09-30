// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import {compressBlock} from './kff-lz4.mjs';
export function crc(b){let c=0xffffffff;for(const v of b){c^=v;for(let n=0;n<8;n++)c=(c>>>1)^((0-(c&1))&0xedb88320);}return (~c)>>>0;}
export function packMpe(client,module,game,gameId='MONKEY',{compress=gameId!=='DOOM'}={}){
 assert(['MONKEY','LOOM','DOOM','SQ3','COLONEL','LSL2','HAMSTEROS'].includes(gameId),'Unsupported KFF2 game');
 assert(client.length>=3&&client.length<=0x1800&&client.readUInt16LE()===0x0801);
 assert(module.length>=64&&module.readUInt32LE()===0x314d464b);
 assert(game.length>0&&game.length<=64*1024*1024);
 const header=Buffer.alloc(128),moduleOffset=128+client.length,gameOffset=moduleOffset+module.length;
 const blocks=[];
 if(compress)for(let offset=0;offset<game.length;offset+=4096){const raw=game.subarray(offset,offset+4096),packed=compressBlock(raw),compressed=packed.length<raw.length;blocks.push({raw,data:compressed?packed:raw,compressed});}
 const useCompressed=compress&&blocks.reduce((n,b)=>n+16+b.data.length,0)<game.length+4*Math.ceil(game.length/4096);
 const chunks=[header,client,module];let length=gameOffset;
 if(useCompressed){const table=Buffer.alloc(blocks.length*16);length+=table.length;
   for(const [i,b]of blocks.entries()){table.writeUInt32LE(length,i*16);table.writeUInt32LE((b.data.length|(b.compressed?0:0x80000000))>>>0,i*16+4);table.writeUInt32LE(b.raw.length,i*16+8);table.writeUInt32LE(crc(b.raw),i*16+12);length+=b.data.length;}
   header.writeUInt32LE(crc(table),80);chunks.push(table,...blocks.map(b=>b.data));
 }else{
 for(let offset=0;offset<game.length;offset+=4096){const block=game.subarray(offset,offset+4096),sum=Buffer.alloc(4);sum.writeUInt32LE(crc(block));chunks.push(sum,block);}
 length+=game.length+4*Math.ceil(game.length/4096);
 }
 assert(length<=64*1024*1024);
 [0x3150464b,useCompressed?2:1,128,length,0x3246464b,128,client.length,crc(client),moduleOffset,module.length,crc(module),gameOffset,game.length,crc(game),4096,0].forEach((v,i)=>header.writeUInt32LE(v>>>0,4*i));
 header.write(gameId,64);header.writeUInt32LE(crc(header),60);
 return Buffer.concat(chunks);
}
