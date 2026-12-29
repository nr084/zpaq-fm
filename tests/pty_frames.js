// Compare absolute terminal state after each input, even for sparse writes.
const fs=require('node:fs'),assert=require('node:assert/strict');
function read(path,patches,sessions=3,frameCount=15){
    const log=fs.readFileSync(path,'utf8');
    assert.equal(log.match(/STATUS 0/g)?.length,sessions);
    const frames=new Map();
    let cells,x,y,fg,bg,bold;
    for(const [,width,lang,id,raw] of log.matchAll(/@FRAME (\d+) (\w+) (\d+)\r?\n([\s\S]*?)@END/g)){
        if(id==='0'){cells=Array(30*width).fill('');x=y=0;fg=39;bg=49;bold=false;}
        const written=new Set();
        if(patches){
            if(!raw.includes('\x1b[?25h'))assert(!raw.includes('\x1b[2J'));
            if(id!=='14')assert(!raw.includes('\x1b[?25h'));
            if(id!=='0')assert(!raw.includes('\x1b]0;'));
        }
        for(const [,args,cmd,ch] of raw.replace(/\x1b\][^\x07]*\x07/g,'').matchAll(/\x1b\[([?;\d]*)([a-zA-Z])|([^\r\n])/gu)){
            if(cmd==='H'){let [r,c]=args.split(';');y=Number(r||1)-1;x=Number(c||1)-1;}
            else if(cmd==='h'&&args==='?2026')written.clear();
            else if(cmd==='m'){
                const a=args.split(';').map(Number);
                for(let i=0;i<a.length;i++){
                    let n=a[i];
                    if(n===0){fg=39;bg=49;bold=false;}
                    else if(n===1)bold=true;
                    else if(n===38&&a[i+1]===2){fg=a.slice(i+2,i+5).join(',');i+=4;}
                    else if(n===38&&a[i+1]===5){fg=256+a[i+2];i+=2;}
                    else if(n>=30&&n<=39||n>=90&&n<=97)fg=n;
                    else if(n>=40&&n<=49||n>=100&&n<=107)bg=n;
                }
            }else if(ch){
                const pos=y*width+x++,value=[ch,fg,bg,bold].join('/');
                if(patches){
                    assert(!written.has(pos),'double paint at '+pos);
                    assert.notEqual(cells[pos],value,'unchanged cell '+pos);
                    written.add(pos);
                }
                cells[pos]=value;
            }
        }
        frames.set(width+'-'+id,{cells:cells.slice(),bytes:Buffer.byteLength(raw)});
    }
    assert.equal(frames.size,frameCount*sessions);
    return frames;
}
module.exports=read;
