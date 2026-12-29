// Input: log from a 30-row PTY session at 40, 91 and 160 columns.
// F9 → Settings. Open each ZPAQ command, then return with Esc.
const assert = require("node:assert/strict");
const frames = require("./pty_frames")(process.argv[2],false,3,17);
for (const w of [40,91,160]) {
    const initial=frames.get(w+"-0").cells;
    const helpText=id=>{
        const text=frames.get(w+"-"+id).cells.map(c=>c[0]).join("");
        return text.split(w===160?"Setting description":"Описание параметра").pop();
    };
    assert.notEqual(helpText(2),helpText(3),"mouse must change description");
    assert.notEqual(helpText(3),helpText(4),"arrow must change description");
    const labels=w===160 ? ["ZPAQ · Packing","New ZPAQ archives","ZPAQ · History","ZPAQ · Extraction","Checksum algorithm"]
                         : ["ZPAQ · Упаковка","Новые архивы ZPAQ","ZPAQ · История","ZPAQ · Распаковка","Алгоритм контрольных сумм"];
    for(const [k,id] of [2,7,9,11,13].entries()){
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
        const help=k===4?(w===160?"Algorithm description":"Описание алгоритма"):(w===160?"Setting description":"Описание параметра");
        ++bottom;
        assert(text.slice(bottom*w,(bottom+1)*w).includes(help),help);
        assert(text[bottom*w+x]==="┌" && text[bottom*w+right]==="┐");
        assert(text.slice((bottom+1)*w+x+1,(bottom+1)*w+right).trim());
        while(bottom<30 && text[bottom*w+x]!=="└")++bottom;
        assert(bottom<30 && text[bottom*w+right]==="┘");
        for(let i=0;i<initial.length;++i){
            const r=Math.floor(i/w),c=i%w;
            if(r<y || r>bottom || c<x || c>right)
                assert.equal(cells[i],initial[i],w+" cols, frame "+id+", cell "+i);
        }
    }
}
console.log("15 settings frames, backgrounds and borders OK");
