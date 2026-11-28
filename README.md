# Apple TV remote (appletv.elliscode.com)

Control the Apple TVs from a KaiOS flip phone, a laptop or a tablet. A Python server on the Mac mini talks to the TVs over the home network with pyatv. The page works in any browser, behind the same login as android.elliscode.com.

```
browser --HTTPS--> Caddy :443 (appletv.elliscode.com) --> server/app.py 127.0.0.1:8082 --LAN--> Apple TVs
```

Why it's a server and not a KaiOS app: see `docs/FEASIBILITY.md`.

## Using it

The top bar has one button per TV. A green dot means connected, red means not. Tap a TV to pick it, or press **9** on the phone to cycle through them. Each browser remembers its TV.

The page is a picture of the silver Siri Remote, with the same buttons in the same places. How you use it depends on the device:
- **KaiOS phone:** use the keypad. Each button on the picture shows its T9 key.
  - The browser keeps 0, 1, 2, 3, 5 and # for itself (zoom, back, menu …) unless a text box has focus.
  - So the page has a box under the TV bar that gets focus when the page loads. While it's green ("Remote active"), every key goes to the TV.
  - It's a number box because in a text or tel box, * opens the symbol picker and # switches the input mode.
  - If you move off it, it turns yellow ("Click here to control the remote"). Click it again with the cursor.
- **Laptop:** use the keyboard. The picture shows the laptop keys instead, and you can also click.
- **Touch screen (phone, tablet):** tap the buttons. No hints are shown. Plugging a keyboard into a tablet makes the laptop hints appear.

| Remote button | T9 phone | Laptop |
|---|---|---|
| Clickpad up / left / right / down | 2 / 4 / 6 / 8, or the D-pad | arrows |
| Clickpad centre (Select) | 5, or the D-pad centre | Enter |
| Back (‹) | 1 | Esc, Backspace |
| TV (Home) | 3 | H |
| Play / Pause | 7 | Space |
| Mute | 0 | M |
| Volume + (VOL+) | side volume-up key | + |
| Volume − (VOL-) | side volume-down key | − |
| Next TV (top bar) | 9 | T |
| Power | Call (green key) | click only |

Any key works on any device. The T9 digits work on a laptop too. On the phone, the page blocks the side volume keys so they change the TV's volume instead of the phone's. If the phone's volume still changes, KaiOS isn't letting the page block those keys. Holding an arrow or volume key repeats it.

## Setup (on the Mac mini)

You need uv and the Caddy from `../android-on-kaios`. The Mac must be on the same network as the TVs.

1. **Install:**
   ```sh
   scripts/setup.sh   # uv creates .venv on Python 3.14 (.python-version) with pyatv 0.18.0
   ```
   pyatv 0.18 officially supports Python 3.9–3.14. Its `atvremote` tool crashes on 3.14, but nothing here uses it.
2. **Pair each TV, once.** Run this with the TV on, and again for the second TV:
   ```sh
   .venv/bin/python scripts/pair.py               # scans and lists the TVs
   .venv/bin/python scripts/pair.py 192.168.0.40  # or give the TV's IP if the scan misses it
   ```
   - It pairs **Companion** and then **AirPlay**. For each, the TV shows a PIN to type in the terminal.
   - Then it asks for the name to show on the page.
   - Credentials go to `~/.pyatv.conf`, and the TV list goes to `tvs.json`.
   - If the TV asks for permission instead of showing a PIN, check Settings → AirPlay and HomeKit → Allow Access ("Anyone on the same network" works).
3. **Try it without the web page:**
   ```sh
   .venv/bin/python -m server.tvs list
   .venv/bin/python -m server.tvs press Basement select
   ```
4. **Run the server**, either by hand with `.venv/bin/python server/app.py`, or at every login with:
   ```sh
   scripts/install-autostart.sh
   ```
   The autostart version logs to `logs/server.log` and restarts the server if it crashes.
5. **Make it public:**
   - The `appletv.elliscode.com` block is in `../android-on-kaios/Caddyfile`, because only one Caddy can own port 443.
   - Add a DNS `A` record for `appletv.elliscode.com` pointing at the home IP. Port 443 is already forwarded to the Mac mini.
   - Reload Caddy: `launchctl kickstart -k gui/$(id -u)/com.elliscode.android-on-kaios.caddy`, or restart `caddy run`.

