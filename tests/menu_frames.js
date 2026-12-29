// Check the recorded PTY frames from menu_pty.c, including foreground and background.
const assert=require("node:assert/strict");
const log=require("node:fs").readFileSync(process.argv[2],"utf8");
let screen,base,count=0,fg,bg;
for(const [,width,language,id,raw] of log.matchAll(/@FRAME (\d+) (\w+) (\d+)\r?\n([\s\S]*?)@END/g)){
    const w=Number(width),frame=Number(id);
    if(frame===9)continue;
    if(!frame){screen=Array.from({length:30},()=>Array(w).fill(""));fg=bg=0;}
    let x=0,y=0;
    for(const [,args,cmd,ch] of raw.replace(/\x1b\][^\x07]*\x07/g,"").matchAll(/\x1b\[([?;\d]*)([a-zA-Z])|([^\r\n])/gu)){
        if(cmd==="H"){const a=args.split(";");y=Number(a[0]||1)-1;x=Number(a[1]||1)-1;}
        else if(cmd==="m"){
            for(const a of args.split(";").map(Number)){
                if(!a)fg=bg=0;
                if((a>=30&&a<=39)||(a>=90&&a<=97))fg=a;
                if((a>=40&&a<=49)||(a>=100&&a<=107))bg=a;
            }
        }else if(ch){
            assert(x<w&&y<30,"overflow "+[w,frame,x,y,ch]);
            screen[y][x++]=ch+":"+fg+":"+bg;
        }
    }
    const row=y=>screen[y].map(c=>c[0]).join("");
    if(!frame){
        assert(row(15).includes("file-"));
        base=screen.map(line=>line.slice());
        continue;
    }
    let left=-1,right=-1,bottom=-1;
    if(frame!==8){
        left=screen[1].findIndex(c=>c.endsWith(":30:47")&&c.startsWith("┌"));
        right=screen[1].findIndex(c=>c.endsWith(":30:47")&&c.startsWith("┐"));
        bottom=[0,8,8,12,13,10,8,8][frame];
        assert(left>=0&&right>left,[w,frame,row(1)]);
        assert.equal(screen[bottom][left][0],"└");
        assert.equal(screen[bottom][right][0],"┘");
    }
    for(let r=frame===8?0:1;r<30;r++)for(let c=0;c<w;c++){
        if(r<=bottom&&c>=left&&c<=right)continue;
        assert.equal(screen[r][c],base[r][c],[w,language,frame,r,c].join("/"));
    }
    count++;
}
assert.equal(count,24);
assert.equal(log.match(/STATUS 0/g)?.length,3);
console.log("24 menu frames OK, 3 clean exits");
