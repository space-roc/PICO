# A tiny non-blocking web server for choosing the light from a phone or computer.

import socket

HEAD = (
    "<!DOCTYPE html><html><head>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Pumpkin light</title><style>"
    "body{font-family:sans-serif;background:#111;color:#eee;margin:12px}"
    "h2{color:#f90;margin:18px 0 6px}"
    "a{display:inline-block;margin:3px;padding:10px 14px;border-radius:6px;"
    "background:#333;color:#eee;text-decoration:none;border-left:10px solid #333}"
    "a.on{outline:3px solid #f90}"
    "</style></head><body><h1>Pumpkin light</h1>"
)


def start(port=80):
    server = socket.socket()
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(("0.0.0.0", port))
    server.listen(2)
    server.setblocking(False)
    return server


def _parse(request):
    parts = request.split(b"\r\n", 1)[0].split()
    if len(parts) < 2:
        return None, {}
    path, _, query = parts[1].decode().partition("?")
    params = {}
    for pair in query.split("&"):
        key, _, value = pair.partition("=")
        if key:
            params[key] = value
    return path, params


def _page(sections):
    yield HEAD
    for title, links in sections:
        yield "<h2>{}</h2>".format(title)
        for label, href, active, swatch in links:
            yield "<a href='{}'{} style='border-left-color:{}'>{}</a>".format(
                href, " class='on'" if active else "", swatch, label)
    yield "</body></html>"


def poll(server, on_set, sections):
    """Handle one waiting request, if any. Returns straight away when there is none.

    on_set(params) is called for /set?name=value requests; sections() returns
    ((title, ((label, href, active, swatch colour), ...)), ...)."""
    try:
        conn, _ = server.accept()
    except OSError:
        return
    try:
        conn.settimeout(0.3)
        path, params = _parse(conn.recv(512))
        conn.settimeout(2)
        if path == "/set":
            on_set(params)
            conn.sendall(b"HTTP/1.0 303 See Other\r\nLocation: /\r\nConnection: close\r\n\r\n")
        elif path == "/":
            conn.sendall(b"HTTP/1.0 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n\r\n")
            for chunk in _page(sections()):
                conn.sendall(chunk)
        else:
            conn.sendall(b"HTTP/1.0 404 Not Found\r\nConnection: close\r\n\r\n")
    except OSError:
        pass
    finally:
        conn.close()
