const assert=require('node:assert/strict');
const read=require('./pty_frames');
let frames=0,checked=0;
for(const [key,{cells}] of read(process.argv[2],true)){
    const [w,id]=key.split('-').map(Number);
    if(![0,1,2,8,12,13].includes(id))continue;
    const split=Math.floor((w-1)/2);
    const style=w===91?'97/44/true':w===40?'255,255,255/44/false':'255,255,255/40/false';
    function check(x,y,glyph){
        assert.equal(cells[y*w+x],glyph+'/'+style,key+' '+x+','+y);
        checked++;
    }
    for(const [left,right] of [[0,split-1],[split,w-1]]){
        check(left,1,'┌');check(right,1,'┐');
        check(left,27,'└');check(right,27,'┘');
        for(let x=left+1;x<right;x++){
            const line=cells.slice(27*w+left,27*w+right+1).map(c=>c[0]).join('');
            const start=line.indexOf('{'),end=line.indexOf('}');
            assert(start>=2 && end===right-left-2,key+' '+line);
            if(x-left<start || x-left>end)check(x,27,'─');
            // Path caption is " /work " at left+2.
            if(x===left+1||x>=left+9)check(x,1,'─');
        }
        for(let y=2;y<27;y++){
            check(left,y,'│');check(right,y,'│');
        }
    }
    frames++;
}
assert.equal(frames,18);
console.log(frames,'frames,',checked,'border cells OK');
