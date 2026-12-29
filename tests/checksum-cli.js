// Pass the new binary and optionally a previous ZPAQ-fm 1.1 binary.
const fs=require('node:fs'),path=require('node:path'),cp=require('node:child_process'),crypto=require('node:crypto'),z=require('node:zlib'),assert=require('node:assert/strict')
const [exe,old]=process.argv.slice(2).map(p=>path.resolve(p))
const root=fs.mkdtempSync(path.join(process.cwd(),'checks-'))
process.chdir(root)
function run(program,args,expected=0){
  const res=cp.spawnSync(program,args,{windowsHide:true,encoding:'utf8',timeout:30000})
  assert.equal(res.status,expected,JSON.stringify([args,res.stderr,res.stdout]))
  return res.stdout
}
const files=['00000000','1 space.txt','Тест с ё ☀.txt',';file','文件.txt','(abc).dat','edge']
const sizes=[0,55,64,1023,1024,1025,262147]
files.forEach((f,i)=>fs.writeFileSync(f,crypto.randomBytes(sizes[i])))
for(const alg of ['CRC32','MD5','SHA1','SHA224','SHA256','SHA384','SHA512','SHA3-224','SHA3-256','SHA3-384','SHA3-512','BLAKE3']){
  const name='check.'+(alg=='CRC32'?'sfv':alg.toLowerCase())
  const args=['--checksum-create',alg,name,...files]
  assert.equal(run(exe,args),'')
  assert.match(run(exe,['--checksum-verify',name]),/OK=7 BAD=0 MISSING=0 ERROR=0/)
  if(alg=='BLAKE3'){
    if(old){
      run(old,['--checksum-create',alg,'legacy.blake3',...files])
      assert.match(run(exe,['--checksum-verify','legacy.blake3']),/OK=7 BAD=0 MISSING=0 ERROR=0/)
    }
    continue
  }
  const lines=fs.readFileSync(name,'utf8').trimEnd().split(/\r?\n/)
  for(const file of files){
    const data=fs.readFileSync(file)
    const expected=alg=='CRC32'?(file.startsWith(';')?'./':'')+file+' '+z.crc32(data).toString(16).padStart(8,'0').toUpperCase():crypto.createHash(alg).update(data).digest('hex')+' *'+file
    assert(lines.includes(expected),expected)
  }
}
fs.writeFileSync('oversize.sha1','x'.repeat(200000))
assert.match(run(exe,['--checksum-verify','oversize.sha1'],2),/ERROR=1/)
fs.writeFileSync('mixed.sha1','\ufeff# test\r\n'+'a'.repeat(40)+' *absent\n'+'b'.repeat(40)+' *edge\nnot hex\n')
assert.match(run(exe,['--checksum-verify','mixed.sha1'],2),/OK=0 BAD=1 MISSING=1 ERROR=1/)
console.log('PASS: 12 algorithms x 7 inputs, UTF-8, block boundaries, malformed/oversize input')
