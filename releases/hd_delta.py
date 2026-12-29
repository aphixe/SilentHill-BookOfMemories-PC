"""Stock-dependent texture and Flash typography delta. No game or save files outside the allowlist."""
import argparse, hashlib, json, mmap, os, struct, tempfile, zlib
from pathlib import Path

PODS = ['app0/'+n for n in ('pp2art.pod','PP2ART1.POD','pp2general.pod',
    'pp2intro_cinematic_a.pod','pp2intro_cinematic_c.pod','pp2intro_cinematic_d.pod','pp2titlescreentest.pod')]
FLASH = ['app0/flash/Psp2/'+n+'.swf' for n in ('book','charCustomization','hud','mainMenu')]
FILES=PODS+FLASH

def require(test,message):
    if not test:raise ValueError(message)

def digest(path):
    h=hashlib.sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda:f.read(4<<20),b''):h.update(chunk)
    return h.hexdigest()

def directory(data,stride):
    require(data[:4]==b'POD5','Bad archive')
    count=struct.unpack_from('<I',data,88)[0]
    start=struct.unpack_from('<I',data,264)[0]
    names=start+stride*count
    records=[]
    for i in range(count):
        pos=start+i*stride
        ptr,size,offset=struct.unpack_from('<III',data,pos)
        name=data[names+ptr:data.find(b'\0',names+ptr)].lower()
        require(offset+size<=start,'Out of bounds POD record')
        records.append((name,offset,size))
    return start,records

def pod_ops(a,b,stride):
    ad,x=directory(a,stride)
    bd,y=directory(b,stride)
    require(len(x)==len(y) and a[:264]==b[:264] and a[268:276]==b[268:276],'Unexpected POD header')
    changes=[]
    for index,((name,old,size),(name2,new,length)) in enumerate(zip(x,y)):
        require(name==name2,'POD name change')
        if size!=length or a[old:old+size]!=b[new:new+length]:
            require(name.endswith(b'.tex'),'Non-art change '+repr(name))
            changes.append((new,length,old,size,name.decode('ascii')))
    require(changes,'No texture changes')
    yield 'copy',0,264
    yield 'data',b[264:268]
    cursor=source=268
    for new,length,old,size,name in sorted(changes):
        require(new>=cursor,'Overlapping modifications')
        if stride==28:
            if cursor==268:
                require(a[268:ad]==b[268:ad],'Original preload changed')
                yield 'copy',268,ad-268
                cursor=ad
            gap=b[cursor:new]
            require(len(gap)<=64 or len(gap)==5242892,'Unexpected texture padding')
            if gap:yield 'data',gap
        else:
            require(old-source==new-cursor and a[source:old]==b[cursor:new],'Unexpected changes before '+name)
            if old>source:yield 'copy',source,old-source
        yield 'data',b[new:new+length],name
        cursor=new+length
        source=old+size
    if stride==28:
        require(bd-cursor in (0,5242880),'Unexpected trailing texture padding')
        if bd>cursor:yield 'data',b[cursor:bd]
    else:
        require(a[source:ad]==b[cursor:bd],'Unexpected changes after textures')
        if ad>source:yield 'copy',source,ad-source
    # Preserve the original directory except entry lengths and offsets.
    end=0
    for i in range(len(x)):
        s=i*stride+4
        if a[ad+s:ad+s+12]!=b[bd+s:bd+s+12]:
            require(a[ad+end:ad+s]==b[bd+end:bd+s],'Unexpected metadata edit')
            yield 'copy',ad+end,s-end
            yield 'data',b[bd+s:bd+s+12]
            end=s+12
    require(a[ad+end:]==b[bd+end:],'Unexpected directory tail')
    yield 'copy',ad+end,len(a)-ad-end

def tags(buf,pos):
    while pos<len(buf):
        start=pos
        tag=struct.unpack_from('<H',buf,pos)[0]
        pos+=2
        size=tag&63
        if size==63:
            size=struct.unpack_from('<I',buf,pos)[0]
            pos+=4
        require(pos+size<=len(buf),'Truncated SWF tag')
        yield tag>>6,start,pos,pos+size
        pos+=size

def flash_ops(a,b,top=True):
    start=12+((a[8]>>3)*4+12)//8 if top else 4
    if top:
        require(a[:3]==b'FWS' and a[:4]==b[:4] and a[8:start]==b[8:start],'SWF header')
        yield 'copy',0,4
        yield 'data',b[4:8]
        base=8
    else:
        require(a[:4]==b[:4],'Sprite identity')
        base=0
    for (code,s,i,e),(other,t,j,f) in zip(tags(a,start),tags(b,start),strict=True):
        require(code==other,'SWF tag order')
        if a[s:e]==b[t:f]:continue
        require(code in (26,37,39,70),'Unexpected SWF edit '+str(code))
        if s>base:yield 'copy',base,s-base
        if code==39:
            yield 'data',b[t:j]
            for op in flash_ops(a[i:e],b[j:f],False):
                yield ('copy',i+op[1],op[2]) if op[0]=='copy' else op
        else:
            # Only store differing field spans and keep unchanged tag tails in stock.
            left=right=0
            while left<min(e-s,f-t) and a[s+left]==b[t+left]:left+=1
            while right<min(e-s,f-t)-left and a[e-right-1]==b[f-right-1]:right+=1
            if left:yield 'copy',s,left
            if f-right>t+left:yield 'data',b[t+left:f-right]
            if right:yield 'copy',e-right,right
        base=e
    if base<len(a):yield 'copy',base,len(a)-base

