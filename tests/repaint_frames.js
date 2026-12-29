const assert=require('node:assert/strict');
const read=require('./pty_frames');
const before=read(process.argv[2],false),after=read(process.argv[3],true);
for(const [key,base] of before){
    const frame=after.get(key);
    // The guest creates file-00 at boot. Only its timestamp may differ.
    const [width,id]=key.split('-').map(Number);
    if(id===13||id===14){
        const start=28*width;
        for(const state of [base,frame]){
            const status=state.cells.slice(start,start+width).map(c=>c[0]).join('');
            if(width===91)console.log(status.trim());
            assert.match(status,/^file-00  \d{4}-\d\d-\d\d \d\d:\d\d  0/);
            for(let offset=9;offset<25;offset++){
                const index=start+offset;
                state.cells[index]=state.cells[index].replace(/^\d/,'#');
            }
        }
    }
    const changes=frame.cells.flatMap((v,i)=>v!==base.cells[i]?[i]:[]);
    if(changes.length){
        const i=changes[0];
        console.log(key,changes.length,i,base.cells[i],frame.cells[i]);
        process.exitCode=1;
    }
    if(key.startsWith('91-'))console.log(key,base.bytes,frame.bytes);
}
