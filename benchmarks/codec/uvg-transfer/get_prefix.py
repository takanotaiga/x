"""Retrieve exactly two raw frames per CC BY 4.0 sequence; no redirects or retries."""
from pathlib import Path
from urllib.request import Request, build_opener, HTTPRedirectHandler
import argparse, json, hashlib, re, signal
import resource

FORMATS = {'SyntheticCity': 8, 'WinterDrive': 16}
SAMPLES = 3840 * 2160
HOST = 'https://ultravideo.fi/UVG-VCM/'
COUNT = 2


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


def fetch(name, directory):
    bits = FORMATS[name]
    frame = 3 * SAMPLES * (bits // 8)
    total = frame * 600
    amount = COUNT * frame
    url = HOST + f'{name}/{name}_3840x2160_60fps_yuv444_{bits}bits_600.yuv'
    target = directory/(name+'.raw')
    digest = hashlib.sha256()
    opener = build_opener(NoRedirect)
    signal.alarm(175)
    with target.with_suffix('.partial').open('xb') as f:
        req = Request(url, headers={'Range': f'bytes=0-{amount-1}', 'Accept-Encoding': 'identity'})
        with opener.open(req, timeout=80) as resp:
            if (resp.status != 206 or resp.geturl() != url or
                resp.headers.get('Content-Range') != f'bytes 0-{amount-1}/{total}' or
                resp.headers.get('Content-Length') != str(amount) or
                resp.headers.get('Content-Encoding', 'identity') != 'identity'):
                raise ValueError(('unexpected range', resp.status, resp.headers.get('Content-Range'),
                                  resp.headers.get('Content-Length')))
            while f.tell() < amount:
                data = resp.read(min(1<<20, amount-f.tell()))
                if not data:
                    raise ValueError('short range')
                f.write(data)
                digest.update(data)
    signal.alarm(0)
    if target.exists():
        raise FileExistsError(target)
    target.with_suffix('.partial').rename(target)
    print(json.dumps(dict(name=name, source=url, byte_count=amount, sha256=digest.hexdigest(),
                          total=total)), flush=True)


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('source', choices=FORMATS)
    p.add_argument('work', type=Path)
    a = p.parse_args()
    resource.setrlimit(resource.RLIMIT_AS, (4 << 30, 4 << 30))
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    fetch(a.source, a.work)
