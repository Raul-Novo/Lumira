const assert = require('node:assert/strict');
const test = require('node:test');
const {move, resize} = require('../drag-math.js');
const start={x:280,y:140,w:620,h:420};
const pointerStart={x:360,y:160};
const viewport={w:1600,h:900};
test('click preserves exact position of pointer within title bar',()=>{
 const now={x:510,y:247};
 const result=move(start,pointerStart,now,viewport);
 assert.equal(result.x,430);assert.equal(result.y,227);
 assert.equal(now.x-result.x,pointerStart.x-start.x);
 assert.equal(now.y-result.y,pointerStart.y-start.y);
});
test('window does not jump at pointerdown',()=>{
 assert.deepEqual(move(start,pointerStart,pointerStart,viewport),start);
});
test('window clamps to keep title reachable',()=>{
 assert.equal(move(start,pointerStart,{x:-800,y:-300},viewport).x,-start.w+96);
 assert.equal(move(start,pointerStart,{x:2600,y:1800},viewport).y,viewport.h-42);
});
test('resize uses pointer delta not absolute pointer coordinates',()=>{
 const result=resize(start,pointerStart,{x:440,y:210},viewport);
 assert.deepEqual(result,{x:280,y:140,w:700,h:470});
});
test('resize clamps to available desktop region',()=>{
 const result=resize(start,pointerStart,{x:9999,y:9999},viewport);
 assert.equal(result.w,viewport.w-start.x-4);
 assert.equal(result.h,viewport.h-start.y-4);
});
