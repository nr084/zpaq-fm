const assert=require("node:assert/strict");
const read=require("./pty_frames");
const frames=read(process.argv[2],true);
for(const width of [91,40,160]){
    const cell=width===40?16:18;
    const box=2*cell+3,left=Math.floor((width-box)/2);
    const get=(id,row)=>frames.get(width+'-'+id).cells.slice(row*width+left,row*width+left+box);
    const text=cells=>cells.map(c=>c[0]).join('');
    for(const [id,index] of [[1,0],[2,1],[3,0],[4,1],[6,1],[7,0],[10,1],[12,0]]){
        const header=text(get(id,13)),row=get(id,14),bottom=text(get(id,15));
        if(id===1)console.log(width,header,text(row),bottom);
        assert(header.startsWith('┌')&&header.endsWith('┐'));
        assert(header.includes(width===160?'Packing engine':'Движок упаковки'));
        assert.equal(bottom,'└'+'─'.repeat(cell)+'┴'+'─'.repeat(cell)+'┘');
        assert.equal(text(row).split('│').length,4);
        for(let i=0;i<2;++i){
            const option=row.slice(1+i*(cell+1),1+i*(cell+1)+cell);
            assert.equal(text(option).trim(),i?'zpaqfranz 66.1':'ZPAQ 7.15');
            assert(option.every(c=>c.includes(i===index?'/93/44/':'/30/47/')),width+' frame '+id);
        }
    }
}
console.log('24 engine selector frames OK');
