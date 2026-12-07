"""Log this Mac in to the IR blaster and attach it to a TV in tvs.json.

    .venv/bin/python scripts/pair_ir.py http://192.168.0.50 "Living Room"

The blaster shows an 8-digit code on its LED matrix (two digits at a time); type it here. The
blaster's token is saved in that TV's "ir" entry in tvs.json (git-ignored). Restart the server
afterwards. To detach the blaster, delete the "ir" block from tvs.json.
"""
import json
import sys
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

from server.tvs import TVS_FILE, load_entries, save_entries  # noqa: E402


def call(method, url, body=None, token=None):
    headers = {"X-Blaster": "1", "Content-Type": "application/json"}
    if token:
        headers["Authorization"] = "Bearer " + token
    # Compact JSON: the firmware looks for the exact text "token":true (no space).
    data = json.dumps(body, separators=(",", ":")).encode() if body is not None else b"" if method == "POST" else None
    req = urllib.request.Request(url, data=data, method=method, headers=headers)
    try:
        with urllib.request.urlopen(req, timeout=10) as r:
            text = r.read().decode()
            return r.status, json.loads(text) if text else {}
    except urllib.error.HTTPError as err:
        try:
            return err.code, json.loads(err.read().decode())
        except ValueError:
            return err.code, {}


def main(args):
    if len(args) != 2:
        print(__doc__)
        return 2
    url, tv_name = args[0].rstrip("/"), args[1]
    if not url.startswith("http"):
        url = "http://" + url
    entries = load_entries()
    entry = next((e for e in entries if tv_name.lower() in (e.get("name", "").lower(), e["id"].lower())), None)
    if not entry:
        print("No TV named %r in %s. TVs: %s" % (tv_name, TVS_FILE, ", ".join(e.get("name", e["id"]) for e in entries)))
        return 1

    status, data = call("GET", url + "/api/health")
    if status != 200 or data.get("name") != "ir-blaster":
        print("No IR blaster answering at " + url)
        return 1
    status, data = call("POST", url + "/api/login/start")
    if status != 200:
        print("Couldn't get a code: " + str(data.get("error") or status))
        return 1
    code = input("Code on the blaster's LED matrix (8 digits): ").replace(" ", "").strip()
    status, data = call("POST", url + "/api/login", {"code": code, "token": True})
    if status != 200 or not data.get("token"):
        print("Login failed: " + str(data.get("error") or status))
        return 1
    token = data["token"]
    status, data = call("GET", url + "/api/buttons", token=token)
    if status != 200:
        print("Logged in, but the token didn't work: " + str(data.get("error") or status))
        return 1
    print("Logged in. Buttons: " + ", ".join(b["id"] for b in data["buttons"]))

    entry["ir"] = {"url": url, "token": token}
    save_entries(entries)
    print("Saved to %s for %s. Restart the server:" % (TVS_FILE.name, entry.get("name")))
    print("  launchctl kickstart -k gui/$(id -u)/com.elliscode.appletv-remote.server")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
