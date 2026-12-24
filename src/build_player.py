"""Standalone GPL-3.0 SnurkPlayer build. No firmware or CE SDK input.
PE writer adapted from the MAXmade MIPS build tool in build_issue56_repair.py.
"""
import hashlib, io, json, os, struct, subprocess, sys
from pathlib import Path
D=Path(__file__).resolve().parent
if (D.parent/'python-libs').is_dir():
    sys.path.insert(0,str(D.parent/'python-libs'))
import pefile
from elftools.elf.elffile import ELFFile
BASE_ADDRESS=0x10000

def sha(b):return hashlib.sha256(b).hexdigest()
def align(x,n=4096):return (x+n-1)&-n

def link(name,script,OUT,bundled=False):
    zig=Path(os.environ.get('ZIG',D.parent/'build/zig-linux-x86_64-0.13.0/zig'))
    if subprocess.check_output([zig,'version'],text=True).strip()!='0.13.0':
        raise ValueError('Expected Zig 0.13.0')
    flags='-Xclang -target-feature -Xclang +noabicalls -target mipsel-freestanding -march=mips2 -mabi=32 -msoft-float -mno-abicalls -fno-pic -G0 -ffreestanding -fno-builtin -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -fomit-frame-pointer -fshort-wchar -Os -Wall -Wextra -Werror -Wno-unused-function -ffunction-sections'.split()
    extra=[]
    if name=='player':
        from codecs_build import compile_decoders
        extra=['--gc-sections',*compile_decoders(OUT,zig,flags)]
        if bundled:
            from bundled.audio_tables import generate
            generate(OUT/'audio_tables.c')
            flags.append('-DBUNDLED_MP4')
            subprocess.run([zig,'cc',*flags,'-c','audio_tables.c','-o','audio_tables.o'],cwd=OUT,check=True)
            subprocess.run([zig,'cc',*flags,'-c',D/'bundled/ce.c','-o','ce.o'],cwd=OUT,check=True)
            wraps='ff_kbd_window_init_fixed av_log av_log_once av_vlog av_log_get_level avpriv_request_sample avpriv_report_missing_feature av_parse_time av_get_random_seed'
            extra += ['ce.o','ffdecode.o','audio_tables.o',*['--wrap='+s for s in wraps.split()],
                      '--start-group','libavcodec.a','libavutil.a','libm-ce.a','libcompiler_rt.a','--end-group']
    subprocess.run([zig,'cc',*flags,'-c',D/(name+'.c'),'-o',name+'.o'],cwd=OUT,check=True)
    (OUT/(name+'.ld')).write_text(script+' /DISCARD/ : { *(.MIPS.*) *(.reginfo) *(.pdr) *(.comment) *(.note*) *(.eh_frame*) *(.got*) } }')
    subprocess.run([*(['wsl','-d','Ubuntu','--'] if os.name=='nt' else []),'mipsel-linux-gnu-ld','--emit-relocs','-T',name+'.ld','-o',name+'.elf',name+'.o',*extra],cwd=OUT,check=True)
    return (OUT/(name+'.elf')).read_bytes()

