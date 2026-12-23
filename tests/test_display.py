"""Exercise CE DIB allocation, direct rendering, protected controls and fallback."""
from test_compatibility import fixture,run,ROOT,sha,json,np


def main():
    rows=[]
    for ext,codec,size in [('mkv','libx264','160x96'),('mp4','libx264','128x96'),
                           ('avi','mpeg4','96x64')]:
        path=fixture('render.'+ext,v=codec,a=None,rate='8',size=size,seconds='1.5',
                     extra=['-vtag','XVID'] if ext=='avi' else [])
        def play(dib,clip=True):
            c,r=run(path,dib=dib,clip=clip,events=[(45,513,400,200),(1300,513,400,200)],
                    srt=b'1\n00:00:00,000 --> 00:00:01,500\nControls\n',long_clip=True)
            assert r['frames']==12 and c['times'][0]==0
            assert not any(w==800 and h==480 for _,_,w,h in c.get('clears',[]))
            assert len(c['measurements'])==1 and len(c['captions'])==12
            assert all(text=='Controls' for _,text in c['captions'])
            if clip:
                assert len(c['panels'])==2,c['panels']
                assert c['bottom'][0]>320 and c['bottom'][-1]>320
                assert all(y==320 for y in c['bottom'][1:-1]),c['bottom']
            if dib:
                assert len(c['dib'])==1 and c['drop_dc']==[20] and c['drop_obj'].count(21)==1
            return c
        ref=play(False)
        fast=play(True)
        assert len(fast['blits'])==12
        transfer=fast['transfer']
        assert transfer[0]==transfer[-1] and transfer[0][3]==480
        assert all(t[3]==320 and t[1]<transfer[0][1] for t in transfer[1:-1])
        def rgb(c):return np.frombuffer(b''.join(c['video']),'u1').astype('i2')
        w,h=fast['size']
        actual=rgb(fast).reshape(12,h,w,3)
        expected=rgb(ref).reshape(12,h,w,3)
        # Occluded rows need no conversion. Compare every visible pixel
        # including the full frame immediately after hiding the panel.
        error=np.concatenate([np.abs(a[:h if bottom>320 else (2*h+2)//3]-b[:h if bottom>320 else (2*h+2)//3]).ravel()
                              for a,b,bottom in zip(actual,expected,fast['bottom'],strict=True)])
        assert np.mean(error)<3 and np.max(error)<=10,(np.mean(error),np.max(error))
        assert np.array_equal(actual[3,-4:],actual[4,-4:])
        row=dict(file=path.name,frames=len(fast['blits']),panel_draws=len(fast['panels']),
                 mean_error=round(float(np.mean(error)),3))
        print(row,flush=True)
        rows.append(row)
        if ext=='mkv':
            failed=play('fail')
            assert len(failed['blits'])==1 and failed['video']==ref['video']
            no_clip=play(False,False)
            assert len(no_clip['panels'])>10
    large=fixture('scale.mp4',a=None,size='1280x720',rate='10',seconds='0.2')
    c,r=run(large,dib=True,long_clip=True)
    assert c['dib']==[(800,450)] and r['frames']==2
    rows.append(dict(file=large.name,frames=2))
    # A slow display causes two drops. Simulate recovery and make sure
    # deblocking returns to normal and the audio stream is unchanged.
    path=fixture('pressure.mp4',rate='10',size='64x48',seconds='3',hz=22050,extra=['-g','5'])
    nominal,_=run(path,dib=True,long_clip=True)
    late,r=run(path,dib=True,long_clip=True,draw_ms=lambda t:260 if t<600 else 0)
    assert [flag for _,flag in late['pressure']]==[1,0],late['pressure']
    assert late['audio']==nominal['audio']
    assert 20<=r['frames']<30 and max(np.diff(late['times']))<=305,r
    print('PASS overload and recovery',late['pressure'],r['frames'],flush=True)
    rows.append(dict(file=path.name,frames=r['frames'],pressure=late['pressure']))
    (ROOT/'display-tests.json').write_text(json.dumps(dict(
        player=sha((ROOT/'SnurkPlayer.exe').read_bytes()),passed=True,tests=rows),indent=2))


if __name__=='__main__':main()
