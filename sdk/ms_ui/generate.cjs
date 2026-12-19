'use strict';
// Build-time only. LVGL reads immutable flash assets. No SVG parser or heap-backed
// image cache is needed on the MCU. Keep all SVG geometry in theme.js.
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const {Resvg} = require('@resvg/resvg-js');
const {sizes:s, colors:c, icons} = require('./theme.js');
const out = process.argv[2];
const check = out === '--check';
assert(out, 'usage: node generate.cjs <build-dir> | --check');
const header = ['#pragma once', '#include "lvgl.h"'];
const source = ['#include "ms_ui_assets.h"'];
const entries = Object.entries;
let bytes = 0;
for (const [k,v] of entries(c)) {
  assert.match(v, /^#[a-f0-9]{6}$/i);
  header.push('#define MS_UI_COLOR_'+k.toUpperCase()+' 0x'+v.slice(1));
}
for (const [k,v] of entries(s)) {
  assert(Number.isSafeInteger(v) && v>0 && v<=s.screen);
  header.push('#define MS_UI_SIZE_'+k.toUpperCase()+' '+v);
}
assert(s.days+s.status+2*s.edge+s.gap<=s.screen);
assert(s.key>=48 && s.mic>=s.key && s.mic<=s.bar);
assert(s.journey>s.bottom+s.bar && s.dock>=4*s.key+s.mic+4*s.spacing+2);
function render(w,h,body,view=w+' '+h){
  return new Resvg(`<svg xmlns="http://www.w3.org/2000/svg" width="${w}" height="${h}" viewBox="0 0 ${view}">${body}</svg>`).render().pixels;
}
function add(name,w,h,cf,data){
  assert.equal(data.length,w*h*(cf==='A8'?1:3));
  const id='ms_ui_'+name;
  header.push('extern const lv_image_dsc_t '+id+';');
  source.push('static const uint8_t '+id+'_data[] LV_ATTRIBUTE_MEM_ALIGN = {');
  for(let i=0;i<data.length;i+=32)source.push('  '+data.slice(i,i+32).join(',')+',');
  source.push(`};
const lv_image_dsc_t ${id} = {
  .header = {.magic=LV_IMAGE_HEADER_MAGIC, .cf=LV_COLOR_FORMAT_${cf}, .w=${w}, .h=${h}, .stride=${w*(cf==='A8'?1:2)}},
  .data_size=sizeof ${id}_data, .data=${id}_data
};`);
  bytes+=data.length;
}
const small = new Set(['wifi','gear','back','close']);
for(const [key,d] of entries(icons)){
  assert.match(key,/^[a-z]+$/);
  assert.match(d,/^[a-zA-Z0-9., -]+$/);
  const size=small.has(key)?s.small:key==='stars'?s.star:s.icon;
  const pixels=render(size,size,`<path d="${d}" fill="${key==='stars'?'white':'none'}" stroke="white" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"/>`,'24 24');
  const alpha=pixels.filter((_,i)=>i%4===3);
  assert(alpha.some(v=>v>192) && alpha.some(v=>v===0),key);
  add('icon_'+key,size,size,'A8',alpha);
}
// RGB565A8 uses a little-endian color plane followed by a separate alpha plane.
const w=s.wish,h=s.button;
const rgba=render(w,h,`<defs><linearGradient id="g" x1="0" y1="0" x2="1" y2="0.2"><stop stop-color="${c.start}"/><stop offset="1" stop-color="${c.end}"/></linearGradient></defs>
<rect x=".5" y=".5" width="${w-1}" height="${h-1}" rx="${(h-1)/2}" fill="url(#g)" stroke="${c.rim}"/>`);
const data=Buffer.alloc(w*h*3);
for(let i=0;i<w*h;i++){
  const a=rgba[i*4+3];
  const rgb=k=>a?Math.min(255,Math.round(rgba[4*i+k]*255/a)):0;
  data.writeUInt16LE((rgb(0)>>3)<<11 | (rgb(1)>>2)<<5 | rgb(2)>>3, i*2);
  data[2*w*h+i]=a;
}
assert.equal(data[2*w*h],0);
assert.equal(data[2*w*h+Math.floor(w*h/2)+Math.floor(w/2)],255);
add('primary_bg',w,h,'RGB565A8',data);
assert(bytes<=48*1024,'Review flash budget for UI assets');
if(!check){
  fs.mkdirSync(out,{recursive:true});
  for(const [name,lines] of [['ms_ui_assets.h',header],['ms_ui_assets.c',source]]){
    const file=path.join(out,name),content=lines.join('\n')+'\n';
    if(!fs.existsSync(file)||fs.readFileSync(file,'utf8')!==content)fs.writeFileSync(file,content);
  }
}
console.log('ms_ui:',entries(icons).length,'A8 icons and RGB565A8 accent,',bytes,'bytes before link-time removal');
