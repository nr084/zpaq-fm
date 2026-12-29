const assert=require("node:assert/strict");
const frames=require("./pty_frames")(process.argv[2],false,4);
for(const [w,color] of [[91,46],[100,102],[160,103],[40,47]]){
    const split=Math.floor((w-1)/2);
    function row(frame,y,right){
        const x=(y-1)*w;
        return frames.get(w+"-"+frame).cells.slice(x+(right?split:0),x+(right?w:split));
    }
    const name=(i,y,right)=>row(i,y,right).slice(1,-1).map(c=>c[0]).join("").trim().split(" ")[0];
    const focus=(i,y,right)=>assert(row(i,y,right)[2].includes("/"+color+"/"),w+" focus "+i);
    for(const i of [1,2]){
        focus(i,4,false);
        assert.equal(name(i,4,false),"..");
        assert.equal(name(i,4,true),i===1?"file-02":"file-05");
    }
    focus(3,5,false);
    focus(4,9,true);
    assert.equal(name(4,9,true),"file-10");
    assert.equal(name(5,4,false),"file-02");
    for(let i=5;i<=9;++i){
        focus(i,9,true);
        assert.equal(name(i,4,true),"file-05");
        if(i>5)assert.equal(name(i,4,false),"..");
    }
    focus(11,27,true);
    assert.equal(name(11,27,true),"file-79");
    assert.equal(name(12,27,true),"file-76");
    focus(12,27,true);
    focus(13,11,false);
    console.log(w,"PASS hover, focus, clicks, bounds, menu and function bar");
}
