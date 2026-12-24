"""Control and history tests on the packaged CE code, including real MP4 seek."""
from test_compatibility import fixture,run,ROOT,ff,sha,json,np

DOWN,UP,MOVE,KEY=0x201,0x202,0x200,0x100
show=(40,DOWN,400,200)
close=(900,DOWN,744,440)
drag=[show,(100,DOWN,100,382),(175,MOVE,250,382),(250,UP,400,382)]
def exercise(file,events,**opts):
    capture,row=run(file,events=events,long_clip=True,clock='queued',**opts)
    print(file.name, row['frames'],row['elapsed'],capture.get('writes'),capture.get('reset'),flush=True)
    return capture,row


def main():
    path=fixture('controls.mp4',rate='2',size='64x48',seconds='40',hz=24000,
                 extra=['-g','6','-bf','2','-video_track_timescale','90000'])
    raw=ff('-i',str(path),'-an','-f','rawvideo','-pix_fmt','rgb24','-')
    ref=np.frombuffer(raw,'u1').reshape(80,-1).astype('i2')
    def frame(c,i,want):
        actual=np.frombuffer(c['video'][i],'u1').astype('i2')
        assert np.mean(np.abs(actual-ref[want]))<3,(i,want)
    c,r=exercise(path,[show,(110,DOWN,400,440),(610,DOWN,400,440),close])
    assert c['restart'][0]-c['pause'][0]>=500 and r['frames']==1 and r['elapsed']<920
    assert not c.get('writes')
    c['art'][0].save(ROOT/'controls.png')
    c,r=exercise(path,[show,(110,DOWN,400,440)],disconnect=500)
    assert c['pause'] and not c.get('restart') and 1000<=r['elapsed']<=1020
    # The status area is inert and playback passes the original PCM through.
    c,r=exercise(path,[show,(110,DOWN,40,440),(1750,KEY,27)])
    decoded=ff('-c:a','aac_fixed','-i',str(path),'-vn','-f','s16le','-')
    assert len(c['audio'])>8192 and c['audio']==decoded[:len(c['audio'])]
    assert len(c['reset'])==1 and not c.get('pause')
    c,r=exercise(path,[(40,DOWN,610,140),(200,DOWN,610,140),close])
    assert len(c['reset'])==2
    frame(c,1,20)
    c,r=exercise(path,[show,(125,DOWN,576,440),(300,DOWN,220,440),close])
    frame(c,1,20)
    frame(c,2,0)
    storage={}
    c,r=exercise(path,drag+[close],storage=storage)
    frame(c,1,40)
    assert c['writes'][-1][1]==20500 and len(storage)==1
    assert c['pause'] and c['restart']
    audio=c['audio'][c['reset'][0][1]:]
    ref_audio=decoded[20*24000*2:][:len(audio)]
    assert len(audio)>8192 and len(ref_audio)==len(audio)
    error=np.abs(np.frombuffer(audio,'<i2').astype('i4')-np.frombuffer(ref_audio,'<i2'))
    assert np.max(error)<5,np.max(error)
    snap=storage.copy()
    c,r=exercise(path,[(60,DOWN,560,270),(315,KEY,27)],storage=storage)
    frame(c,0,41)
    assert c['panels'][0][1]==(0,160,800,320)
    c['art'][0].save(ROOT/'resume.png')
    c,r=exercise(path,[(75,DOWN,220,270),(250,KEY,27)],storage=storage)
    frame(c,0,0)
    assert c['writes'][0][1]==0
    c,r=exercise(path,[(300,KEY,27)],storage=storage)
    assert not c.get('panels')
    c,r=exercise(path,[(300,KEY,27)],storage=snap.copy(),mtime=2)
    assert not c.get('panels')
    c,r=exercise(path,drag,focus_until=495,storage={},readonly=True)
    assert r['elapsed']<510 and not c.get('writes')
    # Scrubbing while paused should display a preview, with the audio paused
    # until the next explicit play action.
    c,r=exercise(path,[show,(85,KEY,32),*drag[1:],(510,KEY,32),close])
    assert len(c['pause'])==2 and c['restart'][0]>=510
    frame(c,1,40)
    assert c['writes'][0][1]==20000
    # The close button on the prompt preserves the existing bookmark.
    saved=snap.copy()
    c,r=exercise(path,[(110,DOWN,750,202)],storage=saved)
    assert not r['frames'] and saved==snap
    # Complete the video and ensure the old bookmark is cleared.
    c,r=exercise(path,[(60,DOWN,560,270),(120,DOWN,400,200),
                       (175,DOWN,773,382),(240,UP,773,382)],storage=snap.copy())
    assert c['writes'][-1][1]==0
    for name,codec in [('jpeg.avi','mjpeg'),('controls-xvid.avi','mpeg4')]:
        av=fixture(name,v=codec,a=None,rate='2',size='64x48',seconds='40',
                   extra=['-pix_fmt','yuvj420p'] if codec=='mjpeg' else ['-vtag','XVID','-g','6'])
        c,r=exercise(av,drag+[close],storage={})
        assert c['writes'][-1][1]==20500
        assert av.read_bytes().rindex(b'idx1') in c['seeks']
    (ROOT/'control-tests.json').write_text(json.dumps(dict(
        player=sha((ROOT/'SnurkPlayer.exe').read_bytes()),passed=True,
        tests=['pause','seek_forward','seek_backward','drag','mp4_picture','mp4_audio',
               'resume','restart','mtime','focus_loss','readonly','paused_seek',
               'cancel_prompt','completion','mjpeg','xvid','pcm_passthrough','detach']),indent=2))
    print('PASS controls, seeking and bookmarks')


if __name__=='__main__':main()
