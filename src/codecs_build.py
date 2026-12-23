"""Build selected decoder components from pinned upstream source archives."""
from pathlib import Path
import hashlib, urllib.request, zipfile, subprocess

SOURCES = {
    'libmad': ('sezero/libmad','486f902c6c686eafced3450851849527e29bc7f6',
               '4aad2a3de65f6492c04989b5fb7b2bc3d2f669ae97e3c860dbc2025179a7a922'),
    'pl_mpeg': ('phoboslab/pl_mpeg','c871f2be022ece7ef4f64230b4fb8e1fb9eb6023',
                 '67dd194f9de4af65937c057cf630e5e189e163a0ed9f489de2fcc75ee2117daf')
}
D=Path(__file__).resolve().parent

def extract(out):
    dest=out/'deps'
    dest.mkdir(exist_ok=True)
    for name,(repo,commit,digest) in SOURCES.items():
        archive=out.parent/(name+'.zip')
        if not archive.exists():
            with urllib.request.urlopen(f'https://codeload.github.com/{repo}/zip/{commit}',timeout=45) as src:
                data=src.read()
            if hashlib.sha256(data).hexdigest()!=digest:
                raise ValueError(f'Unexpected {name} download')
            archive.write_bytes(data)
        if hashlib.sha256(archive.read_bytes()).hexdigest()!=digest:
            raise ValueError(f'Unexpected {name} archive')
        with zipfile.ZipFile(archive) as z:
            for info in z.infolist():
                path=Path(info.filename)
                if info.is_dir() or len(path.parts)!=2:continue
                if path.parts[0]!=f'{name}-{commit}':raise ValueError(path)
                if name=='pl_mpeg' and path.name!='pl_mpeg.h':continue
                if name=='libmad' and path.suffix not in ('.h','.c','.dat') and path.name not in ('COPYING','COPYRIGHT','CREDITS'):continue
                (dest/path.name).write_bytes(z.read(info))
    return dest

def compile_decoders(out,zig,flags):
    dest=extract(out)
    args=[zig,'cc',*[s for s in flags if s!='-Werror'],'-fdata-sections','-fwrapv',
          '-DNDEBUG','-DFPM_64BIT','-DHAVE_LIMITS_H','-I',dest,'-I',D/'freestanding']
    objects=[]
    for unit in ('bit','stream','frame','layer12','layer3','huffman','synth','timer','decoders'):
        src=(D if unit=='decoders' else dest)/(unit+'.c')
        obj=unit+'.o'
        subprocess.run([*args,'-c',src,'-o',obj],cwd=out,check=True)
        objects.append(obj)
    return objects
