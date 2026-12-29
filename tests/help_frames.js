// Linux PTY captures. See tests/help_pty.c for the two input sequences.
const assert = require("node:assert/strict");
const frames = require("./pty_frames")(process.argv[2]);
const navigation = process.argv[3] === "navigation";
for (const w of [40,91,160]) {
    const cells = i => frames.get(w+"-"+i).cells;
    const screen = i => cells(i).map(c=>c[0]).join("");
    const en = w===160;
    for(let i=0;i<14;i++)assert.equal(cells(i).length,w*30);
    assert(screen(1).includes("2  CRC32"));
    if(navigation){
        const index=screen(1).match(new RegExp(".{"+w+"}","gu"));
        const labels=index.map(l=>l.match(/│ ([0-9A-Z])  /)?.[1]).filter(Boolean);
        assert.equal(labels.join(""),"1234567890S");
        const settings=en?"Settings":"Настройки";
        const keys=en?"Keys and navigation":"Клавиши и навигация";
        assert(screen(2).includes(settings));
        assert(screen(4).includes("Alt+H"));
        assert(screen(5).includes("MISSING"));
        assert(screen(7).includes(en?"Test archives":"Проверка архива"));
        assert(screen(8).includes(en?"History and recovery":"История и восстановление"));
        assert(screen(10).includes(keys));
        assert(screen(11).includes(settings));
        assert(screen(12).includes(keys));
        assert.deepEqual(cells(13),cells(0));
    }else{
        assert(screen(2).includes("Checksums.sfv"));
        assert(screen(4).includes("MISSING"));
        assert.deepEqual(cells(6),cells(0));
        assert(screen(8).includes("CRC32"));
        assert(screen(8).includes(en?"Algorithm description":"Описание алгоритма"));
        assert(screen(9).includes("Checksums.sfv"));
        assert(screen(12).includes(en ? "Passed: 1" : "Успешно: 1"));
        assert(screen(12).includes(en ? "Type: CRC32" : "Тип: CRC32"));
    }
}
console.log((navigation?"Help navigation":"CRC creation and verification")+" passed at 40, 91 and 160 columns");
