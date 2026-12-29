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

# Only recipes shipped with this importer may rebuild archives.
PINS = {'eu-full.json': '2721f418f2672c955edf4570f7f045328ffdce0221ef226f8334ac3e05ce44fa', 'eu-update.json': '02a2e58e177ff7c06a37eefe56f330aeb04c0d99f47a5c4925b7fdb139a53a19', 'eu-v2.json': '2a75dd37ea653eba24a68900a0e0a14fd5fa0d41a4a97713a2b23db06f9dfb3b', 'us-full.json': '7a9cb48ed50b011f43eebb7a6f9c0a195f35a45a433da1f40b2e9735b489e8e3', 'us-update.json': 'b70ba4086ff0ecedcc9cf3ceabdaffdef41dbb5ffdd3c0cddaf061c163dbf90e'}
EU_BASE = {"f1ac76a843fd4e7f6c0feb6fa93d87a1c0987b7728c3f33efb60eaad05004093": ["c2834d207f9155c74d7b2796ce51a0b9187251119e1bd40bbc18713045108ee1", "ccb5e6b074733a0dd438ebcd1f361a72e0d3dc15dce2634e8f92b1fbe784e1eb"], "0212c821fca0d4966352add5abab0ba140144e1e252305bdb97068855e62eb73": ["c2834d207f9155c74d7b2796ce51a0b9187251119e1bd40bbc18713045108ee1", "2dbed848c8ca28278c6605dda5a14e737b5db22b81ca507d8240826fb46755d1"], "6007ad340efeae55edf76f017ee28804f27912ffc81935527f6b2ea9745d8b72": ["a1d330a348900ff735ed54662ac0cf89a864e0a4ab51b1acda6989fadf6f94fa", "c1582d3876aef82550360ad9a0a7afb0ecd76487a1e5c8ea5ef46e3802f2bc85"], "ebd40febb8babeedc5f06e2b5a5d182749360fdae9f2cb9e0e4de844a4dd9734": ["2d06447768a1dd50a6fcc53aac8da6f118a460223d5237baa1d9a38748730aad", "1aaeba5af3c67ff5d711932e99f4256f9abe5aa5158c0570dd0afd736e9635ab"], "78d424582db07225247c4a6b917043153ba75749352745fd49a13023a41425d6": ["7ff28b02c3d489091b26c8ba2cbf00ca6aab2e414f24ab791f81aecb6524ddbc", "4494226a8944fdfbc63d1c2aab86a052d3f95a45a9ac183d57dad463936139ed"], "59bf8f05527bb36f9d69b93c159979fc16dde49b45eacc3391c22672a95eb60e": ["c6eade04f4e638228f23fbde11f4467d47e73b50b297e13277c5eafb764c5e1a", "5c660c3abaf5aac9d90ecc135e9281bdbf37381b69a7ac813173fb6d9c0ad61e"]}

def adapt_eu(data,stock):
    rows=json.loads(data)
    general=rows['app0/pp2general.pod']
    if general['source']==stock:
        return data
    require(general['target'] in EU_BASE and EU_BASE[general['target']][0]==stock,
            'Unsupported game archives. Use US or Europe v1.00/v1.01.')
    # The base release lacks the patch artwork archive and has different Flash files.
    # Only signed-off POD layouts with the exact base source and result hashes qualify.
    result={}
    for rel,row in rows.items():
        if not rel.endswith('.pod') or rel=='app0/PP2ART1.POD':
            continue
        if row['target'] in EU_BASE:
            row['source'],row['target']=EU_BASE[row['target']]
        result[rel]=row
    print('European v1.00 detected. Keeping original menus and omitting patch-only artwork.',flush=True)
    return json.dumps(result).encode()

US_BASE_MENU='d5cebf9044d1fcefc21a331586d2c2a971a48ab133c9c9956cb8c81d42494ffb'

def adapt_us(data, root):
    # US 1.00 and 1.01 share the six base POD hashes. Confirm the original
    # game menu before skipping patch-only files, even in a mixed install.
    app=root/'Game/fs/app0'
    menu=app/'flash/Psp2/mainMenu.swf'
    if menu.is_file() and digest(menu)==US_BASE_MENU:
        print('US v1.00 detected. Keeping original menus and omitting patch-only artwork.',flush=True)
        return json.dumps({k:v for k,v in json.loads(data).items()
                           if k.endswith('.pod') and k!='app0/PP2ART1.POD'}).encode()
    return data

