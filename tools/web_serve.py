#!/usr/bin/env python3
"""A local server for the browser version (docs/WEB.md): the page from build/web and the game data
(data1.manifest, data1.cab) under data/, with range requests as the real host answers them, and
optionally a slow, late or unreliable line to test the data loader (web/data.js) on. With --site,
the project's web page at / and all that under play/, as GitHub Pages has them.

  tools/web_serve.py [--port 8643] [--root build/web] [--data work/web-data] [--site site]
                     [--rate KB/s] [--latency ms] [--fail 0.05] [--no-ranges] [--cors]
                     [--max-age seconds]
"""
import argparse
import os
import random
import re
import threading
import time
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--port', type=int, default=8643)
    ap.add_argument('--root', default=os.path.join(ROOT, 'build', 'web'))
    ap.add_argument('--data', default=os.path.join(ROOT, 'work', 'web-data'))
    ap.add_argument('--rate', type=float, default=0, help='KB per second of the data, all requests together (0: as fast as it goes)')
    ap.add_argument('--latency', type=float, default=0, help='ms before each data answer')
    ap.add_argument('--fail', type=float, default=0, help='the share of data requests answered 503')
    ap.add_argument('--no-ranges', action='store_true', help='answer every request with the whole file')
    ap.add_argument('--cors', action='store_true', help='let pages of other origins fetch the data (the page is served elsewhere)')
    ap.add_argument('--max-age', type=int, default=0,
                    help='let the browser keep the page and the engine that long, as GitHub Pages does (600), to test an update')
    ap.add_argument('--site', help='the project\'s web page (site/) at /, the browser version under play/')
    opt = ap.parse_args()
    line = {'lock': threading.Lock(), 'free': 0.0}

    def throttle(n):
        """Waits until the line (shared by every request) has carried @p n more bytes"""
        if not opt.rate:
            return
        with line['lock']:
            now = time.monotonic()
            line['free'] = max(now, line['free']) + n / (opt.rate * 1024)
            delay = line['free'] - now
        time.sleep(delay)

    class Handler(SimpleHTTPRequestHandler):
        extensions_map = dict(SimpleHTTPRequestHandler.extensions_map, **{
            '.wasm': 'application/wasm', '.js': 'text/javascript', '.manifest': 'application/octet-stream',
            '.cab': 'application/octet-stream'})

        def __init__(self, *a, **k):
            super().__init__(*a, directory=opt.root, **k)

        def game_path(self, path):
            """The browser version's part of @p path (from /), or None for the project's page"""
            p = path.split('?', 1)[0]
            if not opt.site:
                return p
            return p[len('/play'):] if p == '/play' or p.startswith('/play/') else None

        def translate_path(self, path):
            p = self.game_path(path)
            # (one handler serves every request of a connection: the folder is set for each)
            self.directory = opt.site if p is None else opt.root
            if p is None:
                return super().translate_path(path)
            if p.startswith('/data/'):
                return os.path.join(opt.data, os.path.basename(p))
            return super().translate_path(p or '/')

        def end_headers(self):
            p = self.game_path(self.path)
            kept = opt.max_age and not (p and p.startswith('/data/'))
            self.send_header('Cache-Control', 'max-age=%d' % opt.max_age if kept else 'no-store')
            self.send_header('Accept-Ranges', 'none' if opt.no_ranges else 'bytes')
            if opt.cors:
                self.send_header('Access-Control-Allow-Origin', '*')
                self.send_header('Access-Control-Allow-Headers', 'Range')
                self.send_header('Access-Control-Expose-Headers', 'Content-Range, Content-Length')
            super().end_headers()

        def do_OPTIONS(self):
            self.send_response(204 if opt.cors else 405)
            self.end_headers()

        def do_GET(self):
            p = self.game_path(self.path)
            data = p is not None and p.startswith('/data/')
            path = self.translate_path(self.path)
            if not data or not os.path.isfile(path):
                return super().do_GET()
            if opt.latency:
                time.sleep(opt.latency / 1000)
            if random.random() < opt.fail:
                self.send_error(503, 'Dropped on purpose')
                return
            size = os.path.getsize(path)
            start, end = 0, size - 1
            m = re.fullmatch(r'bytes=(\d+)-(\d*)', self.headers.get('Range', ''))
            ranged = m and not opt.no_ranges
            if ranged:
                start = int(m.group(1))
                end = min(size - 1, int(m.group(2))) if m.group(2) else size - 1
                if start > end:
                    self.send_error(416)
                    return
            self.send_response(206 if ranged else 200)
            self.send_header('Content-Type', self.guess_type(path))
            self.send_header('Content-Length', str(end - start + 1))
            if ranged:
                self.send_header('Content-Range', 'bytes %d-%d/%d' % (start, end, size))
            self.end_headers()
            with open(path, 'rb') as f:
                f.seek(start)
                left = end - start + 1
                while left > 0:
                    piece = f.read(min(16384, left))
                    if not piece:
                        break
                    try:
                        self.wfile.write(piece)
                    except (BrokenPipeError, ConnectionResetError):
                        return
                    left -= len(piece)
                    throttle(len(piece))

    # (the default, 5 waiting connections, drops some of the catalogue's pictures)
    ThreadingHTTPServer.request_queue_size = 128
    server = ThreadingHTTPServer(('127.0.0.1', opt.port), Handler)
    print('http://localhost:%d/ (%spage: %s, data: %s)' % (opt.port, 'site: %s, under play/ the ' % opt.site if opt.site else '',
                                                       opt.root, opt.data), flush=True)
    server.serve_forever()


if __name__ == '__main__':
    main()
