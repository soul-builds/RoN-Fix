"""The updater tests' web server: python's own, and it can go on in the middle of a file (Range), as GitHub does.

    python -I serve.py PORT FOLDER

Beside FILE: FILE.cut holds a number of bytes after which every answer breaks off; FILE.whole makes it send the whole whatever was asked for;
FILE.asked collects what was asked for, a line each."""
import http.server, os, re, sys


class H(http.server.SimpleHTTPRequestHandler):
    def do_GET(s):
        p = s.translate_path(s.path)
        if not any(os.path.exists(p + e) for e in ('.cut', '.whole', '.asked')): return super().do_GET()
        with open(p, 'rb') as f: b = f.read()
        r = s.headers.get('Range'); m = re.fullmatch(r'bytes=(\d+)-', r or '')
        with open(p + '.asked', 'a') as f: f.write((r or 'all') + '\n')
        a = int(m[1]) if m and not os.path.exists(p + '.whole') else 0
        if a >= len(b): return s.send_error(416)
        s.send_response(206 if a else 200); s.send_header('Content-Length', str(len(b) - a))
        if a: s.send_header('Content-Range', 'bytes %d-%d/%d' % (a, len(b) - 1, len(b)))
        s.end_headers(); cut = int(open(p + '.cut').read()) if os.path.exists(p + '.cut') else len(b)
        s.wfile.write(b[a:a + cut]); s.close_connection = True


http.server.ThreadingHTTPServer(('127.0.0.1', int(sys.argv[1])), lambda *a: H(*a, directory=sys.argv[2])).serve_forever()
