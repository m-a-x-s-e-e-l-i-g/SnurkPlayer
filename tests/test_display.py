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
            assert len(c['measurements'])==1 and len(c['captions'])==(3 if clip or dib else 12),c['captions']
            assert all(text=='Controls' for _,text in c['captions'])
            if clip:
                assert len(c['panels'])==2,c['panels']
                assert c['bottom'][0]>320 and c['bottom'][-1]>320
                assert all(y==276 for y in c['bottom'][1:-1]),c['bottom']
            if dib:
                assert len(c['dib'])==1 and c['drop_dc']==[20] and c['drop_obj'].count(21)==1
            return c
        ref=play(False)
        fast=play(True)
        assert len(fast['blits'])==12
        transfer=fast['transfer']
        assert transfer[0]==transfer[-1] and transfer[0][3]==436
        assert all(t[3]==276 and t[1]<transfer[0][1] for t in transfer[1:-1])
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
    # The CC button switches subtitle tracks independently of audio.
    def cue(text):return ('1\n00:00:00,000 --> 00:00:02,000\n'+text+'\n').encode()
    sides={'Other.en.srt':cue('Wrong'), 'Test Clip.!.srt':cue('Wrong'),
           'Test Clip.fr.srt':b'invalid'*8, 'Test Clip.nl.srt':cue('Hallo'),
           'Test Clip.en.srt':cue('Hello')}
    path=fixture('language.mp4',rate='10',size='160x96',seconds='1.5',a=None)
    c,_=run(path,dib=True,long_clip=True,sidecars=sides,events=[
        (90,513,400,200),(390,513,50,440),(790,513,50,440),(1090,513,50,440)])
    assert [s for _,s in c['captions']]==['Hallo','Hallo','Hello','Hallo'],c['captions']
    assert [h for t,h in zip(c['times'],c['bottom']) if 800<=t<1100]==[320]*3
    c,_=run(path,dib=True,long_clip=True,srt=cue('Default'),sidecars=sides,
            events=[(50,513,400,200),(390,513,50,440),(790,513,50,440)])
    assert [s for _,s in c['captions']]==['Default','Default','Hallo','Hello']
    rows.append(dict(file=path.name,changes=c['captions']))
    # A 100 ms gap would expose the underlying picture for one frame.
    c,_=run(path,dib=True,long_clip=True,srt=(
        b'1\n00:00:00,000 --> 00:00:00,500\nOne\n\n'
        b'2\n00:00:00,600 --> 00:00:01,000\nTwo\n'))
    assert [s for _,s in c['captions']]==['One','Two']
    assert c['bottom']==[436]*10+[480]*5,c['bottom']
    # Exercise small moving areas inside a static surround. Apply exactly
    # the reported blit rectangles to a retained buffer and compare it to
    # both the DIB and the independent full RGB conversion.
    path=fixture('inset.mp4',rate='10',size='64x48',seconds='1',a=None,
                 extra=['-vf','pad=160:96:48:24:black','-g','10'])
    base,_=run(path,dib=False,long_clip=True)
    fast,_=run(path,dib=True,long_clip=True,diagnostics=True,events=[(350,15,0,0)])
    screen=np.zeros((96,160,3),dtype='u1')
    report,=fast['reports']
    assert report['partial'] and report['saved_pixels']>0
    assert len(fast['regions'])==len(base['video'])==10
    for i,(rect,image,reference) in enumerate(zip(fast['regions'],fast['video'],base['video'])):
        x,y,w,h,dx,dy,dw,dh=rect
        assert (dx,dy,dw,dh)==(5*x,5*y,5*w,5*h)
        if i in (0,4):assert (w,h)==(160,96)
        full=np.frombuffer(image,'u1').reshape(screen.shape)
        screen[y:y+h,x:x+w]=full[y:y+h,x:x+w]
        assert np.array_equal(screen,full)
        assert np.max(np.abs(screen.astype('i2')-np.frombuffer(reference,'u1').reshape(screen.shape)))<=10
    rows.append(dict(file=path.name,partial=report['partial'],saved_pixels=report['saved_pixels']))
    # A cached full-sized DIB cannot seed the half-sized representation
    # or vice versa. Both transitions must transfer the whole new image.
    path=fixture('switch.mp4',rate='10',size='64x48',seconds='2.5',a=None,
                 extra=['-vf','pad=320:192:128:72:black','-g','5'])
    fast,_=run(path,dib='lowmem',long_clip=True,diagnostics=True,
               draw_ms=lambda t:260 if t<600 else 0)
    scales=[]
    for rect,image in zip(fast['regions'],fast['video'],strict=True):
        x,y,w,h,dx,dy,dw,dh=rect
        scale=dw*2//w
        assert scale in (5,10) and (dx*2,dy*2,dw*2,dh*2)==(scale*x,scale*y,scale*w,scale*h)
        if not scales or scale!=scales[-1]:
            assert (x,y,dw,dh)==(0,0,800,480)
            scales.append(scale)
            screen=np.zeros((960//scale,1600//scale,3),dtype='u1')
        full=np.frombuffer(image,'u1').reshape(192,320,3)[:960//scale,:1600//scale]
        screen[y:y+h,x:x+w]=full[y:y+h,x:x+w]
        assert np.array_equal(screen,full)
    assert scales==[5,10,5],scales
    rows.append(dict(file=path.name,scales=scales))
    # Simulate the slow CE scaler measured on a head unit. Check both
    # direct 2x expansion and irregular ratios against the real input DIB.
    for width,height in [(160,96),(400,240),(240,144)]:
        path=fixture('native.mp4',rate='8',size=f'{width}x{height}',seconds='0.875',a=None)
        c,r=run(path,dib=True,long_clip=True,diagnostics=True,draw_ms=60)
        assert c['dib']==[(width,height),(800,480)] and c['drop_obj'].count(22)==1
        assert c['reports'][0]['scaled']==4
        for rect,raw,out in zip(c['regions'][3:],c['original'],c['video'][3:],strict=True):
            x,y,w,h,dx,dy,dw,dh=rect
            assert rect[:4]==rect[4:]
            original=np.frombuffer(raw,'u1').reshape(height,width,3)
            expected=original[np.arange(y,y+h)*height//480][:,np.arange(x,x+w)*width//800]
            screen=np.frombuffer(out,'u1').reshape(480,800,3)
            assert np.array_equal(screen[y:y+h,x:x+w],expected)
        rows.append(dict(file=path.name,width=width,scaled=4))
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
    path=fixture('fallback.mp4',rate='10',size='320x192',seconds='1.5',hz=44100,extra=['-g','5'])
    nominal,_=run(path,dib=True,long_clip=True,diagnostics=True)
    late,r=run(path,dib=True,long_clip=True,device_error=4,diagnostics=True,
               draw_ms=lambda t:260 if t<600 else 0,clock='queued')
    assert nominal['devices']==[0] and late['devices']==[0,0xffffffff]
    assert late['audio']==nominal['audio']
    report,=late['reports']
    assert report['sample_peak']>0 and report['pcm_bytes']==len(late['audio'])
    assert report['device0_error']==4 and report['clock_reads'] and report['write_error']==0
    assert report['preview']>0 and report['displayed']==r['frames']
    assert any((w,h)==(160,96) for w,h,_,_ in late['transfer'])
    rows.append(dict(file=path.name,frames=r['frames'],report=report))
    (ROOT/'display-tests.json').write_text(json.dumps(dict(
        player=sha((ROOT/'SnurkPlayer.exe').read_bytes()),passed=True,tests=rows),indent=2))


if __name__=='__main__':main()
