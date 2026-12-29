const frames=require('./pty_frames')(process.argv[2],true);
const assert=require("node:assert/strict");
for(const w of [91,40,160]){
    const split=Math.floor((w-1)/2);
    function listing(id){
        const f=frames.get(w+'-'+id).cells;
        return [0,split].map(x=>[4,5,6].map(y=>f[y*w+x+2][0]).join('')).join('/');
    }
    const start=w===91?'cba/cba':'bca/bac';
    console.log(w,[0,5,9].map(listing));
    assert.equal(listing(0),start);
    assert.equal(listing(5),w===91?'bca/cba':'bca/bac');
    assert.equal(listing(9),'bca/bac');
    // Esc returns to the menu. Check persisted order on the next launch.
    const f=frames.get(w+'-5').cells;
    const pos=(w===91?5:4)*w+2;
    assert(f[pos].includes(w===160?'/41/':'/46/'),f[pos]);
    for(const [id,index,reverse] of [[3,w===91?0:1,w===91],[4,1,false],[7,w===91?0:2,true],[8,2,true],[11,1,false],[12,0,true]]){
        const cells=frames.get(w+"-"+id).cells;
        const x=Math.floor((w-32)/2);
        const row=r=>cells.slice((10+r)*w+x,(10+r)*w+x+32).map(c=>c[0]).join("");
        if(id===4)console.log(Array.from({length:9},(_,i)=>row(i)).join("\n"));
        assert(row(0).includes(w===160?"Sort order":"Порядок сортировки"));
        const labels=w===160?["Name","Size","Date"]:["Имя","Размер","Дата"];
        labels.forEach((name,i)=>assert(row(i+1).includes((i===index?"(*) ":"( ) ")+name),row(i+1)));
        assert(row(5).includes((reverse?"[x] ":"[ ] ")+(w===160?"Reverse":"Обратный")),row(5));
        assert(row(7).includes("< OK >"));
    }
}

