"""Verify the MIPS decoder build with no DirectShow or host decoder hooks."""
from test_video import playback, OUT, get_ffmpeg_exe, subprocess, json, sha
import numpy as np

ROOT=OUT
def ff(*args):
    return subprocess.check_output([get_ffmpeg_exe(),'-nostdin','-v','error','-xerror',*args])

def check(profile,size,channels,rate,frames,delta):
    path=ROOT/f'{profile}-{size}-{channels}ch.mp4'
    args=['-y','-f','lavfi','-i',f'testsrc2=size={size}:rate=12:duration={frames/12}']
    if channels:
        args+=['-f','lavfi','-i',f'sine=frequency=672:sample_rate={rate}:duration={frames/12}',
               '-ac',str(channels),'-c:a','aac','-profile:a','aac_low']
    args+=['-c:v','libx264','-pix_fmt','yuv420p','-profile:v',profile,'-threads:v','1']
    if profile!='baseline':args+=['-bf','2','-movflags','+faststart']
    ff(*args,str(path))
    data=path.read_bytes()
    assert data[data.index(b'avcC')+5]==dict(baseline=66,main=77,high=100)[profile]
    capture={}
    actual,pcm,ms=playback(data,delta,bundled=True,capture=capture)
    assert actual==frames and abs(ms-frames*1000/12)<6,(actual,ms)
    ref=ff('-i',str(path),'-an','-f','rawvideo','-pix_fmt','rgb24','-')
    error=np.abs(np.frombuffer(b''.join(capture['video']),dtype='u1').astype('i2')-
                 np.frombuffer(ref,dtype='u1')).reshape(frames,-1).mean(axis=1).max()
    assert error<3,error
    diff=0
    if channels:
        ref=ff('-c:a','aac_fixed','-i',str(path),'-vn','-f','s16le','-')
        samples=np.frombuffer(capture['audio'],dtype='<i2').astype('i4')
        reference=np.frombuffer(ref,dtype='<i2')
        assert len(samples)==len(reference) and np.max(np.abs(reference))>500,(len(samples),len(reference))
        diff=int(np.max(np.abs(samples-reference)))
        assert diff<=2,diff
    else:assert not pcm
    row=dict(file=path.name,frames=actual,pcm_bytes=pcm,worst_mean_rgb_error=round(float(error),3),
             max_pcm_error=diff,relocation=delta)
    print(row,flush=True)
    return row

if __name__=='__main__':
    rows=[check('baseline','128x80',1,44100,3,0),
          check('high','160x96',2,48000,6,0x120000),
          check('main','400x240',0,0,4,0),
          check('high','800x480',2,48000,4,0x120000)]
    data=(ROOT/rows[1]['file']).read_bytes()
    assert playback(data,0,bundled=True,stop=True)[0]==2
    assert playback(data[:-20],0,bundled=True,fail=True)[0]==0
    report=dict(sha=sha((ROOT/'SnurkPlayer.exe').read_bytes()),results=rows,touch_exit=True,truncated_rejected=True)
    (ROOT/'decoder-tests.json').write_text(json.dumps(report,indent=2)+'\n')