def linked_to_pe(raw, groups, sparse=False):
    e=ELFFile(io.BytesIO(raw)); assert e.little_endian and e.elfclass==32 and e['e_machine']=='EM_MIPS'
    syms=e.get_section_by_name('.symtab'); symbols={s.name:int(s['st_value'])for s in syms.iter_symbols()if s.name}
    sections=[]
    for name,flags in [('.text',0x60000020),('.rdata',0x40000040),('.data',0xc0000040),('.bss',0xc0000040)]:
        s=e.get_section_by_name(name)
        if s and s['sh_size']:
            sections.append([name,int(s['sh_addr']),bytearray(s.data()),flags])
    assert sections[0][1]==0x11000
    records=[]
    for sec in e.iter_sections():
        if sec['sh_type']!='SHT_REL':continue
        target=e.get_section(sec['sh_info'])
        if not target['sh_flags']&2:continue
        pending={}
        for r in sec.iter_relocations():
            at=int(r['r_offset']); kind=int(r['r_info_type']);symbol=int(r['r_info_sym'])
            s=next(s for s in sections if s[1]<=at<s[1]+len(s[2]))
            word=struct.unpack_from('<I',s[2],at-s[1])[0]
            if kind==5:pending.setdefault(symbol,[]).append(at)
            elif kind==6:
                records.append((at-BASE_ADDRESS,2,None))
                for h in pending.pop(symbol,[]):records.append((h-BASE_ADDRESS,4,word&65535))
            elif kind==4:records.append((at-BASE_ADDRESS,5,None))
            elif kind==2:records.append((at-BASE_ADDRESS,3,None))
            elif kind!=0:raise ValueError(('unsupported ELF relocation',kind,hex(at)))
        assert not pending,pending
    # A single writable IAT, in enum order, is populated by three descriptors.
    at=align(max(a+len(b)for _,a,b,_ in sections));idata=bytearray(4096)
    cursor=80;descs=[]
    assert len(groups)<=3
    for dll,first,ords in groups:
        lookup=at+cursor;v=struct.pack('<'+'I'*(len(ords)+1),*[0x80000000|o for o in ords],0);idata[cursor:cursor+len(v)]=v;cursor+=len(v)
        name=at+cursor;v=dll.encode()+b'\0';idata[cursor:cursor+len(v)]=v;cursor=align(cursor+len(v),4)
        descs.append(struct.pack('<5I',lookup-BASE_ADDRESS,0,0,name-BASE_ADDRESS,symbols['imports']+first*4-BASE_ADDRESS))
    idata[:20*len(descs)]=b''.join(descs);sections.append(['.idata',at,idata[:align(cursor,512)],0xc0000040]);import_va=at-BASE_ADDRESS
    # Standard MIPS RUNTIME_FUNCTION records, with clang's simple o32 prologues.
    functions=[];pdata=bytearray()
    text=sections[0]
    for s in syms.iter_symbols():
        if s['st_info']['type']!='STT_FUNC' or not s['st_size']:continue
        start=int(s['st_value']);end=start+int(s['st_size']);prolog=start
        w=struct.unpack_from('<I',text[2],start-text[1])[0]
        if w>>16==0x27bd:
            prolog+=4
            while prolog<end:
                w=struct.unpack_from('<I',text[2],prolog-text[1])[0]
                if w>>26!=43 or (w>>21)&31!=29:break
                prolog+=4
        functions.append((start,end,0,0,prolog))
    pdata_at=align(at+len(sections[-1][2]));functions.sort()
    for j,row in enumerate(functions):
        pdata.extend(struct.pack('<5I',*row))
        for k,v in enumerate(row):
            if v:records.append((pdata_at-BASE_ADDRESS+j*20+k*4,3,None))
    sections.append(['.pdata',pdata_at,pdata,0x40000040])
    pages={}
    for addr,kind,extra in sorted(records):
        vals=pages.setdefault(addr&~4095,[]);vals.append((kind<<12)|(addr&4095))
        if kind==4:vals.append(extra)
    reloc=bytearray()
    for page,vals in sorted(pages.items()):
        if len(vals)%2:vals.append(0)
        reloc.extend(struct.pack('<II',page,8+2*len(vals))+struct.pack('<'+'H'*len(vals),*vals))
    reloc_at=align(pdata_at+len(pdata));sections.append(['.reloc',reloc_at,reloc,0x42000040])
    # New PE32 header targeting Windows CE 6, with a MIPS R4000 machine type.
    h=bytearray(0x80+24+224)
    h[:2]=b'MZ'
    struct.pack_into('<I',h,60,0x80)
    struct.pack_into('<4sHHIIIHH',h,0x80,b'PE\0\0',0x166,len(sections),0,0,0,224,0x102)
    opt=0x80+24
    struct.pack_into('<HBB',h,opt,0x10b,9,0)
    struct.pack_into('<HHHHHH',h,opt+40,6,0,0,0,6,0)
    struct.pack_into('<I',h,opt+92,16)
    p=pefile.PE(data=bytes(h)+bytes(1024-len(h)),fast_load=True)
    fh=p.FILE_HEADER;oh=p.OPTIONAL_HEADER
    def field(obj,key,fmt,value):struct.pack_into(fmt,h,obj.get_field_absolute_offset(key),value)
    field(fh,'NumberOfSections','<H',len(sections));field(fh,'TimeDateStamp','<I',0);field(fh,'Characteristics','<H',0x102)
    field(fh,'PointerToSymbolTable','<I',0);field(fh,'NumberOfSymbols','<I',0)
    vals={'SizeOfCode':align(len(sections[0][2]),512),'SizeOfInitializedData':sum(align(len(x[2]),512)for x in sections[1:]),
          'SizeOfUninitializedData':0,'AddressOfEntryPoint':symbols['entry']-BASE_ADDRESS,'BaseOfCode':0x1000,
          'BaseOfData':sections[1][1]-BASE_ADDRESS,'ImageBase':BASE_ADDRESS,'SectionAlignment':4096,'FileAlignment':512,
          'SizeOfImage':align(reloc_at+len(reloc))-BASE_ADDRESS,'SizeOfHeaders':1024,'CheckSum':0,
          'SizeOfStackReserve':0x10000,'SizeOfStackCommit':0x1000,'SizeOfHeapReserve':0x10000,'SizeOfHeapCommit':0x1000}
    if sparse:
        # FFmpeg reserves large FFT tables in .bss. Let the loader zero them.
        n=next(len(data) for name,_,data,_ in sections if name=='.bss')
        vals['SizeOfInitializedData']-=align(n,512)
        vals['SizeOfUninitializedData']=n
        vals['SizeOfStackReserve']=0x40000
    for k,v in vals.items():field(oh,k,'<I',v)
    field(oh,'Subsystem','<H',9);field(oh,'DllCharacteristics','<H',0)
    for d in oh.DATA_DIRECTORY:struct.pack_into('<II',h,d.get_file_offset(),0,0)
    for n,va,size in [(1,import_va,80),(3,pdata_at-BASE_ADDRESS,len(pdata)),(5,reloc_at-BASE_ADDRESS,len(reloc))]:struct.pack_into('<II',h,oh.DATA_DIRECTORY[n].get_file_offset(),va,size)
    off=1024;headers=bytearray()
    for name,addr,value,flags in sections:
        if sparse and name=='.bss':
            assert not any(value)
            headers.extend(struct.pack('<8s8I',name.encode(),len(value),addr-BASE_ADDRESS,0,0,0,0,0,0xc0000080))
            continue
        size=align(len(value),512);headers.extend(struct.pack('<8s8I',name.encode(),len(value),addr-BASE_ADDRESS,size,off,0,0,0,flags));off+=size
    h.extend(headers);assert len(h)<=1024;h.extend(bytes(1024-len(h)))
    for name,_,value,_ in sections:
        if sparse and name=='.bss':continue
        h.extend(value);h.extend(bytes(align(len(h),512)-len(h)))
    out=bytes(h);p=pefile.PE(data=out)
    assert p.FILE_HEADER.Machine==0x166 and p.OPTIONAL_HEADER.Subsystem==9
    imported=[i.ordinal for d in p.DIRECTORY_ENTRY_IMPORT for i in d.imports];assert imported==[o for dll,start,ords in groups for o in ords],imported
    assert len(set(a for a,k,c in records))==len(records)
    return out,dict(symbols={k:v for k,v in symbols.items()if not k.startswith('$')},relocations=len(records),functions=len(functions),section_count=len(sections))

