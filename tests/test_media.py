"""MIPS end-to-end tests for demuxing, sidecar timing and track changes."""
import struct
from test_bundled import ROOT, ff, playback, np, sha, json
from test_compatibility import check, fixture

SRT=('\ufeff1\r\n00:00:00,000 --> 00:00:00,650\r\n<i>H\u00e9!</i>\r\nFilm & TV\r\n\r\n'
     '2\n00:00:00.720 --> 00:00:01.100\nEinde\n').encode()


def two_tracks(path):
    ff('-y','-f','lavfi','-i','testsrc2=size=96x64:rate=8:duration=1.25',
       '-f','lavfi','-i','sine=frequency=440:sample_rate=22050:duration=1.25',
       '-f','lavfi','-i','sine=frequency=880:sample_rate=44100:duration=1.25',
       '-map','0:v','-map','1:a','-map','2:a','-c:v','libx264','-g','4','-bf','2',
       '-threads:v','1','-c:a','aac','-metadata:s:a:0','language=nld',
       '-metadata:s:a:1','language=eng',str(path))
    return path.read_bytes()


def pitch(pcm,rate):
    x=np.frombuffer(pcm,dtype='<i2').astype('f')
    return round(np.abs(np.fft.rfft(x)).argmax()*rate/len(x))


def switch(ext):
    data=two_tracks(ROOT/('dual.'+ext))
    events=[(30,513,400,200),(190,513,50,440),(450,513,135,440),(680,513,50,440)]
    c={}
    frames,_,elapsed=playback(data,0x120000,bundled=True,extension=ext,srt=SRT,
                              events=events,capture=c,long_clip=True)
    split=c['reset'][0][1]
    tones=[pitch(c['audio'][:split],22050),pitch(c['audio'][split:],44100)]
    print(ext,frames,elapsed,tones,c['formats'],ascii(c['captions']),len(c['reads']),flush=True)
    assert c['events']==events and [x[1] for x in c['formats']]==[22050,44100]
    assert abs(tones[0]-440)<=3 and abs(tones[1]-880)<=3
    assert {s for _,s in c['captions']}=={'H\u00e9!\nFilm & TV','Einde'}
    assert all(t<190 or t>=680 for t,s in c['captions'])
    assert 9<=frames<=12 and 1200<=elapsed<=1450
    assert len(c['reads'])<=3
    if ext=='mkv':
        c['art'][-1].resize((800,160),0).save(ROOT/'media.png')
        for bad in [data[:100],data[:-20],data[:4]+b'\0'+data[5:]]:
            playback(bad,0,bundled=True,extension=ext,fail=True)
    return dict(extension=ext,tones=tones,frames=frames,reads=len(c['reads']))


class LargeMovie:
    """Virtual extended mdat with all media payloads beyond 4 GiB."""
    gap=(1<<32)+8
    def __init__(self,data):
        def boxes(buf):
            out=b''
            while buf:
                n,tag=struct.unpack_from('>I4s',buf)
                body,buf=buf[8:n],buf[n:]
                if tag in (b'moov',b'trak',b'mdia',b'minf',b'stbl'):
                    body=boxes(body)
                if tag==b'stco':
                    tag=b'co64'
                    body=body[:8]+b''.join(struct.pack('>Q',v+self.gap)
                                            for v, in struct.iter_unpack('>I',body[8:]))
                out+=struct.pack('>I4s',8+len(body),tag)+body
            return out
        start=data.index(b'mdat')-4
        size=struct.unpack_from('>I',data,start)[0]
        self.head=data[:start]+struct.pack('>I4sQ',1,b'mdat',size+self.gap)
        self.at=start+8+self.gap
        self.tail=data[start+8:start+size]+boxes(data[start+size:])

    def __len__(self):return self.at+len(self.tail)

    def __getitem__(self,key):
        if key.start>=self.at:return self.tail[key.start-self.at:key.stop-self.at]
        assert key.stop<=self.at
        return self.head[key].ljust(key.stop-key.start,b'\0')


def seek_movie():
    # Several clusters and a trailing cue table. A seek should bypass the
    # intervening clusters. Even the tail of the last frame must be seekable.
    path=fixture('indexed.mkv',a=None,size='128x96',rate='2',seconds='40',extra=['-g','4'])
    data=path.read_bytes()
    ref=ff('-i',str(path),'-an','-f','rawvideo','-pix_fmt','rgb24','-')
    expected=np.frombuffer(ref,'u1').reshape(80,-1).astype('i2')
    c={}
    playback(data,0,bundled=True,extension='mkv',capture=c,long_clip=True,
             srt=b'1\n00:00:20,000 --> 00:00:21,000\nHalfway\n',
             events=[(30,513,400,200),(100,513,400,382),(150,514,400,382),
                     (330,513,776,382),(370,514,776,382)])
    print('MKV seeks',len(data),c['times'],c['reads'],flush=True)
    assert c['captions']==[(c['times'][1],'Halfway')]
    for actual,i in zip(c['video'],[0,40,79],strict=True):
        assert np.mean(np.abs(np.frombuffer(actual,'u1')-expected[i]))<3
    assert not any(32768<=start<len(data)//4 for start,n in c['reads'])
    return dict(file=path.name,seek_frames=[0,40,79],reads=len(c['reads']))


def main():
    rows=[seek_movie(),switch('mkv'),switch('mp4')]
    path=fixture('beyond.mp4',size='96x64',rate='10',seconds='0.3')
    ref={};large={}
    for movie,c in [(path.read_bytes(),ref),(LargeMovie(path.read_bytes()),large)]:
        playback(movie,0,bundled=True,capture=c,srt=b'bad\n'*300)
        assert not c.get('captions')
    assert large['video']==ref['video'] and large['audio']==ref['audio']
    assert large['audio'] and max(large['seeks'])>2**32
    print('PASS 64-bit mdat & co64',max(large['seeks']),flush=True)
    rows.append(check(fixture('standard.mkv')))
    (ROOT/'media-tests.json').write_text(json.dumps(dict(
        player=sha((ROOT/'SnurkPlayer.exe').read_bytes()),passed=True,tests=rows),indent=2))


if __name__=='__main__':main()
