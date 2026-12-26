"""Local Windows viewer for the CPU diagnostic. Uses only the selected owner's archive."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
FRAMES = [1500, 1900, 2760, 2940, 3000, 3050, 3100, 3160, 3230, 3520]

def main():
    if len(sys.argv) != 2:
        raise SystemExit("Supply the WUA path or the local archive path list.")
    game = Path(sys.argv[1]).resolve()
    if game.suffix.lower() == ".txt":
        game = Path(game.read_text(encoding="utf-16").splitlines()[0])
    root = Path.cwd()
    exe = root/"build/game/cpu-preview.exe"
    image = root/"generated/image.bin"
    script = HERE/"GamePad-Pro.txt"
    for item in (game, exe, image, script):
        if not item.is_file():
            raise SystemExit("Falta el archivo local " + item.name)
    if game.suffix.lower() != ".wua":
        raise SystemExit("Se requiere el archivo WUA del usuario.")
    if os.environ.get("S4_VALIDATE_ONLY")=="1":
        print("Local paths verified")
        return
    dest = Path(tempfile.mkdtemp(prefix="preview-", dir=root))
    print("Prueba con mandos virtuales. Las primeras imagenes tardan varios minutos.", flush=True)
    print("Se abriran las capturas en una ventana local. Cerrar la ventana detiene esta prueba.",flush=True)
    opts = dict(os.environ, S4_PREVIEW=" ".join(map(str, FRAMES)))
    player = r"""
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
$form = New-Object System.Windows.Forms.Form
$form.Text = 'Smash 4 Legacy | Preparando la prueba local'
$form.ClientSize = New-Object System.Drawing.Size(960,540)
$form.BackColor = [System.Drawing.Color]::FromArgb(21,26,37)
$pic = New-Object System.Windows.Forms.PictureBox
$pic.Dock='Fill'
$pic.SizeMode='Zoom'
$form.Controls.Add($pic)
$label = New-Object System.Windows.Forms.Label
$label.Dock='Fill'
$label.TextAlign='MiddleCenter'
$label.ForeColor=[System.Drawing.Color]::White
$label.Font=New-Object System.Drawing.Font('Segoe UI',14)
$pic.Controls.Add($label)
$timer=New-Object System.Windows.Forms.Timer
$timer.Interval=500
$script:last=-1
$timer.add_Tick({
  $running=Get-Process -Id ([int]$env:S4_RUN_ID) -ErrorAction SilentlyContinue
  $frame=(Get-Content -LiteralPath 'frames.txt' -Tail 3 -ErrorAction SilentlyContinue | Where-Object {$_ -match '^\d+ '} | Select-Object -Last 1)
  if($frame){$frame=($frame -split ' ')[0]}
  if($script:last -lt 0){$label.Text="Preparando la primera captura del cuadro 1500. Progreso $frame / 3650"}
  $latest=Get-ChildItem -Path 'screens' -Filter '*.bmp' -ErrorAction SilentlyContinue | Where-Object Length -eq 2073654 | Sort-Object Name | Select-Object -Last 1
  if($latest -and [int]$latest.BaseName -gt $script:last){
    try{$next=[System.Drawing.Bitmap]::FromFile($latest.FullName)}catch{return}
    $old=$pic.Image
    $pic.Image=$next
    if($old){$old.Dispose()}
    $label.Visible=$false
    $script:last=[int]$latest.BaseName
  }
  $form.Text="Smash 4 Legacy | Captura CPU $script:last | Progreso $frame / 3650"
  if(!$running){
    $timer.Stop()
    $form.Text="Smash 4 Legacy | Ultima captura $script:last | Prueba finalizada"
    if($script:last -lt 0){$label.Text='La prueba se interrumpio antes de la primera captura.'}
  }
})
$timer.Start()
[void]$form.ShowDialog()
$timer.Dispose()
if($pic.Image){$pic.Image.Dispose()}
"""
    with (dest/"console.txt").open("wb") as log:
        run = subprocess.Popen([exe,"--image",image,"--game",game,"--script",script,
                               "--frames","3650","--log","frames.txt"],cwd=dest,env=opts,
                               stdout=log,stderr=log,creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            subprocess.run(["powershell.exe","-NoProfile","-Command",player],cwd=dest,
                           env=dict(opts,S4_RUN_ID=str(run.pid)),check=True)
        finally:
            if run.poll() is None:
                run.terminate()
                run.wait()
                return
    if run.returncode or not (dest/"frames.txt").read_bytes().endswith(b"complete\n"):
        raise SystemExit("La prueba no termino. Revisa el registro privado.")

if __name__=="__main__":
    main()
