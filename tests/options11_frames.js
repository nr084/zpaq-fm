// Input: log from a 30-row PTY session at 40, 91 and 160 columns.
// Frame 0 is the desktop. F9, Right x3, Up, Enter opens ZPAQ options.
// Open each group in turn with Enter, returning with Esc and advancing with Down.
const assert = require("node:assert/strict");
const frames = require("./pty_frames")(process.argv[2]);
for (const w of [40,91,160]) {
    const initial=frames.get(w+"-0").cells;
    const labels=w===160 ? ["ZPAQ options","Packing","History","Extraction and search","Advanced"]
                         : ["Параметры ZPAQ","Упаковка","История","Распаковка и поиск","Дополнительно"];
    for(const [k,id] of [2,3,5,7,9].entries()){
        const cells=frames.get(w+"-"+id).cells;
        const text=cells.map(c=>c[0]).join("");
        const at=text.indexOf(" "+labels[k]+" ");
        assert(at>=0,labels[k]);
        const start=text.lastIndexOf("┌",at);
        const end=text.indexOf("┐",at);
        const x=start%w,y=Math.floor(start/w),right=end%w;
        let bottom=y;
        while(bottom<30 && text[bottom*w+x]!=="└")++bottom;
        assert(x<right && bottom<30 && text[bottom*w+right]==="┘");
        for(let i=0;i<initial.length;++i){
            const r=Math.floor(i/w),c=i%w;
            if(r<y || r>bottom || c<x || c>right)
                assert.equal(cells[i],initial[i],w+" cols, frame "+id+", cell "+i);
        }
    }
}
console.log("15 settings frames, backgrounds and borders OK");
