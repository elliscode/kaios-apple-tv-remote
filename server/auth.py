"""Login gate for public access (https://appletv.elliscode.com via Caddy).

A Python port of ../android-on-kaios/server/auth.js, with the same rules:

- Opening the site without a session shows the login page. For requests from the home network, a
  fresh 8-digit code is generated per page load and printed in the server log.
- Codes can only be used (and are only generated) from home: private LAN addresses, or the home's
  own public IP (whatever PUBLIC_HOST resolves to, since its A record points home).
- At most LOGIN_MAX_ATTEMPTS code submissions per LOGIN_WINDOW_MS (default 2 per hour), total.
- Success sets a 128-char session cookie and issues a 128-char CSRF token, both valid for
  4 months. API requests must carry both.

Revoke all sessions: .venv/bin/python server/auth.py --revoke-all   (then restart the server)
"""
import asyncio
import calendar
import datetime
import hashlib
import hmac
import json
import os
import re
import secrets
import socket
import sys
import time
from pathlib import Path

from aiohttp import web

HERE = Path(__file__).resolve().parent
PUBLIC_HOST = os.environ.get("PUBLIC_HOST", "appletv.elliscode.com")
SESSIONS_FILE = HERE / os.environ.get("SESSIONS_FILE", "sessions.json")
TOKEN_LENGTH = 128
SESSION_MONTHS = 4
CODE_TTL_S = 5 * 60
LOGIN_MAX_ATTEMPTS = int(os.environ.get("LOGIN_MAX_ATTEMPTS") or 2)
LOGIN_WINDOW_S = int(os.environ.get("LOGIN_WINDOW_MS") or 60 * 60 * 1000) / 1000
HOME_IP_REFRESH_S = 5 * 60
MAX_PENDING_ATTEMPTS = 100

SESSION_COOKIE = "atv_session"
ATTEMPT_COOKIE = "atv_attempt"
ALPHABET = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"


def log(msg):
    print(msg, flush=True)


def random_token(length):
    # secrets.choice is uniform over the alphabet (no modulo bias).
    return "".join(secrets.choice(ALPHABET) for _ in range(length))


def new_code():
    return str(secrets.randbelow(100000000)).zfill(8)


def sha256(s):
    return hashlib.sha256(s.encode()).hexdigest()


def safe_equal(a, b):
    return hmac.compare_digest(hashlib.sha256(str(a).encode()).digest(),
                               hashlib.sha256(str(b).encode()).digest())


def now_ms():
    return int(time.time() * 1000)


# --- Home network check ----------------------------------------------------------------------

home_ip = None


async def refresh_home_ip_forever():
    global home_ip
    loop = asyncio.get_running_loop()
    while True:
        try:
            infos = await loop.getaddrinfo(PUBLIC_HOST, None, family=socket.AF_INET)
            ip = infos[0][4][0]
            if ip != home_ip:
                log("[login] home public IP (" + PUBLIC_HOST + "): " + ip)
            home_ip = ip
        except OSError:
            pass  # not resolvable (yet): only LAN addresses count as home
        await asyncio.sleep(HOME_IP_REFRESH_S)


def normalize_ip(ip):
    return re.sub(r"^::ffff:", "", str(ip or ""))


def is_home(raw_ip):
    ip = normalize_ip(raw_ip)
    if home_ip and ip == home_ip:
        return True
    m = re.match(r"^(\d+)\.(\d+)\.\d+\.\d+$", ip)
    if m:
        a, b = int(m.group(1)), int(m.group(2))
        return a == 10 or a == 127 or (a == 172 and 16 <= b <= 31) or (a == 192 and b == 168)
    v6 = ip.lower()
    return v6 == "::1" or re.match(r"^f[cd]", v6) is not None or re.match(r"^fe[89ab]", v6) is not None


def client_ip(request):
    """The browser's IP. Only Caddy on this Mac (127.0.0.1) is trusted to say it, in
    X-Forwarded-For; like Express's `trust proxy: loopback`, take the rightmost entry."""
    peer = normalize_ip(request.remote)
    if peer in ("127.0.0.1", "::1"):
        xff = request.headers.get("X-Forwarded-For", "")
        parts = [p.strip() for p in xff.split(",") if p.strip()]
        if parts:
            return normalize_ip(parts[-1])
    return peer


# --- Cookies ---------------------------------------------------------------------------------

# LAN_HTTP=1: testing over plain http://<LAN IP>:8082 without Caddy. Browsers drop Secure cookies
# on http (except localhost), so the login would never stick. Never set this behind Caddy.
LAN_HTTP = os.environ.get("LAN_HTTP") == "1"


def set_cookie(response, name, value, max_age, samesite="Strict"):
    response.set_cookie(name, value, path="/", max_age=int(max_age), secure=not LAN_HTTP,
                        httponly=True, samesite=samesite)