def make_delta(stock_fs,target_fs,recipe_dir):
    dst=Path(recipe_dir)
    blobs=dst/'blocks'
    blobs.mkdir(parents=True,exist_ok=True)
    manifest={}
    for rel in FILES:
        old=Path(stock_fs)/rel
        new=Path(target_fs)/rel
        ops=[]
        with old.open('rb') as fp,new.open('rb') as fq,mmap.mmap(fp.fileno(),0,access=mmap.ACCESS_READ) as a,mmap.mmap(fq.fileno(),0,access=mmap.ACCESS_READ) as b:
            it=flash_ops(a,b) if rel in FLASH else pod_ops(a,b,28 if rel.lower().startswith('app0/pp2art') else 32)
            for op in it:
                if op[0]=='copy':ops.append(op);continue
                data=op[1]
                if len(data)<=100:ops.append(('hex',data.hex()));continue
                key=hashlib.sha256(data).hexdigest()
                dest=blobs/(key+'.z')
                if not dest.exists():
                    temp=dest.with_suffix('.tmp')
                    temp.write_bytes(zlib.compress(data,1))
                    temp.replace(dest)
                ops.append(('block',key,len(data),*op[2:]))
            manifest[rel]=dict(source=hashlib.sha256(a).hexdigest(),target=hashlib.sha256(b).hexdigest(),size=len(b),ops=ops)
        print(rel,len(ops),flush=True)
    tmp=dst/'manifest.tmp'
    tmp.write_text(json.dumps(manifest,separators=(',',':')),encoding='utf8')
    tmp.replace(dst/'manifest.json')
    return list(manifest)

def apply_delta(fs_root,recipe_dir,progress=None,*,update=False):
    root=Path(fs_root).resolve()
    folder=Path(recipe_dir)
    manifest=json.loads((folder/'manifest.json').read_text(encoding='utf8'))
    allowed=['app0/pp2general.pod'] if update else FILES
    if not update and set(manifest)==set(PODS)-{'app0/PP2ART1.POD'}:
        allowed=[p for p in PODS if p!='app0/PP2ART1.POD']
    require(set(manifest)==set(allowed),'Unexpected recipe paths')
    todo=[]
    for rel in allowed:
        path=root/rel
        require(path.resolve().is_relative_to(root),'Unexpected file link')
        sha=digest(path)
        if sha==manifest[rel]['target']:continue
        require(sha==manifest[rel]['source'],'Wrong stock file: '+rel)
        todo.append(rel)
    for rel in todo:
        if progress:progress('Rebuilding '+rel)
        path=root/rel
        row=manifest[rel]
        tmp=None
        try:
            with path.open('rb') as src,tempfile.NamedTemporaryFile(dir=path.parent,delete=False) as out:
                tmp=Path(out.name)
                for op in row['ops']:
                    if op[0]=='copy':
                        src.seek(op[1])
                        data=src.read(op[2])
                    elif op[0]=='hex':data=bytes.fromhex(op[1])
                    else:
                        key=op[1]
                        require(op[0]=='block' and len(key)==64 and all(c in '0123456789abcdef' for c in key),'Invalid block')
                        data=zlib.decompressobj().decompress((folder/'blocks'/(key+'.z')).read_bytes(),op[2]+1)
                        require(len(data)==op[2] and hashlib.sha256(data).hexdigest()==key,'Bad recipe block')
                    out.write(data)
            require(tmp.stat().st_size==row['size'] and digest(tmp)==row['target'],'Rebuild failed: '+rel)
            tmp.replace(path)
        finally:
            if tmp is not None:tmp.unlink(missing_ok=True)
    return todo

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    sub=parser.add_subparsers(dest='cmd',required=True)
    for cmd in ('make','apply','verify'):
        p=sub.add_parser(cmd)
        p.add_argument('stock_fs',type=Path)
        if cmd!='apply':p.add_argument('target_fs',type=Path)
        p.add_argument('recipe_dir',type=Path)
    args=parser.parse_args()
    if args.cmd=='apply':apply_delta(args.stock_fs,args.recipe_dir,print)
    elif args.cmd=='make':make_delta(args.stock_fs,args.target_fs,args.recipe_dir)
    else:
        import shutil
        with tempfile.TemporaryDirectory(dir=args.recipe_dir.parent) as temp:
            for rel in FILES:
                path=Path(temp)/rel
                path.parent.mkdir(parents=True,exist_ok=True)
                shutil.copyfile(args.stock_fs/rel,path)
            require(apply_delta(temp,args.recipe_dir,print)==FILES,'Partial rebuild')
            for rel in FILES:require(digest(Path(temp)/rel)==digest(args.target_fs/rel),rel)
            require(not apply_delta(temp,args.recipe_dir),'Non-idempotent recipe')
            print('Verified',len(FILES),'files')
