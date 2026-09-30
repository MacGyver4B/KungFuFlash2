// SPDX-License-Identifier: MIT
// Same bounded-block encoder as the working Teensy MPE packer.
export function compressBlock(source){
  const input=Buffer.from(source),out=[],last=new Int32Array(4096);last.fill(-1);
  const extension=n=>{while(n>=255){out.push(255);n-=255;}out.push(n);};
  const key=at=>(Math.imul(input.readUInt32LE(at),0x9e3779b1)>>>20)&4095;
  let at=0,anchor=0;
  while(at<=input.length-12){
    const h=key(at),previous=last[h];last[h]=at;
    if(previous<0||at-previous>65535||input.readUInt32LE(previous)!==input.readUInt32LE(at)){at++;continue;}
    let length=4;while(at+length<input.length-5&&input[previous+length]===input[at+length])length++;
    const literals=at-anchor;out.push((Math.min(literals,15)<<4)|Math.min(length-4,15));
    if(literals>=15)extension(literals-15);for(let i=anchor;i<at;i++)out.push(input[i]);
    const distance=at-previous;out.push(distance&255,distance>>8);if(length>=19)extension(length-19);
    const end=at+length;for(let i=at+1;i<end&&i<=input.length-12;i++)last[key(i)]=i;
    at=end;anchor=at;
  }
  const literals=input.length-anchor;out.push(Math.min(literals,15)<<4);if(literals>=15)extension(literals-15);
  for(let i=anchor;i<input.length;i++)out.push(input[i]);return Buffer.from(out);
}
