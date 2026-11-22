# Erzeugt Assets/preview.bin aus dem Vorhör-Ton (3x C in verschiedenen Oktaven) für die Tastatur.
# Aufruf: python3 tools/make_preview.py Ton.wav
import sys, struct, subprocess, numpy as np
src = sys.argv[1]
raw = subprocess.run(['ffmpeg','-loglevel','error','-i',src,'-ac','1','-ar','48000','-f','f32le','-'],capture_output=True,check=True).stdout
x = np.frombuffer(raw, np.float32); fs = 48000
env = np.sqrt(np.convolve(x**2, np.ones(240)/240, 'same')); thr = 0.01 * env.max()
segs = []; i = 0
while i < len(x):
    if env[i] > thr:
        j = i
        while j < len(x) and (env[j] > thr or (j + 4800 < len(x) and (env[j:j+4800] > thr).any())): j += 1
        segs.append((i, j)); i = j
    else: i += 1
roots = []
out = b'KMPV' + struct.pack('<i', len(segs))
for a, b in segs:
    s = x[max(0, a - 48):b].copy()
    seg = s[2400:2400+8192] - s[2400:2400+8192].mean()
    ac = np.correlate(seg, seg, 'full')[len(seg)-1:]
    k = 24 + np.argmax(ac[24:1200]); m = int(round(69 + 12*np.log2(fs/k/440)))
    m = int(round(m / 12.0) * 12)          # es sind C-Töne
    s[-480:] *= np.linspace(1, 0, 480)
    pcm = np.clip(s * 32767, -32768, 32767).astype('<i2')
    out += struct.pack('<ii', m, len(pcm)) + pcm.tobytes()
    roots.append(m)
open('Assets/preview.bin', 'wb').write(out)
print('Töne (MIDI):', roots, ' Länge:', [round((b-a)/fs, 2) for a, b in segs], 's')
