"""Exercise actual CE MIPS code, replacing only OS and device calls."""
import io, json, struct, subprocess
from pathlib import Path
import pefile, hashlib
OUT=Path(__file__).resolve().parents[1]/"build/out"
def sha(b):return hashlib.sha256(b).hexdigest()
from PIL import Image
from imageio_ffmpeg import get_ffmpeg_exe
from unicorn import Uc,UC_ARCH_MIPS,UC_MODE_MIPS32,UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_PC,UC_MIPS_REG_0

G=0x40000000
STOP=G+0x100
STACK=G+0x1ff000
PATH=G+0x1000
DLG=G+0x4000
SRC=G+0x10000
COPY=G+0xb0000
def wide(s):return (s+'\0').encode('utf-16le')
def relocated(raw,delta):
    """Architectural MIPS relocations, using raw HIGHADJ companion words."""
    pe=pefile.PE(data=raw,fast_load=True);out=bytearray(raw);d=pe.OPTIONAL_HEADER.DATA_DIRECTORY[5]
    table=pe.get_data(d.VirtualAddress,d.Size);pos=0
    while pos<len(table):
        page,n=struct.unpack_from('<II',table,pos);vals=struct.unpack_from('<'+str((n-8)//2)+'H',table,pos+8)
        i=0
        while i<len(vals):
            entry=vals[i];kind=entry>>12;i+=1
            if kind==0:continue
            off=pe.get_offset_from_rva(page+(entry&4095));word=struct.unpack_from('<I',out,off)[0]
            if kind==2:struct.pack_into('<H',out,off,((word&65535)+delta)&65535)
            elif kind==3:struct.pack_into('<I',out,off,(word+delta)&0xffffffff)
            elif kind==4:
                companion=vals[i];i+=1
                signed=companion if companion<32768 else companion-65536
                high=(((word&65535)<<16)+signed+delta+32768)>>16
                struct.pack_into('<H',out,off,high&65535)
            elif kind==5:
                assert word>>26 in (2,3),f'Stale jump relocation at {off:x}'
                value=(((word&0x3ffffff)<<2)+delta)>>2
                struct.pack_into('<I',out,off,(word&0xfc000000)|(value&0x3ffffff))
            else:raise AssertionError(f'Unsupported relocation {kind}')
        pos+=n
    struct.pack_into('<I',out,pe.OPTIONAL_HEADER.get_field_absolute_offset('ImageBase'),0x10000+delta)
    return bytes(out)

class VM:
    def __init__(self,name,delta,out=OUT):
        self.delta=delta
        raw=(out/name).read_bytes()
        meta=json.loads((out/'player.json').read_text())
        assert sha(raw)==meta['sha']
        p=pefile.PE(data=relocated(raw,delta) if delta else raw,fast_load=True)
        self.u=u=Uc(UC_ARCH_MIPS,UC_MODE_MIPS32)
        u.mem_map(65536+delta,p.OPTIONAL_HEADER.SizeOfImage)
        u.mem_write(65536+delta,p.get_memory_mapped_image())
        u.mem_map(G,0x200000)
        self.calls={}
        self.tick=0
        self.errors=[]
        self.entry=p.OPTIONAL_HEADER.AddressOfEntryPoint+65536+delta
        def handler(cpu,pc,size,user):
            if pc&7:return
            f=self.calls[pc]
            ans=f()
            self.set(2,ans or 0)
        u.hook_add(UC_HOOK_CODE,handler,begin=G+0x200,end=G+0xfff)
    def reg(self,n):return self.u.reg_read(UC_MIPS_REG_0+n)
    def set(self,n,val):self.u.reg_write(UC_MIPS_REG_0+n,val)
    def read(self,a,n):return bytes(self.u.mem_read(a,n))
    def get(self,a):return int.from_bytes(self.read(a,4),'little')
    def text(self,a):return self.read(a,520).decode('utf-16le','replace').split('\0')[0]
    def put(self,a,v):self.u.mem_write(a,struct.pack('<I',v) if isinstance(v,int) else v)
    def hook(self,addr,f):
        at=G+0x200+8*len(self.calls)
        self.calls[at]=f
        self.put(at,struct.pack('<II',0x03e00008,0))
        self.put(addr,at)
    def run(self,pc,*args,until=STOP,long_clip=False):
        self.set(29,STACK);self.set(31,STOP)
        for i,v in enumerate(args):self.set(i+4,v)
        self.u.emu_start(pc,until,count=40_000_000_000 if long_clip else 350_000_000)
        assert self.u.reg_read(UC_MIPS_REG_PC)==until,hex(self.u.reg_read(UC_MIPS_REG_PC))
        return self.reg(2)
    def read_file(self):
        want=self.reg(6)
        b=self.data[self.pos:self.pos+want]
        self.put(self.reg(5),b)
        self.put(self.reg(7),len(b))
        self.pos+=len(b)
        return 1
    def advance(self):
        self.tick+=self.reg(4)

def playback(data,delta,*,stop=False,fail=False,capture=None,graph=None,bundled=False,extension=None,clock=None,draw_ms=0,long_clip=False,events=(),storage=None,mtime=1,focus_until=None,readonly=False,disconnect=None,srt=None,sidecars=None,dib=False,clip=True,device_error=0,diagnostics=False):
    out=OUT
    m=VM('SnurkPlayer.exe',delta,out)
    m.put(PATH,wide(r'\MD\Media\Test Clip.'+(extension or ('MP4' if graph is not None or bundled else 'avi'))))
    m.pos=0;m.data=data
    images=[];pcm=bytearray();closed=[]
    events=list(events)
    if storage is None:storage={}
    m.epoch=m.audio_start=0
    m.paused=None
    m.last_error=0
    m.stopping=0
    def log(name,value):
        if capture is not None:capture.setdefault(name,[]).append(value)
    fac=G+0x2000;img=fac+256
    m.put(fac,fac+32);m.put(img,img+32)
    m.hook(fac+40,lambda:0);m.hook(img+40,lambda:0)
    def make():
        assert m.reg(4)==fac and m.reg(7)==0
        im=Image.open(io.BytesIO(m.read(m.reg(5),m.reg(6))))
        im.load()
        if im.size==(400,80) and m.reg(6)==96054:
            log('art',im.convert('RGB'))
        elif capture is not None:capture.setdefault('video',[]).append(im.convert('RGB').tobytes())
        m.size=im.size
        m.put(m.get(m.reg(29)+16),img)
    m.clip=480
    def video_frame(rect):
        images.append(m.size)
        log('bottom',min(rect[3],m.clip))
        if capture is not None:
            capture.setdefault('times',[]).append(m.tick)
            capture['size']=m.size
        m.tick+=draw_ms(m.tick) if callable(draw_ms) else draw_ms
    def draw():
        assert m.reg(4)==img and m.reg(5)==9
        rect=struct.unpack('<4I',m.read(m.reg(6),16))
        if rect in [(0,320,800,480),(0,160,800,320)]:
            assert m.clip==480
            log('panels',(m.tick,rect))
            return
        video_frame(rect)
    def create_dib():
        info=m.read(m.reg(5),52)
        size,w,h,format_,mode,*fields=struct.unpack('<13I',info)
        assert size==40 and format_==0x100001 and mode==3 and fields[-3:]==[0xf800,0x7e0,0x1f]
        log('dib', (w,h))
        if hasattr(m,'buffer'):
            if dib=='lowmem':return 0
            m.original=(m.buffer,m.stride,m.dib_size)
        m.dib_size=w,h
        m.stride=(2*w+3)&~3
        m.buffer=allocate(m.stride*h)
        m.put(m.reg(7),m.buffer)
        return 22 if hasattr(m,'original') else 21
    def blit():
        height,dc,x,y,w,h,rop=struct.unpack('<7I',m.read(m.reg(29)+16,28))
        assert dc==20 and w>0 and h>0 and x+w<=m.dib_size[0] and y+h<=m.dib_size[1] and rop==0xcc0020
        assert m.reg(5)+m.reg(7)<=800 and m.reg(6)+height<=480
        log('regions',(x,y,w,h,m.reg(5),m.reg(6),m.reg(7),height))
        log('blits',m.tick)
        if dib=='fail':return 0
        m.size=m.dib_size
        log('transfer',(w,h,m.reg(7),height))
        if capture is not None:
            im=Image.frombytes('RGB',m.size,m.read(m.buffer,m.stride*m.dib_size[1]),'raw','BGR;16',m.stride,-1)
            log('video',im.tobytes())
            if hasattr(m,'original'):
                buf,stride,sz=m.original
                raw=Image.frombytes('RGB',sz,m.read(buf,stride*sz[1]),'raw','BGR;16',stride,-1)
                log('original',raw.tobytes())
        video_frame((m.reg(5),m.reg(6),m.reg(5)+m.reg(7),m.reg(6)+height))
        return 1
    def intersect():
        assert m.reg(4)==9 and m.reg(5)==m.reg(6)==0 and m.reg(7)==800
        m.clip=m.get(m.reg(29)+16)
        assert 0<m.clip<=480
        return 2
    def restore():
        m.clip=480
        return 1
    def fill_rect():
        log('clears',(m.reg(5),m.reg(6),m.reg(7),m.get(m.reg(29)+16)))
        return 1
    m.hook(fac+52,make);m.hook(img+56,draw)
    def seek():
        m.pos=m.reg(5)+(m.get(m.reg(6))<<32 if m.reg(6) else 0)
        log("seeks",m.pos)
        return m.pos&0xffffffff
    def file_size():
        size=len(srt) if m.reg(4)==13 else len(data)
        if m.reg(5):m.put(m.reg(5),size>>32)
        return size&0xffffffff
    def draw_text():
        text=m.text(m.reg(5))
        h=32*(text.count('\n')+1)
        if m.get(m.reg(29)+16)&0x400:
            m.put(m.reg(7)+12,h)
            log('measurements',(m.tick,text))
        elif m.color==0xffffff:
            log('captions',(m.tick,text))
        return h
    def open_wave():
        log("devices",m.reg(5))
        if device_error and m.reg(5)==0:return device_error
        fmt=m.reg(6)
        m.rate,m.align=struct.unpack_from('<I4xH',m.read(fmt+4,10))
        m.put(m.reg(4),8)
        log("formats",(m.tick,m.rate,m.align))
        return 0
    def position():
        if clock is None:return 8
        elapsed=(m.tick if m.paused is None else m.paused)-m.epoch
        assert m.reg(4)==8 and m.reg(6)==12
        if clock in ('milliseconds','bytes','queued'):
            frames=min(elapsed*m.rate//1000,(len(pcm)-m.audio_start)//m.align)
            if clock=='milliseconds':kind,value=1,min(elapsed,((len(pcm)-m.audio_start)//m.align)*1000//m.rate)
            elif clock=='bytes':kind,value=4,frames*m.align
            else:kind,value=2,frames
        else:
            kind,value=clock(m.tick)
        m.put(m.reg(5),struct.pack('<III',kind,value,0))
        return 0
    def wave():
        q=m.reg(5)
        pcm.extend(m.read(m.get(q),m.get(q+4)))
        m.put(q+16,3)
    def message(kind,x=0,y=0):
        m.put(m.reg(4),struct.pack('<8I',7,kind,x if kind==0x100 else 0,
                                  (x&65535)|((y&65535)<<16),m.tick,0,0,0))
        return 1
    def peek():
        if events and events[0][0]<=m.tick:
            event=events.pop(0)
            log('events',event)
            return message(*event[1:])
        if graph is not None and graph.get('touch') and graph.get('running'):
            m.put(m.reg(4)+4,0x201);return 1
        if stop and len(images)==2:
            m.stopping+=1
            if m.stopping==1:return message(0x201,400,200)
            if m.stopping==2:return message(0x201,744,440)
            raise AssertionError('Close button did not exit')
        return 0
    def create():
        if graph is not None:
            return mock_graph(m,graph)
        assert m.read(m.reg(4),16)==bytes.fromhex('a8bd7a322b07d3119d7b0000f81ef32e')
        m.put(m.get(m.reg(29)+16),fac)
    plain=srt
    entries=iter((sidecars or {}).items())
    def find(first=False):
        if first:
            assert m.text(m.reg(4))==m.text(PATH)[:-3]+'*.srt'
        else:assert m.reg(4)==15
        row=next(entries,None)
        if not row:return 0xffffffff if first else 0
        name,content=row
        m.put(m.reg(5),struct.pack('<10I',*([0]*8),len(content),0)+wide(name))
        return 15 if first else 1
    def opened():
        nonlocal srt
        name=m.text(m.reg(4))
        if name.startswith("\\MD\\MAXmade\\logs\\snurk-"):
            assert name.endswith(".txt") and len(name.rsplit("-",1)[1])==12
            assert m.reg(5)==0x40000000 and m.get(m.reg(29)+16)==1
            return 14 if diagnostics else 0xffffffff
        if name==m.text(PATH)[:-3]+'srt':
            srt=plain
            return 13 if srt is not None else 0xffffffff
        if sidecars and name.rsplit(chr(92),1)[-1] in sidecars:
            srt=sidecars[name.rsplit(chr(92),1)[-1]]
            log('loaded',name)
            return 13
        if name==m.text(PATH):
            assert m.reg(5)==0x80000000
            return 6
        assert name in [r'\Storage Card3\SnurkPlayer-0.dat',r'\Storage Card3\SnurkPlayer-1.dat'],name
        m.book=name
        if m.reg(5)==0x40000000:
            assert m.get(m.reg(29)+16)==2
            if readonly:return 0xffffffff
        elif name not in storage:
            m.last_error=2
            return 0xffffffff
        return 12
    def read():
        if m.reg(4)==13:
            m.put(m.reg(5),srt);m.put(m.reg(7),len(srt));return 1
        if m.reg(4)!=12:
            log("reads",(m.pos,m.reg(6)))
            return m.read_file()
        data=storage[m.book][:m.reg(6)]
        m.put(m.reg(5),data);m.put(m.reg(7),len(data));return 1
    def write():
        if m.reg(4)==14:
            data=m.read(m.reg(5),m.reg(6)).decode("ascii")
            log("reports",{k:int(v) for k,v in (line.split("=") for line in data.splitlines())})
            m.put(m.reg(7),len(data));return 1
        assert m.reg(4)==12
        data=m.read(m.reg(5),m.reg(6))
        storage[m.book]=data
        log('writes',(m.tick,struct.unpack_from('<I',data,28)[0]))
        m.put(m.reg(7),len(data));return 1
    def modified():
        m.put(m.reg(7),struct.pack('<Q',mtime));return 1
    def reset():
        m.epoch=m.tick;m.audio_start=len(pcm);m.paused=None
        log('reset',(m.tick,len(pcm)));return 0
    def pause():
        m.paused=m.tick
        log('pause',m.tick);return 0
    def restart():
        if m.paused is not None:
            m.epoch+=m.tick-m.paused;m.paused=None
        log('restart',m.tick);return 0
    m.heap=G+0x200000
    m.u.mem_map(m.heap,0x1800000)
    sizes={}
    free_blocks={}
    def recycle(addr):
        size=sizes.pop(addr)
        if long_clip:free_blocks.setdefault(size,[]).append(addr)
        return size
    def allocate(size=None):
        if size is None:size=m.reg(4)
        if free_blocks.get(size):
            addr=free_blocks[size].pop()
            sizes[addr]=size
            return addr
        addr=m.heap
        sizes[addr]=size
        m.heap+=(max(1,size)+15)&~15
        assert m.heap<=G+0x1a00000
        return addr
    def reallocate():
        old,size=m.reg(4),m.reg(5)
        p=allocate(size)
        if old:m.put(p,m.read(old,min(size,recycle(old))))
        return p
    def release():
        if m.reg(4):recycle(m.reg(4))
    def unexpected():
        raise AssertionError(('unexpected CE call',hex(m.reg(31))))
    def timecode():
        fmt=m.read(m.reg(6),32).split(b'\0')[0]
        assert fmt==b'%02u:%02u:%02u%c%02u',fmt
        args=(m.reg(7),*(m.get(m.reg(29)+i) for i in range(16,32,4)))
        result=fmt%args
        assert len(result)<m.reg(5)
        m.put(m.reg(4),result+b'\0')
        return len(result)
    def copy_bytes():
        m.put(m.reg(4),m.read(m.reg(5),m.reg(6)))
        return m.reg(4)
    def fill():
        m.put(m.reg(4),bytes([m.reg(5)&255])*m.reg(6))
        return m.reg(4)
    hooks={0:lambda:PATH,1:opened,2:read,3:seek,4:file_size,
           5:lambda:closed.append(m.reg(4)) if m.reg(4) not in (12,13,14) else 1,6:lambda:m.tick,7:m.advance,
           8:lambda:7,9:lambda:1,10:lambda:9,11:lambda:1,12:peek,13:lambda:0,
           14:lambda:1,15:lambda:7 if focus_until is None or m.tick<focus_until else 0,16:lambda:m.errors.append(m.text(m.reg(5))),
           17:open_wave,18:lambda:0,19:wave,20:lambda:0,21:reset,
           22:lambda:0,24:lambda:5,25:lambda:m.last_error,26:lambda:0,27:create,28:lambda:0,
           29:copy_bytes,30:copy_bytes,31:fill,32:allocate}
    if bundled:
        hooks.update({33:release,34:reallocate,35:unexpected,36:lambda:0,42:position,43:pause,44:restart,
                      45:write,46:modified,47:lambda:1,48:lambda:0,49:lambda:1,50:fill_rect,
                      59:create_dib,60:lambda:20 if dib else 0,61:lambda:log('drop_dc',m.reg(4)) or 1,
                      62:blit,63:intersect,64:lambda:1 if clip else 0,65:restore,
                      52:lambda:18,53:lambda:log('drop_obj',m.reg(4)) or 1,54:draw_text,55:lambda:19,56:lambda:2,
                      57:lambda:setattr(m,'color',m.reg(5)) or 0,58:lambda:setattr(m,"last_error",m.reg(4)),
                      51:lambda:0x80 if disconnect is None or m.tick<disconnect else 0xffffffff})
        hooks.update({66:lambda:find(True),67:find,68:lambda:1})
        hooks[37]=timecode
        for i in range(38,42):hooks[i]=unexpected
    symbols=json.loads((out/'player.json').read_text())['symbols']
    if callable(draw_ms):
        pc=symbols['ff_pressure']+delta
        m.u.hook_add(UC_HOOK_CODE,lambda cpu,pc,size,user:log('pressure',(m.tick,m.reg(4))),begin=pc,end=pc)
    iat=symbols['imports']+delta
    for i,fn in hooks.items():m.hook(iat+i*4,fn)
    try:result=m.run(m.entry,long_clip=long_clip)
    except Exception:
        print('PC',hex(m.u.reg_read(UC_MIPS_REG_PC)),'RA',hex(m.reg(31)),'position',m.pos,'images',len(images),'PCM',len(pcm))
        raise
    assert result==int(fail) and bool(m.errors)==fail and closed==[6,5],(result,m.errors,closed,len(images))
    if graph is not None and graph.get('render') and m.errors:graph['message']=m.errors[0]
    if capture is not None:capture['audio']=bytes(pcm)
    return len(images),len(pcm),m.tick

def mock_graph(m,log):
    import uuid
    def guid(s):return uuid.UUID(s).bytes_le
    def iid(s):return guid('56a868'+s+'-0ad4-11ce-b03a-0020af0ba770')
    assert m.read(m.reg(4),16)==guid('e436ebb3-524f-11ce-9f53-0020af0ba770')
    assert m.read(m.reg(7),16)==iid('a9')
    graph,control,events,view,basic=[G+0x8000+i*512 for i in range(5)]
    objects={iid('b1'):control,iid('c0'):events,iid('b4'):view,iid('b5'):basic}
    def hook(obj,slot,fn):m.hook(obj+32+4*slot,fn)
    for obj in [graph,*objects.values()]:
        m.put(obj,obj+32)
        hook(obj,2,lambda:log.setdefault('released',[]).append(m.reg(4)))
    def query():
        m.put(m.reg(6),objects[m.read(m.reg(5),16)])
    def render():
        assert m.text(m.reg(5))==m.text(PATH) and m.reg(6)==0
        log['render']=True
        return log.get('hr',0)
    def size():
        m.put(m.reg(5),640);m.put(m.reg(6),360)
    def position():
        assert (m.reg(5),m.reg(6),m.reg(7),m.get(m.reg(29)+16))==(0,15,800,450)
    def event():
        assert m.get(m.reg(29)+16)==0
        if not m.tick:return 0x80004004
        m.put(m.reg(5),log.get('event',1));m.put(m.reg(6),0);m.put(m.reg(7),0)
    hook(graph,0,query);hook(graph,13,render);hook(basic,34,size)
    hook(control,7,lambda:log.update(running=True))
    hook(control,9,lambda:log.update(stopped=True))
    hook(events,8,event);hook(events,12,lambda:log.update(freed=True))
    for slot in (9,19,29,31):hook(view,slot,lambda:0)
    hook(view,39,position)
    m.put(m.get(m.reg(29)+16),graph)
