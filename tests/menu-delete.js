const assert = require("node:assert/strict");
const frames = require("./pty_frames")(process.argv[2]);
assert(!require("fs").readFileSync(process.argv[2],"utf8").includes("DELETE FAILED"));
for(const w of [200,210,220]){
    const cells = i => frames.get(w+"-"+i).cells;
    const row = (i,y) => cells(i).slice((y-1)*w,y*w);
    const text = i => cells(i).map(c=>c[0]).join("");
    const selected = (i,y) => row(i,y)[30].includes("/93/44/");
    assert(selected(1,3) && selected(2,3),"separator changed selection");
    assert(text(3).includes("*.sha"),"missing verification dialog");
    for(const i of [3,4]) assert(selected(i,13) && !selected(i,3),"wrong menu highlight "+i);
    for(const [i,name] of [[6,"folder"],[7,"next"],[9,"file-01"],[11,"file-06"],[13,"file-02"]]){
        const cursor=cells(i).map((c,k)=>k%w<w/2 && c.includes("/46/")?c[0]:" ").join("");
        assert(cursor.includes(name),w+" frame "+i+" expected "+name+" got "+cursor.replace(/ +/g," "));
    }
    console.log(w,"PASS mouse, separator, Esc, F8 folder, middle, last and group");
}
