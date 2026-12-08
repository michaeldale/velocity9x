# A local stand-in for the v9update server, for testing V9XUPD.EXE /CHECK
# /SERVER=http://10.0.2.2:<port> from an 86Box guest (slirp host = 10.0.2.2).
# Serves one release folder: the check reply, its SIGNED.TXT, notes and zips.
# Usage: python -I serve.py <release folder> <version> <port>
import hashlib, os, sys, urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

folder, version, port = sys.argv[1], sys.argv[2], int(sys.argv[3])
base = 'http://10.0.2.2:%d' % port


def package(family):
    name = 'velocity9x-%s-%s.zip' % (version, family)
    path = os.path.join(folder, name)
    data = open(path, 'rb').read()
    return name, data


class Handler(BaseHTTPRequestHandler):
    def send_text(self, text, code=200):
        body = text.encode('ascii')
        self.send_response(code)
        self.send_header('Content-Type', 'text/plain')
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        url = urllib.parse.urlparse(self.path)
        query = urllib.parse.parse_qs(url.query)
        sys.stderr.write('GET %s\n' % self.path)
        if url.path == '/v9update/check':
            family = query.get('family', [''])[0]
            name, data = package(family)
            reply = ('[update]\nstatus=update\napp=velocity9x\nchannel=stable\n'
                     'installed=%s\nlatest=%s\nsequence=999\nreleased=2026-12-08\n'
                     'notes=%s/v9update/notes/velocity9x/%s\n'
                     'signed=%s/v9update/signed/velocity9x/%s\n\n'
                     '[package]\nfamily=%s\nfile=%s\nurl=%s/v9update/get/1/%s\n'
                     'size=%d\nmd5=%s\nsha256=%s\n') % (
                query.get('version', [''])[0], version, base, version, base,
                version, family, name, base, name, len(data),
                hashlib.md5(data).hexdigest(), hashlib.sha256(data).hexdigest())
            self.send_text(reply)
            return
        if url.path.startswith('/v9update/signed/'):
            # Byte for byte: text mode would turn CRLF into LF and break
            # the signature.
            body = open(os.path.join(folder, 'SIGNED.TXT'), 'rb').read()
            self.send_response(200)
            self.send_header('Content-Type', 'text/plain')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if url.path.startswith('/v9update/notes/'):
            self.send_text('Velocity9x %s (local test server)\r\n' % version)
            return
        if url.path.startswith('/v9update/get/'):
            name = url.path.rsplit('/', 1)[1]
            data = open(os.path.join(folder, os.path.basename(name)), 'rb').read()
            self.send_response(200)
            self.send_header('Content-Type', 'application/zip')
            self.send_header('Content-Length', str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        self.send_text('not found\n', 404)

    def do_POST(self):
        length = int(self.headers.get('Content-Length', '0'))
        self.rfile.read(length)
        sys.stderr.write('POST %s (%d bytes, discarded)\n' % (self.path, length))
        self.send_text('ok\n')


ThreadingHTTPServer(('0.0.0.0', port), Handler).serve_forever()
