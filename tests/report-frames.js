const frames=require("./pty_frames")(process.argv[2]);
const assert=require("node:assert/strict");
for(const w of [40,91,160]){
    const en=w===160;
    const screen=i=>frames.get(w+"-"+i).cells.map(c=>c[0]).join("");
    const report=screen(7);
    for(const text of ["4/4","*.sha","SHA1, CRC32",...(en?
        ["Checked: 3","Passed: 2","Mismatched: 1","Not checked: 3","No sums: 1","Missing: 1"]:
        ["Проверено: 3","Успешно: 2","Не совпало: 1","Не проверено: 3","Без сумм: 1","Нет файла: 1"])])
        assert(report.includes(text),w+" "+text+" "+report.slice(0,10*w));
    assert(!report.slice(w,3*w).includes("d.sha"));
    assert(screen(9).includes("SKIP") && screen(9).includes("BAD") && !screen(9).includes("file-00"));
    console.log(w,"PASS batch summary, types, skipped lists, F2");
}
