"""Lossless texture ZIP importer. Never extract arbitrary member names."""
import hashlib,json,os,re,shutil,sys,tempfile,zipfile
from pathlib import Path
from hd_delta import FILES,apply_delta,digest,require

SIZE=5505024
RECIPE='f4b0fabc8125faf28bc9c34f7860f2f09af58206fbe0f9521505440dd6c6934b'
def sha(data):return hashlib.sha256(data).hexdigest()
def unpack(z,name,limit):
    require(z.getinfo(name).file_size<=limit,'Oversized entry')
    return z.read(name)

def install_maps(z,stage,active,peer,maps):
    import struct,zlib,concurrent.futures as futures
    # Copy validated raw ZIP member streams without re-encoding or losing mip levels.
    def extract(pair):
        path,h=pair
        info=z.getinfo(h)
        require(info.file_size==SIZE and info.compress_type==8 and info.compress_size<=SIZE+65536,'Expected a Deflate texture pack')
        with open(z.filename,'rb') as f:
            f.seek(info.header_offset)
            header=f.read(30)
            require(header[:4]==b'PK\x03\x04','Bad local header')
            n,x=struct.unpack_from('<HH',header,26)
            require(f.read(n)==h.encode(),'Mismatched texture name')
            f.seek(x,1)
            stream=f.read(info.compress_size)
        decoder=zlib.decompressobj(-15)
        packed=decoder.decompress(stream,SIZE+1)
        require(len(packed)==SIZE and decoder.eof and not decoder.unused_data and zlib.crc32(packed)==info.CRC,'Bad texture data')
        raw=bytearray(SIZE)
        for j in range(16):raw[j::16]=packed[j*(SIZE//16):(j+1)*(SIZE//16)]
        require(sha(raw)==h,'Texture checksum failed')
        dst=(stage/path).with_suffix('.hd')
        expected=sha(stream)
        for src in ((active/path).with_suffix('.hd'),(peer/path).with_suffix('.hd')):
            if src.is_file() and src.stat().st_size==len(stream) and digest(src)==expected:
                link(src,dst)
                break
        else:dst.write_bytes(stream)
        require(digest(dst)==expected,'Disk verification failed')
    with futures.ThreadPoolExecutor(max_workers=min(8,os.cpu_count() or 1)) as pool:
        for i,_ in enumerate(pool.map(extract,maps.items()),1):
            if i%32==0:print(f'Verifying compact textures {i*100//len(maps)}% ({i}/{len(maps)})',flush=True)

def install(root,archive):
    home=root/'Textures'
    home.mkdir(exist_ok=True)
    active=home/'Current'
    old=home/'Previous'
    pointer=Path(os.environ.get('LOCALAPPDATA',home))/'BookOfMemories-HD-last.txt'
    peer=Path(pointer.read_text(encoding='utf8')) if pointer.exists() else active
    if not active.exists() and old.exists():old.rename(active)
    with zipfile.ZipFile(archive) as z,tempfile.TemporaryDirectory(dir=home) as tmp:
        stage=Path(tmp)/'new'
        stage.mkdir()
        names=z.namelist()
        require(len(names)==len(set(names)) and len(names)<20000,'Invalid pack index')
        maps=json.loads(unpack(z,'maps.json',2000000))
        require(isinstance(maps,dict) and 0<len(maps)<=10000,'Missing texture list')
        for path,h in maps.items():
            require(re.fullmatch(r'(room2k|cloth2k)/[0-9a-f]{16}\.bc3',path) and re.fullmatch('[0-9a-f]{64}',h),'Invalid texture key')
        # A later pack overrides matching keys only.
        for folder in ('room2k','cloth2k'):
            (stage/folder).mkdir()
            for p in (active/folder).iterdir() if (active/folder).is_dir() else ():
                if p.suffix not in ('.hd','.bc3'):continue
                if folder+'/'+p.stem+'.bc3' not in maps:link(p,stage/folder/p.name)
        if 'manifest.json' in names:
            recipe=Path(tmp)/'recipe'
            (recipe/'blocks').mkdir(parents=True)
            data=unpack(z,'manifest.json',1000000)
            require(sha(data) in (RECIPE, '628d4dfd569bf8a858fe30ee15cf1e83bd920785a30d358575161b64e9430485'),'This pack requires a different launcher version')
            (recipe/'manifest.json').write_bytes(data)
            print('Checking installed game files...',flush=True)
            for rel,row in json.loads(data).items():
                src=root/'Game/fs'/rel
                require(src.is_file() and digest(src)==row['source'],'Requires matching US v1.01 game files: '+rel)
                dst=stage/rel
                dst.parent.mkdir(exist_ok=True,parents=True)
                shutil.copyfile(src,dst)
                for op in row['ops']:
                    if op[0]=='block':
                        part='blocks/'+op[1]+'.z'
                        if not (recipe/part).exists():
                            (recipe/part).write_bytes(unpack(z,part,op[2]+op[2]//100+1024))
            apply_delta(stage,recipe,lambda msg:print(msg,flush=True))
            # Only newly rebuilt, private overlay files. Never compact shared links.
            if os.name=='nt':
                import subprocess
                print('Compressing rebuilt artwork on supported drives...',flush=True)
                tool=Path(os.environ['SystemRoot'])/'System32/compact.exe'
                for rel,row in json.loads(data).items():
                    p=stage/rel
                    try:
                        subprocess.run([str(tool),'/C','/EXE:LZX','/Q',str(p)],
                            stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,
                            creationflags=subprocess.CREATE_NO_WINDOW,check=True)
                    except (OSError,subprocess.CalledProcessError):
                        print('Using ordinary storage for '+rel,flush=True)
                    require(digest(p)==row['target'],'Archive verification failed')

        elif (active/'app0').exists():
            shutil.copytree(active/'app0',stage/'app0',copy_function=link)
        install_maps(z,stage,active,peer,maps)
        count=sum(1 for p in stage.glob('*2k/*') if p.suffix in ('.hd','.bc3'))
        (stage/'ready').write_text(str(count))
        if old.exists():shutil.rmtree(old)
        if active.exists():active.rename(old)
        try:stage.rename(active)
        except Exception:
            if old.exists():old.rename(active)
            raise
        if old.exists():shutil.rmtree(old,ignore_errors=True)
        try:pointer.write_text(str(active),encoding='utf8')
        except OSError:pass
        print('Verified and installed '+str(len(maps))+' textures.',flush=True)

def link(src,dst):
    try:os.link(src,dst)
    except OSError:shutil.copyfile(src,dst)

if __name__=='__main__':
    try:install(Path(sys.argv[1]).resolve(),Path(sys.argv[2]))
    except Exception as e:
        print('Import failed: '+str(e),flush=True)
        sys.exit(1)