After a TV is added or renamed (`tvs.json`), restart the server: `launchctl kickstart -k gui/$(id -u)/com.elliscode.appletv-remote.server`.

**Pairing on a different Mac:** if you pair on the MacBook for testing, the credentials stay in that Mac's `~/.pyatv.conf`. Either pair again on the Mac mini (simplest), or copy `~/.pyatv.conf` and `tvs.json` across.

## Testing on the LAN (no Caddy, no DNS)

Run it on any Mac on the home network and open `http://<that Mac's IP>:8082` from the phone or laptop:

```sh
ipconfig getifaddr en0                                    # this Mac's LAN IP
HOST=0.0.0.0 LAN_HTTP=1 .venv/bin/python server/app.py
```

`LAN_HTTP=1` drops the `Secure` flag from the login cookies. Browsers only keep Secure cookies over HTTPS (or on `localhost`), so without it you'd land back on the login page every time. Only use it for plain-http testing, never behind Caddy. If macOS asks whether Python may accept incoming connections, allow it.

In this mode the server also serves `/inputs.html`. It's an unstyled page with every kind of input field, which logs each key event, for checking which keys the KaiOS browser lets a page use.

## Login

This is the same scheme as android.elliscode.com (`server/auth.py` is a port of `android-on-kaios/server/auth.js`):

- **Codes:**
  - Opening the site without a session prints an 8-digit code in the server log, like `[login] code 12345678 for 192.168.0.57 (home)`. View it with `tail -f logs/server.log`.
  - Reloading the page replaces the code.
  - A code is good for 5 minutes and one guess.
- **Home network only:** codes are only issued to, and only accepted from, private LAN addresses or the home's own public IP (whatever `appletv.elliscode.com` resolves to).
- **Rate limit:** at most 2 code attempts per rolling hour.
- **After login:** the browser gets a 128-character session cookie and a CSRF token. They last 4 months and work from anywhere.
- **Log everyone out:** `.venv/bin/python server/auth.py --revoke-all`, then restart the server.

## API

Everything except `/`, `/login.js`, `POST /login` and the favicon needs the session cookie plus an `X-CSRF-Token` header. Without them the server returns 401.

| Endpoint | Description |
|---|---|
| `GET /tvs` | `[{id, name, connected, error}]` |
| `POST /key {tv, key, action?}` | `key` is one of `up down left right select menu home play_pause volume_up volume_down mute power`. `mute` and `power` toggle. `action` is `tap`, `double` or `hold` (arrows, select, menu, home only). Responses: `204` sent, `400` unknown TV or key, `503` TV not connected, `502` TV refused. |
| `POST /reconnect {tv}` | Drops and re-opens that TV's connection |

## How it behaves

- The server keeps one connection open to each TV.
- When a connection drops (TV unplugged, network blip), it retries after 1 s, 2 s, 4 s … up to every 30 s.
- A key press to a disconnected TV retries straight away.
- Presses to one TV go out in order.
- If a TV's IP address changes, it's found again by mDNS and `tvs.json` is updated.
- Pairing survives server restarts, reboots and TV restarts. You only pair again if you remove the remote on the TV (Settings → Remotes and Devices).

## Known limitations

- **Volume** only works when the Apple TV controls the TV's volume over **HDMI-CEC**. Turn that on at Settings → Remotes and Devices → Volume Control, and turn on CEC on the TV too.
  - With IR, it can't work: the IR signal comes from the physical Siri Remote, and the Apple TV box can't send it.
- **Mute:**
  - tvOS has no mute command, so Mute sets the volume to 0 and pressing it again restores the old level.
  - That only works where pyatv can read the volume (AirPlay audio). With the TV's volume over HDMI-CEC, it may show an error instead.
- **On the KaiOS phone:** inside the key box, the D-pad may move the text cursor or leave the box instead of reaching the page. If it does, use 2/4/6/8 and 5.
- **Not yet:** keyboard text entry, app launching and now-playing info. pyatv supports all of these, so they can be added later (Phase 5).
