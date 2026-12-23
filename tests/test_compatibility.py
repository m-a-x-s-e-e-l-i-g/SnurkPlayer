"""Compatibility and timing checks against the actual SnurkPlayer MIPS binary."""
from test_bundled import ROOT,ff,playback,np,sha,json


def fixture(name,v='libx264',a='aac',rate='15',hz=44100,size='160x96',extra=(),seconds='0.36'):
    path=ROOT/name
    args=['-y','-f','lavfi','-i',f'testsrc2=size={size}:rate={rate}:duration={seconds}']
    if a:args+=['-f','lavfi','-i',f'sine=frequency=672:sample_rate={hz}:duration={seconds}','-c:a',a]
    ff(*args,'-c:v',v,'-threads:v','1','-bf','0','-pix_fmt','yuv420p',*extra,str(path))
    return path

def run(path,delta=0,**options):
    capture={}
    n,pcm,ms=playback(path.read_bytes(),delta,bundled=True,extension=path.suffix[1:],capture=capture,**options)
    return capture,dict(file=path.name,frames=n,pcm=pcm,elapsed=ms,size=capture.get('size'),times=capture.get('times',[]))

def check(path,audio='aac',delta=0):
    c,row=run(path,delta)
    ref=ff('-i',str(path),'-an','-fps_mode','passthrough','-pix_fmt','rgb24','-f','rawvideo','-')
    frames=np.frombuffer(b''.join(c['video']),dtype='u1').astype('i2')
    ref=np.frombuffer(ref,dtype='u1')
    assert len(frames)==len(ref),(row,len(frames),len(ref))
    row['rgb_error']=round(float(np.abs(frames-ref).reshape(row['frames'],-1).mean(axis=1).max()),3)
    assert row['rgb_error']<3,row
    if audio:
        ref=ff('-c:a','aac_fixed' if audio=='aac' else audio,'-i',str(path),'-vn','-f','s16le','-')
        samples=np.frombuffer(c['audio'],dtype='<i2').astype('i4')
        ref=np.frombuffer(ref,dtype='<i2')
        # MP3 and FLAC demuxers may trim a final packet differently.
        n=min(len(samples),len(ref))
        assert n and abs(len(samples)-len(ref))<1152 and np.max(np.abs(ref))>500,(row,len(samples),len(ref))
        row['pcm_error']=int(np.max(np.abs(samples[:n]-ref[:n])))
        assert row['pcm_error']<4,row
    print(row,flush=True)
    return row

def main():
    rows=[]
    standard=fixture('standard.mp4')
    standard90=fixture('90k.mp4',extra=['-video_track_timescale','90000'])
    for path in [standard,standard90,fixture('22k.mp4',hz=22050),fixture('24k.mp4',hz=24000),
                 fixture('full.mp4',extra=['-color_range','pc']),
                 fixture('ntsc.mp4',rate='30000/1001'),fixture('part2.mp4',v='mpeg4')]:
        rows.append(check(path))
    assert rows[0]['times']==rows[1]['times']
    rows.append(check(fixture('mp3.mp4',a='libmp3lame'),'mp3',0x120000))
    rows.append(check(fixture('mpeg2-flac.mp4',v='mpeg2video',rate='25',a='flac',extra=['-strict','-2']),'flac'))
    xvid=fixture('Xvid.avi',v='mpeg4',a=None,extra=['-vtag','XVID'])
    rows.append(check(xvid,None,0x120000))
    vfr=fixture('variable.mp4',rate='30',extra=['-vf',"select=not(eq(mod(n\\,3)\\,2))",'-fps_mode','vfr'])
    rows.append(check(vfr))
    assert max(abs(t-(i//2*100+i%2*1000/30)) for i,t in enumerate(rows[-1]['times']))<=3
    _,hd=run(fixture('hd.mp4',size='1280x720',seconds='0.14'),stop=True)
    assert hd['frames']==2 and hd['size']==(800,450)
    rows.append(hd)
    _,fast=run(fixture('fast.mp4',rate='60'))
    assert 8<=fast['frames']<=12 and fast['pcm']
    rows.append(fast)
    _,lag=run(standard,clock=lambda t:(2,int(t*44.1*0.8)))
    # Six 15 fps frames span 400 ms even though the audio source lasts 360 ms.
    # The driver is 20% slow until the last sample, then the timer takes over.
    played_ms=lag['pcm']*1000/(44100*2)
    expected=played_ms/0.8+(400-played_ms)
    assert abs(lag['elapsed']-expected)<=6 and len(lag['times'])==6,lag
    assert all(abs(t*0.8-i*1000/15)<=3 for i,t in enumerate(lag['times'])),lag
    _,late=run(standard,draw_ms=175)
    assert 1<late['frames']<rows[0]['frames'] and late['pcm']==rows[0]['pcm'],late
    _,stalled=run(standard,clock=lambda t:(2,0))
    assert 350<=stalled['elapsed']<=460,stalled
    for kind,case in [('slow_audio',lag),('late_display',late),('stalled_counter',stalled)]:
        case['scenario']=kind
        rows.append(case)
    for kind in ('milliseconds','bytes','queued'):
        _,case=run(standard,clock=kind)
        assert case['pcm']==rows[0]['pcm'] and len(case['times'])==6,case
        assert all(abs(t-i*1000/15)<=3 for i,t in enumerate(case['times'])),case
        assert abs(case['elapsed']-400)<=6,case
        case['scenario']=kind
        rows.append(case)
    # A broken driver reporting more samples than it was sent must eventually
    # time out. The final counter update can precede the end by one tick.
    _,bad=run(standard,clock=lambda t:(1,t))
    assert bad['frames']==6 and 400<=bad['elapsed']<=655,bad
    bad['scenario']='counter_beyond_buffer'
    rows.append(bad)
    report=dict(passed=True,cases=len(rows),player=sha((ROOT/'SnurkPlayer.exe').read_bytes()),
                results=rows)
    (ROOT/'compatibility.json').write_text(json.dumps(report,indent=2)+'\n')
    print('PASS',report['cases'])

if __name__=='__main__':main()
