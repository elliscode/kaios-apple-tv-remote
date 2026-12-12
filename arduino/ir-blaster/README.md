# IR blaster firmware (Arduino Uno R4 WiFi)

Sends Samsung TV IR codes when asked over HTTP. It has its own web page (a copy of the TV's remote) and an API that the Apple TV remote server uses for the Living Room's volume.

Hardware: a Grove IR emitter on **D3**. A Grove IR receiver on **D2** comes later, for learning codes.

## Flashing

1. The board's Wi-Fi firmware must be recent: logins use the Wi-Fi chip's hardware random numbers, which 0.2.1 (the factory version on this board) doesn't have. Update it with the Arduino IDE's **Tools → Firmware Updater**. 0.6.1 works. Unplug and replug the board afterwards. The boot log prints the version and warns if random numbers are missing.
2. Copy `secrets.example.h` to `secrets.h` (git-ignored) and fill in the Wi-Fi name and password. The R4 only does 2.4 GHz Wi-Fi.
3. Build and upload, from the Arduino IDE or the CLI inside it (it needs the IRremote library, 4.x):
   ```sh
   CLI="/Applications/Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli"
   "$CLI" lib install IRremote
   "$CLI" compile --fqbn arduino:renesas_uno:unor4wifi arduino/ir-blaster
   "$CLI" upload  --fqbn arduino:renesas_uno:unor4wifi -p /dev/cu.usbmodem* arduino/ir-blaster
   ```
4. While it joins Wi-Fi, the matrix shows a dot in the middle. Once it has joined, it shows its IP address two characters at a time. The serial monitor (115200) also prints it.
5. On the router, give it a DHCP reservation so the address never changes. It asks for the hostname `ir-blaster`.

`arduino/ir-test` is the first serial-only test sketch (`+`, `-`, `m` from the serial monitor). It has no Wi-Fi.

## Logging in

Open `http://<blaster IP>/`. The page asks the blaster for a code, and the matrix shows **8 digits, two at a time**. The bar along the bottom row shows which pair is showing (left quarter = digits 1–2, … right quarter = 7–8). Type the code in and you stay logged in.

- One guess per code. A wrong guess clears it, and you ask for a new one.
- The code is good for 5 minutes, and only from the device that asked for it.
- At most 10 codes per 10 minutes.
- Sessions are stored in flash: up to 16 at once, and the oldest is dropped when a 17th logs in. They survive reboots and don't expire.
- To log everyone out, send `R` over USB serial.

It's plain HTTP on the LAN, so anyone who can sniff the home Wi-Fi traffic could copy a session. That risk was accepted for a box that changes the TV volume.

## API

Authenticate with the `irb_session` cookie (the page) or `Authorization: Bearer <token>` (scripts). A request that uses the cookie for a POST must also send the `X-Blaster: 1` header. That is the CSRF guard: another website can't add the header, because the blaster answers no CORS. Login requests need `X-Blaster: 1` too.

| Request | Auth | Answer |
|---|---|---|
| `GET /` | none | the web page |
| `GET /api/health` | none | `{"name":"ir-blaster","ok":true}` |
| `POST /api/login/start` | none | shows a new code on the matrix |
| `POST /api/login` `{"code":"12345678"}` | none | sets the cookie. Add `"token":true` to also get `{"token": "..."}` in the body |
| `POST /api/logout` | yes | ends this session |
| `GET /api/buttons` | yes | `{"buttons":[{"id","label","keys"}]}` |
| `POST /api/press/<id>` | yes | 204, after sending the IR code |

Errors are `{"error": "..."}` with 400 / 401 / 403 / 404 / 405 / 429 / 500.

## Buttons

`BUTTONS` in `ir-blaster.ino` lists every button and its code: all 44 keys of the Samsung BN59-01315A remote (Samsung32, address `0x07`), learned from the remote itself. The raw recording is `codes/Samsung_BN59-01315A.json`. `/api/buttons` is built from that list.

The page (`page.h`) draws the remote in HTML and CSS, laid out like the real one. Each key names its button with `data-id`, so a new button needs both an entry in `BUTTONS` and a place on the page; a key whose id the API doesn't list is greyed out. Volume, channel, the arrow keys, rewind and fast-forward repeat while held. The other keys send once per tap.

Keyboard keys on the page: arrows and Enter for the d-pad and Select, `+`/`-` volume, `m` mute, PageUp/PageDown channel, digits, `p` power, `s` source, `h` home, `g` guide, `i` info, `r`/Esc return, `x` exit, space pause, `,`/`.` rewind and fast-forward. (The arrow keys used to change the volume. They now move the TV's cursor.)

The Apple TV remote server uses `vol_up`, `vol_down` and `mute`, so keep those ids.

## Hooking it to the Apple TV remote server

On the Mac mini:
```sh
.venv/bin/python scripts/pair_ir.py http://<blaster IP> "Living Room"
launchctl kickstart -k gui/$(id -u)/com.elliscode.appletv-remote.server
```
That TV's volume and mute keys then go to the blaster (see `server/ir.py`). Its other keys still go to the Apple TV.
