"""Apple TV remote web server: https://appletv.elliscode.com (Caddy) -> 127.0.0.1:8082.

    .venv/bin/python server/app.py

Serves the remote page (any browser: KaiOS phone, laptop, tablet) behind the same login as
android.elliscode.com (server/auth.py), and sends its key presses to the Apple TVs in tvs.json
(server/tvs.py). Login codes are printed here: "[login] code 12345678 for 192.168.0.57 (home)".
"""
import asyncio
import logging
import os
import sys
from pathlib import Path

from aiohttp import web

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from server import auth  # noqa: E402
from server.tvs import ACTIONS, KEYS, NotConnected, TVs  # noqa: E402

# Only Caddy (on this Mac) talks to the server; it provides the HTTPS site.
HOST = os.environ.get("HOST", "127.0.0.1")
PORT = int(os.environ.get("PORT") or 8082)
PUBLIC_DIR = Path(__file__).resolve().parent.parent / "public"

log = logging.getLogger("app")
TVS = web.AppKey("tvs", TVs)
BACKGROUND = web.AppKey("background", list)


def read_public(name):
    return (PUBLIC_DIR / name).read_text()


def html_attr(s):
    return s.replace("&", "&amp;").replace('"', "&quot;").replace("<", "&lt;")


def app_page(csrf):
    """The remote page with the session's CSRF token and style.css / app.js inlined, so every
    request after the page itself is an XHR carrying the token."""
    return (read_public("index.html")
            .replace("<!--CSRF-->", '<meta name="csrf" content="' + html_attr(csrf) + '">')
            .replace("<!--STYLE-->", "<style>\n" + read_public("style.css") + "</style>")
            .replace("<!--SCRIPT-->", "<script>\n" + read_public("app.js") + "</script>"))


@web.middleware
async def no_store(request, handler):
    response = await handler(request)
    response.headers.setdefault("Cache-Control", "no-store")
    return response


# Logged in: the remote. Otherwise: the login page (and, from home, a new code in the log).
async def index(request):
    s = auth.session(request)
    if s:
        response = web.Response(text=app_page(s["csrf"]), content_type="text/html")
        auth.refresh_session_cookie(request, response, s)
        return response
    response = web.Response(content_type="text/html")
    issued = auth.start_attempt(request, response)
    response.text = read_public("login.html").replace(
        "<!--NOTICE-->", "" if issued else "Login is only available from the home network")
    return response


async def login_js(request):
    return web.Response(text=read_public("login.js"), content_type="application/javascript")


# Raw input-type test page for the KaiOS keypad. Only in LAN_HTTP=1 test mode, never behind Caddy.
async def inputs_page(request):
    if not auth.LAN_HTTP:
        raise web.HTTPNotFound()
    return web.Response(text=read_public("inputs.html"), content_type="text/html")


# Browsers ask for /favicon.ico whatever the page links, so both paths serve the PNG.
async def favicon(request):
    return web.FileResponse(PUBLIC_DIR / "favicon.png",
                            headers={"Content-Type": "image/png", "Cache-Control": "public, max-age=86400"})


async def list_tvs(request):
    return web.json_response(request.app[TVS].status())


async def body_json(request):
    try:
        body = await request.json()
    except (ValueError, UnicodeDecodeError):
        return {}
    return body if isinstance(body, dict) else {}


def find_tv(request, body):
    tv = request.app[TVS].get(body.get("tv"))
    if not tv:
        raise web.HTTPBadRequest(text='{"error": "unknown TV"}', content_type="application/json")
    return tv


async def press_key(request):
    body = await body_json(request)
    tv = find_tv(request, body)
    key = body.get("key")
    action = body.get("action")
    if key not in KEYS or (action is not None and action not in ACTIONS):
        return web.json_response({"error": "unknown key or action"}, status=400)
    try:
        await tv.press(key, action)
    except NotConnected as err:
        return web.json_response({"error": tv.name + ": not connected (" + str(err) + ")"}, status=503)
    except Exception as err:  # the TV refused or the connection broke mid-press
        log.warning("%s: %s failed: %s", tv.name, key, err)
        return web.json_response({"error": tv.name + ": " + (str(err) or err.__class__.__name__)}, status=502)
    return web.Response(status=204)


async def reconnect(request):
    tv = find_tv(request, await body_json(request))
    try:
        await tv.reconnect()
    except NotConnected as err:
        return web.json_response({"error": tv.name + ": " + str(err)}, status=503)
    return web.json_response(tv.status())


async def on_startup(app):
    app[TVS] = TVs()
    await app[TVS].start()
    app[BACKGROUND] = [asyncio.ensure_future(auth.refresh_home_ip_forever()),
                         asyncio.ensure_future(auth.prune_forever())]


async def on_cleanup(app):
    for task in app[BACKGROUND]:
        task.cancel()
    await app[TVS].close()


PUBLIC_ROUTES = {("GET", "/"), ("HEAD", "/"), ("GET", "/login.js"), ("POST", "/login"),
                 ("GET", "/inputs.html"),
                 ("GET", "/favicon.png"), ("GET", "/favicon.ico")}


def make_app():
    app = web.Application(middlewares=[no_store, auth.require_session_and_csrf(PUBLIC_ROUTES)],
                          client_max_size=16 * 1024)
    app.add_routes([
        web.get("/", index),
        web.get("/login.js", login_js),
        web.get("/inputs.html", inputs_page),
        web.post("/login", auth.login),
        web.get("/favicon.png", favicon),
        web.get("/favicon.ico", favicon),
        web.get("/tvs", list_tvs),
        web.post("/key", press_key),
        web.post("/reconnect", reconnect),
    ])
    app.on_startup.append(on_startup)
    app.on_cleanup.append(on_cleanup)
    return app


if __name__ == "__main__":
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(name)s %(message)s", datefmt="%H:%M:%S")
    logging.getLogger("aiohttp.access").setLevel(logging.WARNING)
    print("serving http://%s:%d (behind Caddy at https://%s)" % (HOST, PORT, auth.PUBLIC_HOST), flush=True)
    if auth.LAN_HTTP:
        print("LAN_HTTP=1: plain-http test mode (cookies without Secure). Not for use behind Caddy.", flush=True)
    web.run_app(make_app(), host=HOST, port=PORT, print=None)
