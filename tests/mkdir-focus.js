const assert = require("node:assert/strict");
const frames = require("./pty_frames")(process.argv[2]);
assert(!require("fs").readFileSync(process.argv[2],"utf8").includes("MKDIR FAILED"));
for(const w of [200,210,220]){
    for(const [i,name] of [[1,"folder"],[3,"middle"],[5,"new"],[7,"new"],[10,"z-final"],[11,".."],[13,"right-panel"]]){
        const cells=frames.get(w+"-"+i).cells;
        const cursor=cells.map((c,k)=>(k%w<w/2)===(i<11) && c.includes("/46/")?c[0]:" ").join("");
        assert(cursor.includes(name),w+" frame "+i+" expected "+name+" got "+cursor.replace(/ +/g," "));
        if(i===3||i===10||i===13)for(const right of [true,false]){
            const panel=cells.map((c,k)=>(k%w>=w/2)===right?c[0]:" ").join("");
            assert(panel.includes(name) && panel.includes("file-07"));
        }
    }
    console.log(w,"PASS F7, nested, Esc, File menu, both panels");
}
