"""Clock, persistence, end-of-file and large-offset regressions."""
import struct
from test_controls import fixture, exercise, show, KEY, DOWN, ROOT, sha, json
from test_video import playback


class SparseMP4:
    """Insert a virtual 2 GiB free atom before a trailing moov."""
    gap=1<<31

    def __init__(self,data):
        self.data=data
        self.at=data.rindex(b'moov')-4
        assert data.index(b'mdat')<self.at
        self.header=struct.pack('>I4s',self.gap,b'free')

    def __len__(self):
        return len(self.data)+self.gap

    def __getitem__(self,key):
        start,end=key.start,key.stop
        if start>=self.at+self.gap:
            return self.data[start-self.gap:end-self.gap]
        assert end<=self.at+self.gap
        chunk=self.data[start:min(self.at,end)]
        chunk+=self.header[max(0,start-self.at):max(0,end-self.at)]
        return chunk.ljust(end-start,b'\0')


def main():
    clip=fixture('history.avi',v='mjpeg',a=None,size='64x48',rate='1',seconds='45',
                 extra=['-pix_fmt','yuvj420p'])
    disk={}
    c,r=exercise(clip,[show,(32750,KEY,27)],storage=disk)
    assert c['panels'] and c['panels'][-1][0]<=4050 and r['frames']==33
    assert len(disk)==2 and len(c['writes'])==2
    assert 29999<=c['writes'][0][0]<=30005 and c['writes'][1][1]==32000
    checkpoint=c['writes'][0][1]
    reference=c['video'][checkpoint//1000]
    # Power loss after truncating the newest copy must not damage the other.
    newest=max(disk,key=lambda k:struct.unpack_from('<I',disk[k],4)[0])
    disk[newest]=disk[newest][:200]
    c,r=exercise(clip,[(80,DOWN,530,267),(350,KEY,27)],storage=disk)
    assert c['panels'][0][1][1]==160
    assert c['video'][0]==reference and not c.get('writes')
    # Both files are damaged. Playback must start normally.
    broken={k:v[:16] for k,v in disk.items()}
    c,r=exercise(clip,[(80,KEY,27)],storage=broken)
    assert r['frames']==1 and not c.get('panels') and not c.get('writes')
    mp4=fixture('sparse.mp4',a=None,size='64x48',rate='2',seconds='1')
    media=SparseMP4(mp4.read_bytes())
    capture={}
    count,pcm,elapsed=playback(media,0x120000,bundled=True,capture=capture)
    assert count==2 and max(capture['seeks'])>2**31 and 1000<=elapsed<=1005
    (ROOT/'history-tests.json').write_text(json.dumps(dict(
        player=sha((ROOT/'SnurkPlayer.exe').read_bytes()),passed=True,
        tests=['hide','periodic','exit','power_loss','damaged_history','large_offset']),indent=2))
    print('PASS history recovery and offsets beyond 2 GiB')


if __name__=='__main__':main()