def set_session_cookie(response, token, s):
    """The session cookie, good until the session expires.

    Lax, not Strict: phones unload background tabs and reload them on return, and some browsers
    (Safari especially) treat that reload as cross-site and leave Strict cookies off, so the tab
    showed the login page until it was closed and reopened. Lax is still safe here: every API
    call also needs the X-CSRF-Token header, which another site can't read from our page."""
    set_cookie(response, SESSION_COOKIE, token, (s["expiresAt"] - now_ms()) // 1000, samesite="Lax")


def refresh_session_cookie(request, response, s):
    """Re-send the request's (valid) session cookie with the current attributes, so cookies set
    before a change (e.g. the old SameSite=Strict ones) are upgraded without logging in again."""
    set_session_cookie(response, request.cookies[SESSION_COOKIE], s)


# --- Login attempts (one per login page load) --------------------------------------------------

attempts = {}      # attempt id -> {code, ip, created_at}
submissions = []   # times of code submissions, for the rate limit


def start_attempt(request, response):
    """Called when the login page is served. True if a code was issued (home), False if not."""
    ip = client_ip(request)
    previous = request.cookies.get(ATTEMPT_COOKIE)
    if previous:
        attempts.pop(previous, None)  # each reload replaces the previous code
    if not is_home(ip):
        log("[login] refused code request from " + ip + " (not home)")
        return False
    if len(attempts) >= MAX_PENDING_ATTEMPTS:
        attempts.pop(next(iter(attempts)))
    attempt_id = random_token(32)
    code = new_code()
    attempts[attempt_id] = {"code": code, "ip": ip, "created_at": time.time()}
    set_cookie(response, ATTEMPT_COOKIE, attempt_id, CODE_TTL_S)
    log("[login] code " + code + " for " + ip + " (home)")
    return True


def add_months(dt, months):
    month = dt.month - 1 + months
    year = dt.year + month // 12
    month = month % 12 + 1
    day = min(dt.day, calendar.monthrange(year, month)[1])
    return dt.replace(year=year, month=month, day=day)


async def login(request):
    """POST /login {code}"""
    global submissions
    ip = client_ip(request)
    if not is_home(ip):
        log("[login] refused attempt from " + ip + " (not home)")
        return web.json_response({"error": "Login is only available from the home network"}, status=403)
    attempt_id = request.cookies.get(ATTEMPT_COOKIE)
    attempt = attempts.get(attempt_id) if attempt_id else None
    if not attempt or time.time() - attempt["created_at"] > CODE_TTL_S:
        if attempt_id:
            attempts.pop(attempt_id, None)
        return web.json_response({"error": "Code expired. Reload for a new one"}, status=400)
    now = time.time()
    submissions = [t for t in submissions if now - t < LOGIN_WINDOW_S]
    if len(submissions) >= LOGIN_MAX_ATTEMPTS:
        minutes = int(-(-(submissions[0] + LOGIN_WINDOW_S - now) // 60))
        log("[login] rate limited attempt from " + ip)
        return web.json_response({"error": "Too many attempts. Try again in %d min" % minutes}, status=429)
    submissions.append(now)
    attempts.pop(attempt_id, None)  # one guess per code
    try:
        body = await request.json()
    except (ValueError, UnicodeDecodeError):
        body = None
    code = body.get("code") if isinstance(body, dict) and isinstance(body.get("code"), str) else ""
    if not safe_equal(code, attempt["code"]):
        log("[login] wrong code from " + ip)
        return web.json_response({"error": "Wrong code. Reload for a new one"}, status=401)
    token = random_token(TOKEN_LENGTH)
    created = datetime.datetime.now(datetime.timezone.utc)
    expires = add_months(created, SESSION_MONTHS)
    expires_ms = int(expires.timestamp() * 1000)
    sessions[sha256(token)] = {"csrf": random_token(TOKEN_LENGTH), "createdAt": now_ms(),
                               "expiresAt": expires_ms, "ip": ip}
    save_sessions()
    response = web.json_response({"ok": True})
    set_session_cookie(response, token, sessions[sha256(token)])
    set_cookie(response, ATTEMPT_COOKIE, "", 0)
    log("[login] session created for " + ip + ", expires " + expires.isoformat())
    return response


# --- Sessions --------------------------------------------------------------------------------

def pruned(all_sessions):
    now = now_ms()
    return {k: s for k, s in all_sessions.items()
            if isinstance(s, dict) and s.get("expiresAt", 0) > now}


def load_sessions():
    try:
        return pruned(json.loads(SESSIONS_FILE.read_text()))
    except (OSError, ValueError):
        return {}


def save_sessions():
    tmp = SESSIONS_FILE.with_name(SESSIONS_FILE.name + ".tmp")
    fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w") as f:
        json.dump(sessions, f)
    os.replace(tmp, SESSIONS_FILE)


sessions = load_sessions()  # sha256(session token) -> {csrf, createdAt, expiresAt, ip}


async def prune_forever():
    global sessions
    while True:
        await asyncio.sleep(60 * 60)
        before = len(sessions)
        sessions = pruned(sessions)
        if len(sessions) != before:
            save_sessions()


def session(request):
    """The session for this request's cookie, or None."""
    token = request.cookies.get(SESSION_COOKIE)
    if not token or len(token) != TOKEN_LENGTH:
        return None
    s = sessions.get(sha256(token))
    return s if s and s["expiresAt"] > now_ms() else None


def require_session_and_csrf(public_routes):
    """Middleware: (method, path) pairs in public_routes pass through. Everything else needs the
    session cookie plus a matching X-CSRF-Token header."""
    @web.middleware
    async def middleware(request, handler):
        if (request.method, request.path) in public_routes:
            return await handler(request)
        s = session(request)
        if s and safe_equal(request.headers.get("X-CSRF-Token", ""), s["csrf"]):
            return await handler(request)
        log("[auth] rejected " + request.method + " " + request.path + " from " + client_ip(request) +
            (" (bad CSRF token)" if s else " (no valid session)"))
        return web.json_response({"error": "login required"}, status=401)
    return middleware


if __name__ == "__main__" and "--revoke-all" in sys.argv:
    sessions = {}
    save_sessions()
    print("All sessions revoked. Restart the server for it to take effect.")
