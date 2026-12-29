const assert=require("node:assert/strict");
const frames=require("./pty_frames")(process.argv[2],true);
for(const [w,firstAlg,nextAlg,firstLevel,nextLevel] of [
    [91,"SHA1","SHA256",3,4],
    [40,"SHA256","SHA512",4,5],
    [160,"SHA1","SHA256",6,0]
]){
    for(const [id,value] of [[1,firstAlg],[2,nextAlg],[4,nextAlg],[7,firstLevel],[8,nextLevel],[10,nextLevel]]){
        const {cells}=frames.get(w+'-'+id);
        const labels=[];
        for(let row=0; row<30; ++row){
            const text=cells.slice(row*w,(row+1)*w).map(c=>c.includes('/97/44/') && c[0]!=='│'?c[0]:' ').join('').trim();
            if(text)labels.push(text);
        }
        assert(labels.some(label=>typeof value==='number'?label.startsWith(value+' '):label===value),
            [w,id,value,labels].join(' / '));
    }
    console.log(w,firstAlg,'->',nextAlg,firstLevel,'->',nextLevel,'OK');
}


