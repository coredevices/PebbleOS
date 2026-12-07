# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import errno
import http.client
import http.server
import socket
import ssl
import subprocess
import threading
import time

import pytest
from conftest import DUT_IPV4, ECHO, HOST_IPV4, send_creds, udp
from pki import Pki, pem

HTTP = 8080
HTTPS = 8443
SERVER = "server.test"
# A name with an IPv4 and an IPv6 address
DUAL = "dual.test"
# What the host server was asked
SEEN = []
BIG = bytes(i % 251 for i in range(100_000))


def _fnv(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return f"{h:08x}"


def _request(method, url, body=None, u=None):
    """Has the stack make a request, returning the result, status, body and Location."""
    u = u or udp()
    cmd = f"http {method} {url}" + (f" {body}" if body is not None else "")
    u.sendto(cmd.encode(), (DUT_IPV4, ECHO))
    ret, status, length, digest, location = u.recvfrom(512)[0].decode().split(" ", 4)
    return int(ret), int(status), int(length), digest, location


class _Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def _body(self, data, chunked=False, close=False):
        self.send_response(200)
        if chunked:
            self.send_header("Transfer-Encoding", "chunked")
        elif not close:
            self.send_header("Content-Length", str(len(data)))
        self.send_header("Connection", "close")
        self.end_headers()
        if chunked:
            for i in range(0, len(data), 4000):
                part = data[i : i + 4000]
                self.wfile.write(f"{len(part):x};ext=1\r\n".encode() + part + b"\r\n")
            self.wfile.write(b"0\r\nTrailer: x\r\n\r\n")
        elif self.command != "HEAD":
            self.wfile.write(data)

    def do_GET(self):
        SEEN.append((self.command, self.path, dict(self.headers)))
        if self.path == "/length":
            self._body(BIG)
        elif self.path == "/chunked":
            self._body(BIG, chunked=True)
        elif self.path == "/close":
            self._body(BIG, close=True)
        elif self.path == "/redirect":
            self.send_response(302)
            self.send_header("Location", "/length")
            self.send_header("Content-Length", "0")
            self.end_headers()
        elif self.path == "/interim":
            self.send_response_only(100)
            self.end_headers()
            self._body(b"after 100\n")
        elif self.path == "/empty":
            self.send_response(204)
            self.end_headers()
        else:
            self.send_error(404)

    do_HEAD = do_GET

    def _chunks(self):
        data = b""
        while size := int(self.rfile.readline().split(b";")[0], 16):
            data += self.rfile.read(size)
            self.rfile.readline()
        self.rfile.readline()
        return data

    def do_POST(self):
        if self.headers.get("Transfer-Encoding") == "chunked":
            data = self._chunks()
        else:
            data = self.rfile.read(int(self.headers["Content-Length"]))
        SEEN.append((self.command, self.path, dict(self.headers)))
        self._body(data[::-1])


class _Server(http.server.ThreadingHTTPServer):
    daemon_threads = True


@pytest.fixture
def server():
    SEEN.clear()
    srv = _Server(("0.0.0.0", 0), _Handler)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    yield f"http://{HOST_IPV4}:{srv.server_address[1]}"
    srv.shutdown()
    srv.server_close()


@pytest.mark.parametrize("path", ["/length", "/chunked", "/close"])
def test_client_framing(dut, server, path):
    assert _request("GET", server + path) == (0, 200, len(BIG), _fnv(BIG), "-")


def test_client_request(dut, server):
    assert _request("GET", server + "/length?a=1#frag")[0] == 0
    method, path, headers = SEEN[-1]
    assert (method, path) == ("GET", "/length?a=1")
    assert headers["Host"] == server.removeprefix("http://")
    assert headers["Connection"] == "close"
    assert headers["User-Agent"] == "PebbleOS"


def test_client_post(dut, server):
    ret, status, length, digest, _ = _request("POST", server + "/post", "some body")
    assert (ret, status, length, digest) == (0, 200, 9, _fnv(b"ydob emos"))
    assert SEEN[-1][2]["Content-Type"] == "text/plain"
    # Without a body, its length still goes
    assert _request("POST", server + "/post")[:3] == (0, 200, 0)
    assert SEEN[-1][2]["Content-Length"] == "0"


@pytest.mark.parametrize("framing", ["Content-Length", "Transfer-Encoding"])
def test_client_upload(dut, server, framing):
    # A body given in pieces, with its length or in chunks
    n = 50_000
    body = f"@{n}" if framing == "Content-Length" else f"@{n},chunks"
    ret, status, length, digest, _ = _request("POST", server + "/post", body)
    assert (ret, status, length, digest) == (0, 200, n, _fnv(BIG[:n][::-1]))
    assert framing in SEEN[-1][2]


def test_client_early_response(dut):
    # A refusal that comes while the body is being sent, from a server that does not take it
    srv = socket.create_server(("0.0.0.0", 0))
    srv.settimeout(10)

    def run():
        c, _ = srv.accept()
        c.recv(1000)
        c.sendall(b"HTTP/1.1 413 Content Too Large\r\nContent-Length: 0\r\n\r\n")
        time.sleep(0.5)
        c.close()
        srv.close()

    threading.Thread(target=run, daemon=True).start()
    url = f"http://{HOST_IPV4}:{srv.getsockname()[1]}/"
    assert _request("POST", url, "@2000000")[:2] == (0, 413)


def test_client_slow_body(dut):
    # Each wait for more of the body has the time of the request, 10 s, anew
    srv = socket.create_server(("0.0.0.0", 0))
    srv.settimeout(10)

    def run():
        c, _ = srv.accept()
        c.recv(1000)
        c.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\n")
        for b in b"hello":
            time.sleep(2.5)
            c.sendall(bytes([b]))
        c.close()
        srv.close()

    threading.Thread(target=run, daemon=True).start()
    u = udp()
    u.settimeout(30)
    url = f"http://{HOST_IPV4}:{srv.getsockname()[1]}/"
    assert _request("GET", url, u=u)[:4] == (0, 200, 5, _fnv(b"hello"))


def test_client_head_and_no_content(dut, server):
    assert _request("HEAD", server + "/length")[:3] == (0, 200, 0)
    assert _request("GET", server + "/empty")[:3] == (0, 204, 0)


def test_client_interim_and_redirect(dut, server):
    assert _request("GET", server + "/interim")[:4] == (
        0,
        200,
        10,
        _fnv(b"after 100\n"),
    )
    assert _request("GET", server + "/redirect") == (0, 302, 0, _fnv(b""), "/length")
    assert _request("GET", server + "/missing")[:2] == (0, 404)


def test_client_over_ipv6(dut, link):
    ll = link.ll()
    srv = socket.create_server(("::", 0), family=socket.AF_INET6)
    srv.settimeout(10)
    u = udp()
    u.sendto(
        f"http GET http://[{ll}]:{srv.getsockname()[1]}/v6".encode(), (DUT_IPV4, ECHO)
    )
    c, _ = srv.accept()
    req = c.recv(1000)
    assert req.startswith(b"GET /v6 HTTP/1.1\r\n")
    assert f"Host: [{ll}]:".encode() in req
    c.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nv6")
    c.close()
    srv.close()
    ret, status, length, digest, _ = u.recvfrom(512)[0].decode().split(" ", 4)
    assert (int(ret), int(status), int(length), digest) == (0, 200, 2, _fnv(b"v6"))


def _raw(response, close=True):
    """A server answering one request with exactly ``response``."""
    srv = socket.create_server(("0.0.0.0", 0))
    srv.settimeout(10)

    def run():
        c, _ = srv.accept()
        c.recv(1000)
        c.sendall(response)
        if close:
            c.close()
        srv.close()

    threading.Thread(target=run, daemon=True).start()
    return f"http://{HOST_IPV4}:{srv.getsockname()[1]}/"


@pytest.mark.parametrize(
    "response",
    [
        b"HTTP/2 200 OK\r\n\r\n",
        b"HTTP/1.1 20 OK\r\n\r\n",
        b"HTTP/1.1 200 OK\r\nno colon\r\n\r\n",
        b"HTTP/1.1 200 OK\r\nBad Name: x\r\n\r\n",
        b"HTTP/1.1 200 OK\r\nContent-Length: 1x\r\n\r\n",
        b"HTTP/1.1 200 OK\r\nContent-Length: 2\r\nContent-Length: 3\r\n\r\nab",
        b"HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nshort",
        b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n",
        b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\nabc\r\n0\r\n\r\n",
        b"HTTP/1.1 101 Switching Protocols\r\n\r\n",
        b"HTTP/1.1 200 OK\r\n",
        b"HTTP/1.1 200 OK\r\nContent-Length: 2\x00 3\r\n\r\nab",
    ],
    ids=[
        "version",
        "status",
        "no-colon",
        "space-in-name",
        "bad-length",
        "two-lengths",
        "short-body",
        "bad-chunk-size",
        "long-chunk",
        "upgrade",
        "no-end",
        "nul",
    ],
)
def test_client_refuses(dut, response):
    assert _request("GET", _raw(response))[0] == -errno.EPROTO


def test_client_limits(dut):
    url = _raw(b"HTTP/1.1 200 OK\r\nX: " + b"a" * 1000 + b"\r\n\r\n")
    assert _request("GET", url)[0] == -errno.EMSGSIZE
    # The body is not held to the line length
    url = _raw(b"HTTP/1.1 200 OK\r\nContent-Length: 3000\r\n\r\n" + b"b" * 3000)
    assert _request("GET", url)[:3] == (0, 200, 3000)


@pytest.mark.parametrize(
    "coding",
    ["chunked,", "chunked , ,", "gzip,, chunked", "chunked\r\nTransfer-Encoding:"],
)
def test_client_chunked_list(dut, coding):
    # Empty list elements do not count, nor does a line without codings
    url = _raw(
        b"HTTP/1.1 200 OK\r\nTransfer-Encoding: " + coding.encode() + b"\r\n\r\n"
        b"5\r\nhello\r\n0\r\n\r\n"
    )
    assert _request("GET", url)[:4] == (0, 200, 5, _fnv(b"hello"))


def test_client_bad_requests(dut):
    for url in [
        "ftp://x/",
        "http://",
        "http://user@host/",
        "http://h:99999/",
        "http://h\tx/",
    ]:
        assert _request("GET", url)[0] == -errno.EINVAL
    assert _request("G T", f"http://{HOST_IPV4}/")[0] == -errno.EINVAL
    # HTTPS needs CAs
    send_creds(udp())
    assert _request("GET", f"https://{HOST_IPV4}/")[0] == -errno.EINVAL
    assert _request("GET", f"http://{HOST_IPV4}:1/")[0] == -errno.ECONNREFUSED


@pytest.fixture
def https_server(clock, pki, tmp_path):
    cert, key = pki.issue(name=SERVER)
    c, k = tmp_path / "cert.pem", tmp_path / "key.pem"
    c.write_bytes(pem(cert))
    k.write_bytes(pem(key))
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(str(c), str(k))
    SEEN.clear()
    srv = _Server(("0.0.0.0", 0), _Handler)
    srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    yield srv.server_address[1]
    srv.shutdown()
    srv.server_close()


@pytest.fixture
def names(dut, link):
    """DNS on the host for the test names, which the stack is told to use."""
    p = subprocess.Popen(
        [
            "dnsmasq",
            "--no-daemon",
            "--conf-file=/dev/null",
            f"--interface={link.ifname}",
            "--bind-dynamic",
            "--except-interface=lo",
            "--no-resolv",
            "--no-hosts",
            f"--address=/{SERVER}/{HOST_IPV4}",
            f"--address=/{DUAL}/{HOST_IPV4}",
            f"--address=/{DUAL}/{link.ll()}",
        ],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    time.sleep(0.5)
    udp().sendto(b"dns", (DUT_IPV4, ECHO))
    dut.expect(r"net: dns 0")
    yield
    p.terminate()
    p.wait()


def test_client_https(dut, names, pki, https_server):
    u = udp()
    send_creds(u, ca=pki.ca)
    url = f"https://{SERVER}:{https_server}"
    assert _request("GET", url + "/chunked", u=u) == (0, 200, len(BIG), _fnv(BIG), "-")
    # Checked against the name in the URL
    other = Pki(pki.kind)
    send_creds(u, ca=other.ca)
    assert _request("GET", url + "/length", u=u)[0] == -errno.EACCES


def test_client_next_address(dut, names):
    # Nothing listens over IPv4: the name's IPv6 address is tried after it
    srv = socket.create_server(("::", 0), family=socket.AF_INET6)
    srv.settimeout(10)

    def run():
        c, _ = srv.accept()
        c.recv(1000)
        c.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nv6")
        c.close()
        srv.close()

    threading.Thread(target=run, daemon=True).start()
    url = f"http://{DUAL}:{srv.getsockname()[1]}/"
    assert _request("GET", url)[:4] == (0, 200, 2, _fnv(b"v6"))


def _get(port, path, method="GET", body=None, headers=None, ctx=None, host=DUT_IPV4):
    if ctx is None:
        c = http.client.HTTPConnection(host, port, timeout=15)
    else:
        c = http.client.HTTPSConnection(host, port, timeout=15, context=ctx)
    c.request(method, path, body=body, headers=headers or {})
    r = c.getresponse()
    data = r.read()
    c.close()
    return r, data


def test_server(dut):
    r, data = _get(HTTP, "/")
    assert (r.status, data) == (200, b"hello over http\n")
    assert r.getheader("Content-Type") == "text/plain"
    assert r.getheader("Connection") == "close"
    r, data = _get(HTTP, "/", "HEAD")
    assert (r.status, r.getheader("Content-Length"), data) == (200, "16", b"")
    dut.expect(r"net: http serve 0")


def test_server_body(dut):
    payload = bytes(i % 7 + 65 for i in range(12000))
    r, data = _get(HTTP, "/echo", "POST", payload, {"Content-Type": "x/y"})
    assert (r.status, data, r.getheader("Content-Type")) == (200, payload, "x/y")
    r, data = _get(HTTP, f"/big?{len(BIG)}")
    assert (r.status, data) == (200, BIG)
    # A form's boundary makes a long type
    ctype = "multipart/form-data; boundary=------------------------" + "a" * 46
    r, data = _get(HTTP, "/echo", "POST", b"form", {"Content-Type": ctype})
    assert (r.status, data, r.getheader("Content-Type")) == (200, b"form", ctype)


def test_server_headers(dut):
    r, data = _get(HTTP, "/header", headers={"X-Echo": "some value"})
    assert (r.status, data, r.getheader("X-Seen")) == (200, b"some value", "some value")
    assert _get(HTTP, "/header")[0].status == 400
    r, _ = _get(HTTP, "/moved")
    assert (r.status, r.getheader("Location")) == (302, "/")
    # More fields than there is room for
    r, _ = _get(HTTP, "/", headers={f"X-{i}": "v" * 60 for i in range(10)})
    assert r.status == 431
    # A field the handler gave that cannot be sent: an error without it
    r, _ = _get(HTTP, "/refused")
    assert (r.status, r.getheader("X Bad")) == (400, None)


def test_server_slow_handler(dut):
    # The time to send starts when the handler responds
    r, data = _get(HTTP, "/slow")
    assert (r.status, data) == (200, b"hello over http\n")
    dut.expect(r"net: http serve 0")


def test_server_unknown_length(dut):
    r, data = _get(HTTP, "/chunks?30000")
    assert (r.status, data) == (200, BIG[:30000])
    assert r.getheader("Transfer-Encoding") == "chunked"
    assert r.getheader("Content-Length") is None
    r, data = _get(HTTP, "/chunks?0")
    assert (r.status, data) == (200, b"")
    r, data = _get(HTTP, "/chunks?3000", "HEAD")
    assert (r.status, data) == (200, b"")
    # HTTP/1.0 takes no chunks: the body ends with the connection
    s = socket.create_connection((DUT_IPV4, HTTP), timeout=10)
    s.sendall(b"GET /chunks?3000 HTTP/1.0\r\n\r\n")
    resp = b""
    while part := s.recv(4096):
        resp += part
    s.close()
    head, _, data = resp.partition(b"\r\n\r\n")
    assert b"Transfer-Encoding" not in head
    assert data == BIG[:3000]


def test_server_unescape(dut):
    r, data = _get(HTTP, "/unescape?a%20b%2Fc%3f")
    assert (r.status, data) == (200, b"a b/c?")
    assert _get(HTTP, "/unescape?a%zz")[0].status == 400
    assert _get(HTTP, "/unescape?a%00")[0].status == 400


def test_server_expect_continue(dut):
    s = socket.create_connection((DUT_IPV4, HTTP), timeout=10)
    s.sendall(
        b"POST /echo HTTP/1.1\r\nHost: x\r\nContent-Length: 4\r\n"
        b"Expect: 100-continue\r\n\r\n"
    )
    assert s.recv(100) == b"HTTP/1.1 100 Continue\r\n\r\n"
    s.sendall(b"body")
    r = http.client.HTTPResponse(s)
    r.begin()
    assert (r.status, r.read()) == (200, b"body")
    s.close()
    # None once the response has started
    s = socket.create_connection((DUT_IPV4, HTTP), timeout=10)
    s.sendall(
        b"POST /stream HTTP/1.1\r\nHost: x\r\nContent-Length: 4\r\n"
        b"Expect: 100-continue\r\n\r\nbody"
    )
    r = http.client.HTTPResponse(s)
    r.begin()
    assert (r.status, r.read()) == (200, b"body")
    s.close()


def test_server_no_content(dut):
    r, data = _get(HTTP, "/none")
    assert (r.status, r.getheader("Content-Length"), data) == (204, None, b"")


@pytest.mark.parametrize(
    "request_, status",
    [
        (b"GET /missing HTTP/1.1\r\n\r\n", 404),
        (b"DELETE / HTTP/1.1\r\n\r\n", 405),
        (b"GET / HTTP/2.0\r\n\r\n", 400),
        (b"GET http://x/ HTTP/1.1\r\n\r\n", 400),
        (b"GET / HTTP/1.1\r\nBad Name: x\r\n\r\n", 400),
        (b"GET / HTTP/1.1\r\nX: a\x00b\r\n\r\n", 400),
        (b"POST /echo HTTP/1.1\r\nContent-Length: 1, 2\r\n\r\n", 400),
        (b"GET /" + b"a" * 600 + b" HTTP/1.1\r\n\r\n", 431),
        (b"POST /echo HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", 411),
        (b"POST /echo HTTP/1.1\r\nTransfer-Encoding: chunked,\r\n\r\n", 411),
        (b"POST /echo HTTP/1.1\r\nTransfer-Encoding: gzip\r\n\r\n", 501),
        (b"POST /echo HTTP/1.1\r\nContent-Length: 20000\r\n\r\n", 413),
    ],
    ids=[
        "missing",
        "method",
        "version",
        "absolute-form",
        "space-in-name",
        "nul",
        "bad-length",
        "long-line",
        "chunked",
        "chunked-list",
        "coding",
        "too-large",
    ],
)
def test_server_refuses(dut, request_, status):
    s = socket.create_connection((DUT_IPV4, HTTP), timeout=10)
    s.sendall(request_)
    r = http.client.HTTPResponse(s)
    r.begin()
    assert r.status == status
    r.read()
    s.close()


def test_server_over_ipv6(dut, link):
    ll = next(a for a in dut.ipv6() if a.startswith("fe80:"))
    r, data = _get(HTTP, "/", host=f"{ll}%{link.ifname}")
    assert (r.status, data) == (200, b"hello over http\n")


def test_server_https(dut, pki):
    cert, key = pki.issue()
    send_creds(udp(), cert=cert, key=key)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    ctx.load_verify_locations(cadata=pem(pki.ca).decode())
    ctx.check_hostname = False
    r, data = _get(HTTPS, f"/big?{len(BIG)}", ctx=ctx)
    assert (r.status, data) == (200, BIG)
    dut.expect(r"net: http serve 0")