def text_offset(path, language):
    """Locate only the duplicate global text name in a POD5 directory."""
    import struct
    with path.open('rb') as f:
        header=f.read(276)
        if len(header)!=276 or header[:4]!=b'POD5':return None
        count,=struct.unpack_from('<I',header,88)
        index,_,size=struct.unpack_from('<III',header,264)
        start=index+32*count
        if start+size>path.stat().st_size:return None
        f.seek(start)
        pos=f.read(size).find(b'world\\'+language+b'\\global.txt\0')
        return None if pos<0 else start+pos+6

def stock_sources(root, temp):
    # Setup on US 1.00 hides duplicate English text under "ex". Restore that
    # directory name only in staging. The recipe still verifies every byte.
    app=root/'Game/fs/app0'
    sources={}
    menu=app/'flash/Psp2/mainMenu.swf'
    if not menu.is_file() or digest(menu)!=US_BASE_MENU:return sources
    for rel in FILES:
        src=root/'Game/fs'/rel
        if not rel.endswith('.pod') or not src.is_file():continue
        offset=text_offset(src,b'ex')
        if offset is None:continue
        copy=temp/src.name
        shutil.copyfile(src,copy)
        with copy.open('r+b') as f:
            f.seek(offset)
            f.write(b'en')
        sources[rel]=copy
    return sources

