const assert=require("node:assert/strict");
const log=require("fs").readFileSync(process.argv[2],"utf8");
assert.equal(log.match(/EXIT 0 SOURCE 0/g)?.length,2);
for(const mode of [0,1]){
    const f=i=>log.split("@TEST "+mode+" "+i+"\r\n").pop().split("@TEST")[0];
    const question=mode?"Прервать копирование?":"Stop extraction?";
    for(const i of [3,6,9]){
        assert(f(i).includes(question),mode+" "+i);
        assert(f(i).includes(";41")||f(i).includes("[41;"));
    }
    for(const i of [4,7])assert(!f(i).includes("\x1b["),"spinner over dialog");
    for(const i of [5,8])assert(f(i).includes(mode?"Отмена":"Cancel"));
    // Once Yes is confirmed the next frame is the desktop, not a spinner patch.
    const transition=f(10).split(mode?"Левая панель":"Left panel")[0];
    assert(!transition.includes("[14;10H"),"late spinner after Yes");
    assert(f(10).includes(mode?"Левая панель":"Left panel"));
    console.log("PASS",question,"Enter, mouse, No, Esc, Yes");
}
