const assert=require("node:assert/strict");
const frames=require("./pty_frames")(process.argv[2],false,4);
for(const [w,bg,fg] of [[91,44,96],[100,40,92],[160,40,93],[40,40,37]]){
    const split=Math.floor((w-1)/2);
    const line=(i,y)=>frames.get(w+"-"+i).cells.slice((y-1)*w,y*w);
    const name=(i,y)=>line(i,y).slice(1,split-1).map(c=>c[0]).join("").trim().split(" ")[0];
    const page=i=>Array.from({length:24},(_,j)=>name(i,j+4));
    assert.equal(name(1,27),"file-79");
    assert.equal(name(1,4),"file-56");
    for(const i of [2,3,4,5])assert.deepEqual(page(i),page(1));
    for(const [i,y] of [[1,27],[2,26],[3,12],[4,11],[5,4],[6,4],[7,5]])
        assert(line(i,y)[2].includes("/46/")||line(i,y)[2].includes("/102/")||line(i,y)[2].includes("/103/")||line(i,y)[2].includes("/47/"),"cursor "+w+" "+i);
    assert.equal(name(6,4),"file-55");
    assert.deepEqual(page(6),page(7));
    assert.deepEqual(page(6),page(9));
    assert.deepEqual(page(6),page(10));
    assert.equal(name(11,4),"..");
    assert.equal(name(12,4),"file-00");
    assert.equal(name(13,4),"..");
    for(const [a,b] of [[0,split],[split,w]]){
        let footer=line(1,28).slice(a,b),s=footer.map(c=>c[0]).join("");
        assert.match(s,/^└─+[{] .+ [}]─┘$/u);
        assert(s.includes("3000")||s.includes("2.93"),s);
        assert(footer[s.indexOf("{")].includes("/"+fg+"/"+bg+"/"),s);
        if(w!==40)assert(s.includes(w===160?"Free:":"Свободно:"),s);
        if(!a)console.log(w,s);
    }
}
console.log("PASS independent scrolling, clicks, arrows, paging and themes");
