const assert=require("node:assert/strict");
const frames=require("./pty_frames")(process.argv[2],true);
for(const w of [91,40,160]){
    const box=Math.min(50,w-2),start=Math.floor((w-box)/2);
    const base=frames.get(w+'-0').cells;
    const en=w===160;
    for(let i=1;i<=12;i++){
        const cells=frames.get(w+'-'+i).cells;
        if(i%2===0){assert.deepEqual(cells,base);continue;}
        const lines=Array.from({length:13},(_,r)=>{
            const pos=(8+r)*w+start;
            return cells.slice(pos,pos+box).map(c=>c[0]).join('');
        });
        if(i===1)console.log(lines.join('\n'));
        for(let j=0;j<cells.length;j++){
            const row=Math.floor(j/w),col=j%w;
            if(row<8||row>20||col<start||col>=start+box)assert.equal(cells[j],base[j]);
        }
        assert(lines[0].includes(en?'About':'О программе'));
        assert(lines[1].includes('Z-PAQ File Manager (ZPAQ-fm) 1.1'));
        assert(lines[2].includes('© nr084'));
        assert.match(lines[4],/libzpaq 7\.15 +Matt Mahoney/);
        assert.match(lines[5],/zpaqfranz 66\.1 +© Franco Corbelli/);
        assert(lines[7].includes('Linux x64'));
        assert.match(lines[8],/^│ +Clang \d+\.\d+\.\d+ +│$/);
        assert.match(lines[9],en?/\d{4}-\d\d-\d\d  \d\d:\d\d:\d\d/:/\d\d\.\d\d\.\d{4}  \d\d:\d\d:\d\d/);
        assert(lines[11].includes(en?'< Close >':'< Закрыть >'));
    }
}
console.log("36 about dialog checks passed");