def player(OUT,bundled=False):
    raw=link('player','ENTRY(entry)\nSECTIONS { . = 0x11000; .text : { *(.text*) } . = ALIGN(4096); .rdata : { *(.rodata*) } . = ALIGN(4096); .data : { *(.data*) *(.sdata*) } . = ALIGN(4096); .bss : { *(.bss*) *(.sbss*) *(COMMON) }',OUT,bundled)
    groups=[['coredll.dll', 0, [1231, 168, 170, 173, 172, 553, 535, 496, 246, 265, 262, 263, 864, 859, 702, 701, 858, 399, 385, 387, 386, 390, 384, 826, 555, 516]], ['ole32.dll', 26, [8, 3, 15]], ['coredll.dll', 29, [1044, 1046, 1047, 1041]]]
    if bundled:groups[-1][2].extend([1018,1054,6,653,729,1147,1403,1404,1405,392,388,389,171,176,175,708,709,938,166,895,912,945,921,923,924,517,90,910,911,905,975,908,907,167,181,180])
    out,info=linked_to_pe(raw,groups,bundled)
    p=pefile.PE(data=out)
    b=bytearray(out)
    struct.pack_into('<I',b,p.OPTIONAL_HEADER.get_field_absolute_offset('CheckSum'),p.generate_checksum())
    (OUT/'SnurkPlayer.exe').write_bytes(b)
    return dict(sha=sha(b),groups=groups,**info)

if __name__=='__main__':
    out=D.parent/'build/out'
    out.mkdir(parents=True,exist_ok=True)
    info=player(out,True)
    (out/'player.json').write_text(json.dumps(info,indent=2)+'\n')
    print(info['sha'])