def select_recipe(z, names, root, sources=None):
    general=(sources or {}).get('app0/pp2general.pod',root/'Game/fs/app0/pp2general.pod')
    if 'texture-update-1.json' in names:
        kind=json.loads(unpack(z,'texture-update-1.json',1024))['kind']
        require(kind in ('full','update'),'Unknown pack type')
        stock=digest(general)
        for region in ('us','eu'):
            name=region+'-'+kind+'.json'
            data=unpack(z,name,1000000)
            require(sha(data)==PINS[name],'Unrecognized region recipe')
            if region=='eu':return adapt_eu(data,stock),kind=='update'
            if json.loads(data)['app0/pp2general.pod']['source']==stock:
                return adapt_us(data,root),kind=='update'
    data=unpack(z,'manifest.json',1000000)
    legacy='628d4dfd569bf8a858fe30ee15cf1e83bd920785a30d358575161b64e9430485'
    require(sha(data) in (RECIPE,legacy),'This pack requires a different launcher version')
    if sha(data)==legacy and digest(general)!=json.loads(data)['app0/pp2general.pod']['source']:
        import base64,zlib
        delta=zlib.decompress(base64.b64decode(EU_V2_DIFF))
        require(len(data)==len(delta),'Unexpected v2 manifest length')
        data=bytes(x^y for x,y in zip(data,delta))
        require(sha(data)==PINS['eu-v2.json'],'Damaged EU compatibility data')
        data=adapt_eu(data,digest(general))
    else: data=adapt_us(data,root)
    return data,False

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
        if 'manifest.json' in names or 'texture-update-1.json' in names:
            recipe=Path(tmp)/'recipe'
            (recipe/'blocks').mkdir(parents=True)
            sources=stock_sources(root,Path(tmp))
            data,update=select_recipe(z,names,root,sources)
            if update and (active/'app0').is_dir():
                # Preserve other overlays. Never write through a shared hard link.
                shutil.copytree(active/'app0',stage/'app0',copy_function=link)
                (stage/'app0/pp2general.pod').unlink(missing_ok=True)
            (recipe/'manifest.json').write_bytes(data)
            print('Checking installed game files...',flush=True)
            for rel,row in json.loads(data).items():
                src=sources.get(rel,root/'Game/fs'/rel)
                require(src.is_file() and digest(src)==row['source'],'Game files do not match the selected region and version: '+rel)
                dst=stage/rel
                dst.parent.mkdir(exist_ok=True,parents=True)
                shutil.copyfile(src,dst)
                for op in row['ops']:
                    if op[0]=='block':
                        part='blocks/'+op[1]+'.z'
                        if not (recipe/part).exists():
                            (recipe/part).write_bytes(unpack(z,part,op[2]+op[2]//100+1024))
            apply_delta(stage,recipe,lambda msg:print(msg,flush=True),update=update)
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

            # Reinstate the language fix after verifying the HD output. Only
            # files rebuilt by this recipe are private, never edit shared links.
            for rel in sources.keys() & json.loads(data).keys():
                path=stage/rel
                offset=text_offset(path,b'en')
                require(offset is not None,'Missing rebuilt text entry: '+rel)
                with path.open('r+b') as f:
                    f.seek(offset)
                    f.write(b'ex')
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

# v2 US and EU recipe JSON have equal length. Store only their byte differences.
# Both ends are pinned by SHA-256. This lets existing owners reuse the v2 ZIP.
EU_V2_DIFF = (
    b'eNrt3dt6o7iCgFEBBsVHXs0cjNOJU3n/txhcV9XTkbJDKnG7ev0X8329axTDsiUDDk4IueKxjttm'
    b'OD0P4XB8KbpTd65iUV76+BiqpmuGPk7rehrH/bqtmksxDSF0z5dwWI2hv7T1rz/rqSrbui7Ox9Ox'
    b'HE9VUYZ62nRhCH1dVKunqqtOmyo8r7riGEOxKcoxXo7NdrWqymFfbMdff9b8czb1IeRbhbgP9Vv/'
    b'EIt9sQmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmS'
    b'JOnzrWKoqybxj0OITTulRtZhG1Zv/1PoY9hkxhVv/+Mu7MdwSY/brd/e0udwGYvMdu7nn/z2/k3n'
    b'3Hbuk/u3zW1nUSf37zI+TplxMbV/U86zqJP7t+my25ncv6GvMtsZE+N2oetz2xkTLs+h6XPbGdsm'
    b'sX+noZg+7jK/Puu8Z2r/Yr3E8zmM+zh9/PUyhP4lt53bxMxdhfqS285twmUXxkvOc5vcv3gJdXpc'
    b'ah793MPX+f8kRm7W+8wKM3WhePsftyH9DM4rU2q5u45LvkLncafMuCr1Ch26OGTGJWduPaRFtyE1'
    b'k34+8/v0uFViBd1lXzHp7Xyex7V9blzq+bvEEJeMG/rc87eNqf2bH2/MjEu+sudxGZfU63MIlyY9'
    b'4+dxbWrmXuqMS3JF213Hjblxyf3LrGjpcfMDzk/EOT0wDTr0bffxcfNEGoohMy45IebtTE/cYpOc'
    b'EPO41/S49CFF/ZKbuPXCiVvH3z9x44KJO+/fa3Zhyjzvsfv4gnadSZtqWrTCbLMrTPoYbZtdKark'
    b'Meg290Rsky+Yy6aYPr4yzfu3z+1f8j33+paUPqjYVjG99E7h5ePj5pk0FemVokq/5c6Pl9nO1IyY'
    b'9++cPqSYxyUPCuuYmYFV+qSlzr1FVNs29YKpY5WegVV6hWm6zAys0odM80H2/uPjdtcX2pgZl3z+'
    b'5nGXJYdMl1MxfXxFmyfEuOSQ4npSlpvw6RXtMub2L6ZOq68TqcgshfvkC22eEJljn33y7HEed8qt'
    b'FLvkQpF5y82cHWeP0TJnV7mzwO181rlLnj0WfW5c6q2syR1jF3HZREqe5b63f6kJ8d6hVvoc4nLO'
    b'TKTMIVN2IiXPOt+ZSMmzzncmUpE5xj5ljgyK9Oszv1CkzpHePYZJn8Znj11DnTwZqOv8SUvqZKDO'
    b'nURkTnbqOvOOlBmXnYBh4TtZZoFppswEjJkFZsq80GL6SKSZMvsX0+9kdZPfzt2SiRQXviPF9EJ4'
    b'GTITKTbr5MnqJfM6y+3fJbd/mZPVS/b5Sx3yrvKHaJlDg/kQbcG5x/XQbp4tCxaK+QWz4JDiulA8'
    b'TrlDmOQEPC87Wc1OwJB+J8tOwMzJajMtWZjeW2C26ee9zo5LPn+Xl2lKX5XMvCNdlpzLvTORivSC'
    b'lp1IRfrU6vKaO6LIHJrnrvYlj7R+viPlDymSVyk2uUPC9BNR5y4aFOlD8zp30aDYJy8a1Nuq//hV'
    b'pncOQcPCQ+zMgtb0uQmYXtCyh9jJQ63V9YOW/ccXtPwHNLlzuVhPfXript8555myaAGNcdnVvq+5'
    b'jJ1e0F673BtL+vX52i9b0OZx48fHPV/HXT5+Sv1zochdTMlc/475qz6ZY5Hc5ZTkycDuOi5+fErM'
    b'S8w+d3CefmnXp/wUTC6h+csiyfekGItFF6TzUzB9/TS/xKQv9+WXmPT14Vg/9h8/mbvOwdzReeZD'
    b'/OwczFyGyc7BzIf4r/nLN8mDitcu81FZ8rLPvH/Tkv27zqQxB5o5PR4zR/VFehGtz9nrG+mj+jF/'
    b'fSN5+j/mrmvtM2+Cyy7Yxk32TTD5BMbtkhVmdx13WTJufsGMS1am1+xZS+ogZn5hn5ddyM6+sDMH'
    b'd/n9Sx/c5fcvd3CQ/+RqF9ITKb2hbfp0tT5l3iLa7FtSGrTNnP5ntzN9elWPue2s028RubOBNn22'
    b'k52AbfpCb9xnJmCb/mw85j7ZaffJQ5G4z3zm3O6XvZO1S48m62XvZCF9evw6LJvwsV424WP97oJW'
    b'rNfJ3++UJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmSJEmS'
    b'JEmSJEmSJN2iUx0v5aFbd8/b4VzU3bo41HVTtl0cD8+X6twNU1idNtNUn/piU3TnOK2Ll008r+Kh'
    b'HqrVrz9rOD/E8Fz3P86PZaxDXzWhW4V6H4a/zkXz13EXj/vVy+ml2E+nonwup8d2fbw87eth/n8c'
    b'h/PfNqwJ4fDOtscyDH/K81A8/NzlXyt//o+Laq6jl41rvvPxyvef5MS4ZTTl8u1svvnxuHDhwoUL'
    b'Fy5cuHDhwuVLXQ4Lt/Ow0OUTj3dYNo4LFy5cuHDhwoULFy5c/iiX684dlo1b5HIdVP6eDz2//PG4'
    b'cOHChQsXLly4cOHC5StdfN7IhQsXLly4cOHChQsXLnfm0ix0aRa63Mt9fFy4cOHChQsXLly4cOHy'
    b'1S7Op7lw4cKFCxcuXLhw4cLlvlzcx8eFCxcuXLhw4cKFCxcuN3GpFt5XVy28j+8zj3dYNo4LFy5c'
    b'uHDhwoULFy5c/igXnzdy4cKFCxcuXLhw4cKFy41c3MfHhQsXLly4cOHChQsXLvfl4nyaCxcuXLhw'
    b'4cKFCxcuXG7j4j4+Lly4cOHChQsXLly4cLkrF3+vnAsXLly4cOHChQsXLlxu4+LzRi5cuHDhwoUL'
    b'Fy5cuHC5Mxf38XHhwoULFy5cuHDhwoXLbVycT3PhwoULFy5cuHDhwoXLfbm4j48LFy5cuHDhwoUL'
    b'Fy5cbuLSLryvrl14H99nHu+wbBwXLly4cOHChQsXLly4fLPLWBbH3H9/7vFCOE9PTYjj9CMO6+OP'
    b'0/n8FMfzNIzPpzjE6ml1XJ9P3UM/9U+npykM43GKL5vHan1ppibUxfDrz+q7KZzDVIz9OD6G1dB1'
    b'49TH6VhX4/Hy13p3Hk6HWMT4HI6Xadpvpn54rov+NRar8DLWRfjor5hWZRiCJEmSJEmSJEmSpD+6'
    b'f/7Zh8V/mCH4HWcuXLhw4cKFy81c/O0sLly4cOHChQsXLly4cLkvF9/xx4ULFy5cuHDhwoULFy43'
    b'cvG3s7hw4cKFCxcuXLhw4cLlvlycT3PhwoULFy5cuHDhwoXLbVzcx8eFCxcuXLhw4cKFCxcu9+RS'
    b'rJfdx3cdt8Tl5+Mt3c7mmx+PCxcuXLhw4cKFCxcuXL7QxeeNXLhw4cKFCxcuXLhw4XJvLu7j48KF'
    b'CxcuXLhw4cKFC5fbuDif5sKFCxcuXLhw4cKFC5f7cnEfHxcuXLhw4cKFCxcuXLjcxMXfK+fChQsX'
    b'Lly4cOHChQuX+3LxeSMXLly4cOHChQsXLly43MjFfXxcuHDhwoULFy5cuHDhcl8uzqe5cOHChQsX'
    b'Lly4cOHC5TYu7uPjwoULFy5cuPxrXMayOOb++73trMvQfYFLOB9Cc+rPp6msT11RlWXdhK5a/SjH'
    b'sD7GIuy71anfrDenqotlWD0MP06brrmcY7FqzpfX/a8/q+/Lfur66rwb42o1dnEfx+aymrf7HM5t'
    b'WTavRTUOL9PLZn6cPkzNS3G8tPG0qkK9jv3u/+9S9d5La3eqFr36JEmSJEmSJP03++dlx7JdPyz+'
    b'YQsvH1drl9X/pyeHyx25VAu/vqpa+LVe87j24Zu3805cIpe3xsU1lzfHVVy4WHetu1/jUll3rS9c'
    b'rLvW3W90CcV67faDN8dVXLh8YFzL5c1xkctb41rrrvWFi3XXuvutLpV11/ry57l8/9d6tb7u7M1x'
    b'kctb45Z9rvYfeL1UXLhYd627X+NSWXetL1ysu9bd73TxuZrrDFxc33V91+dq1hcu1l3rrs/VrC9c'
    b'7svl++/ja93f+Oa4yOWtcdF9wu4T5mLdte4G389gfeFi3bXu/rEuCz9XKxbeV1csvI/vM493WDau'
    b'4sLlA+NaLm+Oi1zeGtdad60vXKy71t1vdamsu9aXP87F7zP4fYZ/t0v0+wx+n4GLdde66/fIrC9c'
    b'rLvW3T/XZen9au6H5cLFfcLuE17o0lp3rS9crLvWXd+LY33h8jkX1xlcZ/C5muuYXFzfte5y8bma'
    b'9YWLdde6e1+fq7kflgsX9wm7T3ihS2vdtb5wse5ad4PvxbG+cPmMS1x4f1xceB9fXHif8Ge2805c'
    b'Ipe3xi37XO0/8HqpuHCx7lp3v8alsu5aX+7IZSyLY+6/33u8pzIMv9/lemReNF2sw/hStFX3UDax'
    b'6Fc/XsciTnV/3hXb5/LS18Ou3Jy7vi+f56077oeHY6zql6os468/aniYRxf1fhViXzXb/VQ00/Hx'
    b'GB7PVb87Natq1Yex2oeiODe7fTifHk5xM47FUIVyqk9/+1k/3w/e26X6rxyKJEmSJEmSJN20+Zt8'
    b'i4ff8zsWb/4wX8/Mhcsf6nKD240Ktxtx4cKFCxcuXLhw4cKFS7huZOFr/Lhw4cKFCxcuXLhw4cLl'
    b'jlycT3PhwoULFy5cuHDhwoXLbVwOC13+/K/x48KFCxcuXLhw4cKFC5d/pUu78P64duF9fO3C+/g+'
    b's51cuHDhwoULFy5cuHDh8m908XkjFy5cuHDhwoULFy5cuNyZi/v4uHDhwoULFy5cuHDhwuU2Ls6n'
    b'uXDhwoULFy5cuHDhwuW+XNzHx4ULFy5cuHDhwoULFy43cfH3yrlw4cKFCxcuXLhw4cLlvlx83siF'
    b'CxcuXLhw4cKFCxcuN3JxHx8XLly4cOHChQsXLly43JeL82kuXLhw4cKFCxcuXLhwuY2L+/i4cOHC'
    b'hQsXLly4cOHC5Z5c2vWy++N+jjssG7fE5VPb+XeXsSyOuf9+7/Hasnr47S5h91CVL8X43FSxrg8v'
    b'4zhWRSiq4aXrXnbDNJ22sY7n/nl8Cg+rcn86XYouTKdNiFU9NmP16886Ho6vux9TV56ncdgch+dL'
    b'2YanvjjXu6LcjqcYzk23f5zC/lgWzbHZHJ+6zbkY/3pdnZrjuProdYWxDOsgSbrL/vHrQ4tvgPeJ'
    b'ABcuXLhw4cKFCxcuXLjcmYs7bbhw4cKFCxcuXLhw4cLlNi7Op7lw4cKFCxcuXLhw4cLlvlzcacOF'
    b'CxcuXLhw4cKFCxcuN3FpF/6F2HbhDXKfebzDsnFcuNyRy//0DQ2Zx3t6Duff7yJJkiRJkiRJkiRJ'
    b'kiRJkiRJkiRJkiRJkiRJkiRJkiRJkiRJkiRJku66/wPhNCM6'
)

if __name__=='__main__':
    try:install(Path(sys.argv[1]).resolve(),Path(sys.argv[2]))
    except Exception as e:
        print('Import failed: '+str(e),flush=True)
        sys.exit(1)
