"""Compare two independent runs with identical input. Only prints counts."""
from pathlib import Path
import sys,re

def read(folder):
    data=(folder/'frames.txt').read_bytes()
    lines=data.splitlines()
    rows=[l.split() for l in lines if l[:1].isdigit()]
    if not lines or lines[-1]!=b'complete' or len(rows)!=3650 or any(len(r)!=6 or int(r[0])!=i for i,r in enumerate(rows)):
        raise ValueError('Expected complete frames 0 through 3649')
    log=(folder/'console.txt').read_bytes()
    txt=log.decode('utf-16' if log.startswith(b'\xff\xfe') else 'utf8',errors='replace')
    hits=re.findall(r'CPU frame (\d+) submitted (\d+) meshes (\d+) unsupported (\d+) nonblack (\d+)',re.sub(r'\s+',' ',txt))
    stats={int(a):tuple(map(int,(b,c,d,e))) for a,b,c,d,e in hits}
    if sorted(stats)!=[1500,1900,2760,2940,3000,3050,3100,3160,3230,3520]:
        raise ValueError('Expected ten preview telemetry records')
    return data,stats

def compare(first,second):
    if first.resolve()==second.resolve():raise ValueError('Use two separate runs')
    a,stats=read(first)
    b,other=read(second)
    if a!=b or stats!=other:raise ValueError('Logs or sample counts differ')
    for frame,values in sorted(stats.items()):
        paths=[d/'screens'/f'{frame}.bmp' for d in (first,second)]
        if values[-1]:
            if paths[0].read_bytes()!=paths[1].read_bytes() or paths[0].stat().st_size!=2073654:
                raise ValueError(f'Image mismatch at {frame}')
        elif any(p.exists() for p in paths):raise ValueError(f'Stale image at {frame}')
    print('3650 equal frame records. Samples with no image', [i for i,v in stats.items() if not v[-1]])
    return stats

if __name__=='__main__':
    if len(sys.argv)!=3:raise SystemExit('Usage: python verify_native.py RUN_A RUN_B')
    compare(Path(sys.argv[1]),Path(sys.argv[2]))
