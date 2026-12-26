"""Rebuild the isolated diagnostic in an existing local Windows boot build."""
from pathlib import Path
import subprocess
import sys
import re
import os

import tempfile
import shutil

src = Path(__file__).resolve().parent
sources = {'local_files.cpp': 'os/files.cpp', 'local_gx2.cpp': 'os/gx2.cpp', 'local_stack.cpp': 'sched/scheduler.cpp', 'draw_bridge.h': 'gfx/draw_bridge.h', 'draw_probe.h': 'gfx/draw_probe.h', 'latte.h': 'gfx/latte.h', 'scanout.h': 'gfx/scanout.h', 'latte_raster.h': 'gfx/latte_raster.h', 'latte_sampler.h': 'gfx/latte_sampler.h', 'latte_shader.h': 'gfx/latte_shader.h'}

# The renderer in runtime/gfx moves on. The preview keeps the one its patch and its published pictures were made with.
renderer = '17b258dd134847fd466f13082cd402dfbdc769c7'

def original_text(repo, path):
    if not path.startswith('gfx/'):
        return (repo / 'runtime' / path).read_text(encoding='utf8')
    shown = subprocess.run(['git', 'show', renderer + ':runtime/' + path], cwd=repo, capture_output=True)
    if shown.returncode:
        raise SystemExit('This copy of the repository does not have commit ' + renderer[:7] + '. Run: git fetch origin')
    return shown.stdout.decode('utf8').replace('\r\n', '\n')

def stage(repo, staging):
    """Write the patched private copies of the runtime sources. tests/preview/run.py uses the same ones."""
    for name, original in sources.items():
        data = original_text(repo, original)
        (staging / name).write_text(data.rstrip() + '\n', encoding='utf8', newline='\n')
    subprocess.run(['git', 'apply', '--no-index', str(src / 'preview.patch')], cwd=staging, check=True)
    for name in ['preview.cpp', 'observe.h', 'bmp.h', 'mesh.h']:
        shutil.copyfile(src / name, staging / name)

def main():
    if len(sys.argv)!=2:
        raise SystemExit('Supply a configured local build directory, e.g. private/complete')
    work=Path(sys.argv[1]).resolve()
    repo=Path.cwd()
    if not work.is_relative_to((repo/'private').resolve()) or not (work/'.s4-build-owner').is_file():
        raise SystemExit("Use a private build folder created by tools/build_game.py")
    with tempfile.TemporaryDirectory(dir=work) as folder:
        stage(repo, Path(folder))
        out = work / 'preview-src'
        shutil.copytree(folder, out, dirs_exist_ok=True)

    b=work/'build/game'
    s=(b/'build.ninja').read_text(encoding='utf8')
    for fn,name in [('os/files','local_files'),('os/gx2','local_gx2'),('sched/scheduler','local_stack'),('driver/headless','preview')]:
        source='runtime/'+fn+'.cpp'
        path=(out/(name+'.cpp')).as_posix().replace(':','$:').replace(' ','$ ')
        rule=re.compile(r'(?m)^(build [^\n]+?\.obj: CXX_COMPILER[^ ]+) [^\n]*?'+re.escape(source)+r' (\|\|[^\n]+)$')
        s,n=rule.subn(lambda m:m[1]+' '+path+' '+m[2],s)
        if n!=1:raise SystemExit('Expected a single Ninja compile rule for '+source)
        s=s.replace(source+'.obj',source+'.cpu-preview.obj')
    lines=s.splitlines()
    for i,line in enumerate(lines):
        if line.startswith('build ') and '.cpu-preview.obj:' in line:
            for j in range(i+1,i+9):
                if lines[j].startswith('  INCLUDES ='):
                    lines[j]+=' -I"'+repo.as_posix()+'" -I"'+(repo/'runtime/gfx').as_posix()+'"'
                    break
            else:raise SystemExit("Missing include path rule")
    s='\n'.join(lines)+'\n'
    for ext in ['exe','pdb','lib']:
        s=s.replace('headless.'+ext,'cpu-preview.'+ext)
    (b/'cpu-preview.ninja').write_text(s,encoding='utf8')
    subprocess.run(['ninja','-f','cpu-preview.ninja','-j2','cpu-preview.exe'],cwd=b,check=True)

if __name__=='__main__':
    main()
