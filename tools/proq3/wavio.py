import numpy as np
from scipy.io import wavfile
def write(path, x, fs):
    wavfile.write(path, fs, np.asarray(x, np.float32))
def read(path):
    fs, d = wavfile.read(path)
    d = d.astype(np.float64)
    return fs, (d[:,0] if d.ndim > 1 else d)
