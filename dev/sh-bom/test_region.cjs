/* Optional local validation: node dev/sh-bom/test_region.cjs <backup> <matching app0 or patch0>
 * Requires Node 22+. Never writes into either folder. */
const fs = require("node:fs");
const path = require("node:path");
const assert = require("node:assert/strict");
const html = fs.readFileSync(path.join(__dirname, "../../tools/BookOfMemories-RegionCheck.html"), "utf8");
const check = new Function(html.split("<script>")[1].split("const folder=document")[0]+";return check;")();
const localFile = (name,bytes) => Object.assign(new Blob([bytes]),{webkitRelativePath:"private-folder/"+name});
function folder(dir) {
  const files=[];
  for(const sub of ["","sce_sys","sce_module"]){
    for(const name of fs.readdirSync(path.join(dir,sub))){
      const rel=(sub?sub+"/":"")+name;
      const full=path.join(dir,rel);
      if(/^(sce_sys\/param\.sfo|eboot\.bin(\.elf)?|sce_module\/(libc|libfios2|libult)\.suprx(\.elf)?|language\.pod)$/i.test(rel)){
        files.push(localFile(rel,fs.readFileSync(full)));
      }else if(!sub && /\.pod$/i.test(name)){
        files.push({webkitRelativePath:"private-folder/"+name,size:fs.statSync(full).size,
          slice(start,end){
            const f=fs.openSync(full,"r"), buf=Buffer.alloc(end-start);
            try {return new Blob([buf.subarray(0,fs.readSync(f,buf,0,buf.length,start))])}
            finally {fs.closeSync(f)}
          }});
      }
    }
  }
  return files;
}
(async()=>{
  const raw=folder(process.argv[2]), installed=folder(process.argv[3]);
  const summary=await check(raw);
  const patch=summary.includes("· update ·"), version=patch?"1.01":"1.00", n=patch?32:31;
  assert(summary.includes(patch?"17/17 equal":"41/41 equal"));
  assert(summary.includes("Executable match unknown"));
  console.log(summary.split("\n").slice(0,3).join("\n"));
  assert(summary.includes("Program layout unavailable"));
  const vita=installed.filter(f=>!f.webkitRelativePath.endsWith(".elf"));
  const meta=await check(vita);
  console.log(meta.split("Equal sizes")[0]);
  assert(meta.includes("matches US "+version+" header"));
  assert(meta.includes(patch?"world\\en\\global1.txt 162187":"world\\en\\global.txt 158755"));
  if(!patch)assert(meta.includes("12 identical to language.pod"));
  const program=installed.find(f=>f.webkitRelativePath.endsWith("eboot.bin.elf"));
  for(const out of [await check(installed),await check(raw,program)]){
    assert(out.includes("Executable matches US "+version));
    assert(out.includes(n+"/"+n+" identical"));
    assert.equal(out.split("identical bytes").length-1,2);
    assert(!out.includes("private-folder"));
  }
  const sfo=Buffer.from(await raw.find(f=>f.webkitRelativePath.endsWith("param.sfo")).arrayBuffer());
  const eu=localFile("sce_sys/param.sfo",Buffer.from(sfo.toString("latin1").replaceAll("PCSE00011","PCSB00115"),"latin1"));
  const input=[eu,localFile("eboot.bin",Buffer.alloc(3807536)),localFile("language.pod",Buffer.alloc(1437989)),
    localFile("private-filename.pod","private-data"),localFile("sce_sys/package/work.bin","private-data")];
  const header=Buffer.from(await vita.find(f=>f.webkitRelativePath.endsWith("eboot.bin")).slice(0,4096).arrayBuffer());
  header.writeUInt32LE(999,header.readUInt32LE(72)+16);
  const alt=await check([eu,localFile("eboot.bin",header),localFile("pp2desnd.pod","audio")]);
  assert(alt.includes("differs from US "+version+" header") && alt.includes("Sound banks · pp2desnd.pod"));
  header.writeUInt32LE(0xffffffff,72);
  assert((await check([eu,localFile("eboot.bin",header)])).includes("Program layout unavailable"));
  const report=await check(input);
  assert(report.includes("PCSB00115") && report.includes("Executable match unknown"));
  assert(!report.includes("private-") && !report.includes("work.bin"));
  if(!patch)assert(report.includes("+1440")&&report.includes("+12836"));
  assert((await check(raw,localFile("truncated.elf","\x7fELF"))).includes("Invalid ELF"));
  assert((await check(raw,localFile("wrong.elf","unrecognized"))).includes("not an ELF"));
  await assert.rejects(check([eu]));
  await assert.rejects(check([eu,...raw]));
  const modified=Buffer.from(await program.arrayBuffer());
  const first=modified.readUInt32LE(28);
  const codeStart=modified.readUInt32LE(first+4);
  const codeAddr=modified.readUInt32LE(first+8);
  const title=patch?0x811ad024:0x81196faa;
  modified[codeStart+title-codeAddr]^=1;
  const different=await check(raw,localFile("changed.elf",modified));
  assert(different.includes("differs") && different.includes((n-1)+"/"+n+" identical"));
  console.log(n+" locations verified. Raw, installed, separate ELF, one changed location, invalid inputs and simulated EU checks passed.");
})().catch(e=>{console.error(e);process.exitCode=1});
