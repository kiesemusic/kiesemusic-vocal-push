# Baut Assets/burps.bin aus den Rülps-WAVs (Name: "Burp - GR<n> <Note>.wav")
# Trimmt Anfang/Ende, blendet sauber ein/aus, normalisiert, mono, 16 Bit.
import wave, glob, re, struct, sys, os, hashlib
import numpy as np
NAMES = ['C','C#','D','D#','E','F','F#','G','G#','A','A#','B']
def load(f):
    w = wave.open(f); n = w.getnframes(); ch = w.getnchannels(); sw = w.getsampwidth(); raw = w.readframes(n)
    if sw == 3:
        b = np.frombuffer(raw, np.uint8).reshape(-1, 3)
        v = (b[:,0].astype(np.int32) | (b[:,1].astype(np.int32) << 8) | (b[:,2].astype(np.int32) << 16)); v = np.where(v >= 1 << 23, v - (1 << 24), v)
        x = v.astype(float) / (1 << 23)
    elif sw == 2: x = np.frombuffer(raw, np.int16).astype(float) / 32768
    else: raise SystemExit("unsupported " + f)
    return x.reshape(-1, ch).mean(1), w.getframerate()
src, dst = sys.argv[1], sys.argv[2]
entries, seen = [], set()
for f in sorted(glob.glob(os.path.join(src, '*.wav'))):
    m = re.search(r'GR(\d+)\s+([A-G]#?)(-?\d)', os.path.basename(f))
    if not m: print("skip", f); continue
    midi = NAMES.index(m.group(2)) + 12 * (int(m.group(3)) + 1); grp = int(m.group(1))
    x, fs = load(f)
    h = hashlib.md5(np.round(x * 1e6).astype(np.int64).tobytes()).hexdigest()
    if h in seen: print("doppelt, übersprungen:", os.path.basename(f)); continue
    seen.add(h)
    hop = int(0.002 * fs); k = len(x) // hop
    env = np.sqrt(np.mean(x[:k*hop].reshape(k, hop) ** 2, 1)); ed = 20 * np.log10(env + 1e-9); pk = ed.max()
    s = max(0, (np.argmax(ed > pk - 40) - 1) * hop)
    e = min(len(x), (len(ed) - np.argmax(ed[::-1] > pk - 42) + 10) * hop)
    y = x[s:e].copy()
    fi = int(0.002 * fs); fo = int(0.015 * fs)
    y[:fi] *= np.linspace(0, 1, fi); y[-fo:] *= np.linspace(1, 0, fo) ** 2
    y -= np.mean(y)
    y /= max(1e-6, np.abs(y).max()) / 0.9
    rms = float(np.sqrt(np.mean(y[np.abs(y) > 0.02] ** 2)))
    entries.append((midi, grp, fs, y, rms))
    print("%-26s midi %d gr %d  %.3f s  rms %.3f" % (os.path.basename(f), midi, grp, len(y) / fs, rms))
with open(dst, 'wb') as o:
    o.write(b'KMBP'); o.write(struct.pack('<I', len(entries)))
    for midi, grp, fs, y, rms in entries:
        o.write(struct.pack('<iiiif', midi, grp, fs, len(y), rms))
        o.write(np.clip(np.round(y * 32767), -32768, 32767).astype('<i2').tobytes())
print(len(entries), "Samples ->", dst, os.path.getsize(dst), "Bytes")
