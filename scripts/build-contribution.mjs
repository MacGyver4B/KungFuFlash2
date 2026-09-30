// SPDX-License-Identifier: MIT
import fs from 'node:fs';
import path from 'node:path';
import {buildFirmware} from './build-firmware.mjs';
const root=path.resolve(import.meta.dirname,'..'),out=path.join(root,'.build/firmware');
fs.mkdirSync(out,{recursive:true});
const result=buildFirmware({out,version:process.env.KFF_VERSION??'2.C03'});
fs.writeFileSync(path.join(out,'build.json'),JSON.stringify(result,null,2)+'\n');
console.log(JSON.stringify(result,null,2));
