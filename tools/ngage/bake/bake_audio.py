"""PC GTA III audio -> N-Gage: IMA ADPCM mono at min(rate, 8000 Hz).

    python bake_audio.py <gamefiles/liberty> <out-dir> [--jobs N] [--sfx-only|--streams-only]

Writes (format: src/ngage/assets/ngasset.h, "Audio"):
    <out>/audio/sfx.sdt, <out>/audio/sfx.raw  - the sound bank, PC sample order
    <out>/audio/<NAME>.wav                   - streams (radio, scanner, mission audio)
Needs ffmpeg on PATH (its adpcm_ima_wav encoder is bit-exact with
src/ngage/audio/ima_adpcm.cpp, checked by tests/ngage/test_audio.cpp).
"""
import argparse, concurrent.futures as cf, os, struct, subprocess, sys, time

RATE, BLOCK = 8000, 256
SPB = 1 + 2 * (BLOCK - 4)            # samples per block (505)
NG_SFX_MAGIC, NG_SFX_VERSION = 0x5846534E, 1


def ffmpeg_ima(args_in, data_in, rate_out):
    """Run ffmpeg, return the IMA ADPCM data chunk bytes."""
    cmd = ['ffmpeg', '-hide_banner', '-loglevel', 'error', '-nostdin'] + args_in + [
        '-ac', '1', '-ar', str(rate_out), '-c:a', 'adpcm_ima_wav', '-block_size', str(BLOCK), '-f', 'wav', 'pipe:1']
    r = subprocess.run(cmd, input=data_in, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if r.returncode:
        raise RuntimeError(r.stderr.decode(errors='replace').strip() or 'ffmpeg failed')
    return wav_data(r.stdout)


def wav_data(b):
    """Data chunk of a WAV written to a pipe (sizes may be unset: take the rest)."""
    o = 12
    while o + 8 <= len(b):
        cid, n = b[o:o + 4], struct.unpack_from('<I', b, o + 4)[0]
        if cid == b'data':
            end = o + 8 + n
            return b[o + 8:end if 0 < n < 0xFFFFFFF0 and end <= len(b) else len(b)]
        o += 8 + n + (n & 1)
    raise RuntimeError('no data chunk')


def bake_sfx(src, out, jobs):
    sdt = open(os.path.join(src, 'audio', 'sfx.SDT'), 'rb').read()
    raw = open(os.path.join(src, 'audio', 'sfx.RAW'), 'rb')
    entries = [struct.unpack_from('<IIIii', sdt, i * 20) for i in range(len(sdt) // 20)]
    pcm = []
    for off, size, rate, ls, le in entries:
        raw.seek(off)
        pcm.append(raw.read(size))

    def one(i):
        off, size, rate, ls, le = entries[i]
        n = size // 2
        if n == 0:
            return b'', 0, RATE, 0, 0, -1
        ro = min(rate, RATE)
        data = ffmpeg_ima(['-f', 's16le', '-ar', str(rate), '-ac', '1', '-i', 'pipe:0'], pcm[i], ro)
        ns = (n * ro + rate // 2) // rate
        ns = min(ns, len(data) // BLOCK * SPB + (1 + 2 * (len(data) % BLOCK - 4) if len(data) % BLOCK > 4 else 0))
        nb = (ns + SPB - 1) // SPB                         # drop padding blocks beyond the sound
        last = ns - (nb - 1) * SPB                          # samples in the last block
        data = data[:(nb - 1) * BLOCK + 4 + (last - 1 + 1) // 2] if nb else b''
        # PC sfx.SDT loop points are byte offsets into the 16-bit data
        # (sampman_oal divides by 2); NgSfxEntry stores output samples
        lss = (ls // 2 * ro + rate // 2) // rate if ls > 0 else 0
        les = -1 if le < 0 else min(ns, (le // 2 * ro + rate // 2) // rate)
        if les != -1 and les <= lss:
            lss, les = 0, -1
        return data, ns, ro, lss, les

    with cf.ThreadPoolExecutor(jobs) as ex:
        res = list(ex.map(one, range(len(entries))))
    os.makedirs(os.path.join(out, 'audio'), exist_ok=True)
    body, table = bytearray(), bytearray()
    for data, ns, ro, lss, les in res:
        table += struct.pack('<IIIIii', len(body), len(data), ro, ns, lss, les)
        body += data
    hdr = struct.pack('<IHHI', NG_SFX_MAGIC, NG_SFX_VERSION, BLOCK, len(res))
    open(os.path.join(out, 'audio', 'sfx.sdt'), 'wb').write(hdr + table)
    open(os.path.join(out, 'audio', 'sfx.raw'), 'wb').write(body)
    src_bytes = sum(e[1] for e in entries)
    print('sfx: %d sounds, %.1f MB -> %.1f MB' % (len(res), src_bytes / 1e6, len(body) / 1e6))
    return len(body)


def bake_streams(src, out, jobs, budget=None):
    adir = os.path.join(src, 'audio')
    names = sorted(f for f in os.listdir(adir) if f.lower().endswith(('.wav', '.mp3')))
    os.makedirs(os.path.join(out, 'audio'), exist_ok=True)

    start = time.time()

    def one(f):
        dst = os.path.join(out, 'audio', os.path.splitext(f)[0].upper() + '.wav')
        srcf = os.path.join(adir, f)
        # resumable: keep outputs newer than their source; stop starting new
        # files once the time budget is used (run again to continue)
        if os.path.exists(dst) and os.path.getmtime(dst) >= os.path.getmtime(srcf):
            return os.path.getsize(srcf), os.path.getsize(dst)
        if budget and time.time() - start > budget:
            return None
        tmp = dst + '.part'
        cmd = ['ffmpeg', '-hide_banner', '-loglevel', 'error', '-nostdin', '-y', '-i', os.path.join(adir, f),
               '-ac', '1', '-ar', str(RATE), '-c:a', 'adpcm_ima_wav', '-block_size', str(BLOCK), '-map_metadata', '-1',
               '-f', 'wav', tmp]
        r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if r.returncode:
            raise RuntimeError('%s: %s' % (f, r.stderr.decode(errors='replace').strip()))
        os.replace(tmp, dst)
        return os.path.getsize(srcf), os.path.getsize(dst)

    with cf.ThreadPoolExecutor(jobs) as ex:
        res = list(ex.map(one, names))
    sizes = [r for r in res if r]
    a, b = sum(s[0] for s in sizes), sum(s[1] for s in sizes)
    left = len(res) - len(sizes)
    print('streams: %d of %d files, %.1f MB -> %.1f MB%s' % (len(sizes), len(names), a / 1e6, b / 1e6,
          ' (%d left: run again)' % left if left else ''))
    return b


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('src'); ap.add_argument('out')
    ap.add_argument('--jobs', type=int, default=os.cpu_count() or 4)
    ap.add_argument('--budget', type=float, help='streams: seconds before no new file is started (resumable)')
    g = ap.add_mutually_exclusive_group()
    g.add_argument('--sfx-only', action='store_true'); g.add_argument('--streams-only', action='store_true')
    a = ap.parse_args()
    total = 0
    if not a.streams_only: total += bake_sfx(a.src, a.out, a.jobs)
    if not a.sfx_only: total += bake_streams(a.src, a.out, a.jobs, a.budget)
    print('audio total %.1f MB' % (total / 1e6))


if __name__ == '__main__':
    main()
