# Handoff: IR blaster for the Living Room Samsung TV

Status (2026-11-28): **parts ordered, nothing built yet.** This file records what we found and what we decided, so the work can start as soon as the parts arrive.

## The problem

Volume buttons on the web remote do nothing for the **Living Room** (upstairs) TV. Everything else works there, and the Basement TV's volume works.

| | Basement | Living Room |
|---|---|---|
| Apple TV | AppleTV14,1, tvOS 27.2.1 | AppleTV18,1, tvOS 27.2.1, `192.168.0.232` |
| pyatv `VolumeUp` / `VolumeDown` | Available | **Unavailable** |
| TV | (works with CEC volume) | Samsung **UN55RU7100FXZA** (2019, Tizen) |

## What we tested

1. **Feature check:** pyatv reports `VolumeUp`, `VolumeDown`, `Volume` and `SetVolume` all Unavailable on the Living Room Apple TV.
   - pyatv's Companion protocol always claims volume is Available, so the Unavailable comes from MRP: tvOS itself says it has no volume control.
2. **Direct presses:** volume up and down were sent through **MRP** and through **Companion** (HID button 8/9), each on its own connection. All four arrived ("sent", no error), and **none changed the volume.**
   - pyatv's facade sends `volume_up` through MRP first. A specific protocol can be reached with `atv.remote_control.get(Protocol.Companion)`.
   - Gotcha: running a second pyatv client while the Mac mini server is connected can get the test's connection dropped (`InvalidStateError: STOPPED` / `remote_control is blocked`). Use a fresh connection per press.
3. **Apple TV settings:**
   - Control TVs and Receivers is On, and Volume Control is Auto.
   - Auto shows **"Auto (IR)"**: the physical Siri Remote does volume over IR.
   - Choosing the HDMI option and pressing volume ("check your television's CEC support") did nothing.
4. **Samsung settings:**
   - Anynet+ (HDMI-CEC) is On. **CEC power works** (the web remote's Power button turns the TV on and off).
   - A cold power cycle (both unplugged) changed nothing.

**Conclusion:** the Samsung accepts CEC power and input switching from the Apple TV, but **not CEC volume.** This is normal for TVs: Apple and many forum reports say CEC volume from a player is generally only accepted by soundbars and AV receivers. Nothing in software or settings fixes it.

The diagnostic scripts lived in a session scratchpad and are gone; they're easy to recreate from the notes above.

## Options considered

| Option | Verdict |
|---|---|
| Soundbar on HDMI ARC/eARC with CEC | Works (the Apple TV then sends CEC volume to the soundbar), but costs more and changes the audio setup |
| HomePods as the Apple TV's default audio output | Works, with real volume levels, but costs the most |
| Broadlink RM4 mini (Wi-Fi IR blaster) | Works, but closed firmware that calls a vendor cloud unless blocked at the router |
| USB IR transmitter on the Mac mini | Only if the Mac mini is in view of the TV, which it isn't |
| ADB / a hidden TV setting | No: Samsung runs Tizen (no ADB), its USB ports are host-only, and there's no "accept CEC volume" setting |
| **Arduino Uno R4 WiFi as the IR blaster** | **Chosen.** Already owned; firmware we write; no cloud; it sits by the TV on USB power and the server talks to it over the LAN |

The Samsung TV is kept **off the network on purpose** (no Samsung cloud). The blaster must not need the TV on the network, and nothing should talk to a vendor cloud.

## Hardware (ordered from Seeed)

- **Arduino Uno R4 WiFi** (the user already has it). Renesas RA4M1 plus an ESP32-S3 for Wi-Fi, and an onboard 12×8 LED matrix.
- **Grove Base Shield v2** (SKU 103030000): plugs onto the Uno. **Set its power switch to 5V.**
- **Grove Infrared Emitter** (SKU 101020026): goes in **D3**. A 940 nm LED, listed range up to about 10 m.
- **Grove IR Receiver** (SKU 101020016): goes in **D2**. Used for learning codes and for checking the emitter sends.

Placement: on the console near the Apple TV, aimed at the TV's IR sensor. On the RU7100 the sensor is most likely at the bottom centre, by the TV's power button. Power comes from any USB supply.

## The Samsung TV and its remote

- TV: **UN55RU7100FXZA**. Remote: **BN59-01315A** (the model number printed on its front; `BN63-09299A` is a case or battery-cover part).
- It's a standard IR remote using the **Samsung32** protocol (address `0x07`, 32-bit codes beginning `E0E0`).

### Known codes

| Button | Code | Confidence |
|---|---|---|
| Vol + | `E0E0E01F` | Standard, reliable |
| Vol − | `E0E0D02F` | Standard, reliable |
| Mute | `E0E0F00F` | Standard, reliable |
| Power (toggle) | `E0E040BF` | Standard, reliable |
| Source | `E0E0807F` | Standard, reliable |
| Power On (separate code) | `E0E09966` | From memory, **unverified** |
| Power Off (separate code) | `E0E019E6` | From memory, **unverified** |
| HDMI 1 | `E0E09768` | From memory, **unverified** |
| HDMI 2 | `E0E07D82` | From memory, **unverified** |

Record **every** button with the IR receiver before relying on this table. Test the unverified codes against the TV directly: they aren't on the remote, and not every Samsung model accepts them.
- If Power On / Power Off work, the page can have dependable on and off buttons.
- If HDMI 1 / HDMI 2 work, it can have a direct "Apple TV input" button.

IR is one-way, so the server can never know whether the TV is on or which input it's on.

### BN59-01315A layout

As read off the remote, top to bottom. Rows have 3 columns, except the last three, which have 4.

```
power     (blank)   source
1         2         3
4         5         6
7         8         9
-         0         pre-ch
vol+      mute      ch+
vol-      ch-list   ch-
netflix   home      primevideo
hulu      up        guide
left      select    right
return    down      exit
red-a   green-b   yellow-c   blue-d
settings  info  cc/vd  stop
rewind  play  pause  ff
```

## Plan

### 1. Firmware (`arduino/ir-blaster/`)

- Joins the home Wi-Fi. The SSID and password go in `arduino/ir-blaster/secrets.h`, which is **git-ignored**, with a committed `secrets.example.h`.
- A tiny HTTP server, for example `POST /send` with a body naming a button, or a raw code (protocol, address, command, repeats).
  - It accepts requests **only from the Mac mini's IP**, plus a shared token from `secrets.h`.
  - It answers 204 when sent and 4xx otherwise.
- A learn mode: the receiver on D2 decodes button presses and reports protocol, address and command over Serial, and over HTTP for the server's learning script.
- Shows Wi-Fi and status on the LED matrix, and flashes on each send.
- **IR library caveat:** reports on the Arduino-IRremote library (send pin D3) are mixed on the Uno R4. Receiving works, but some people had trouble sending.
  - If sending fails, generate the Samsung32 signal ourselves: a 38 kHz carrier, a 4.5 ms mark plus a 4.5 ms space header, then 32 bits as 560 µs marks with 560/1690 µs spaces.
  - Check with the Grove receiver, or a phone camera, which usually shows the IR LED flashing.
- Give the board a DHCP reservation on the router so its IP never changes.

### 2. Server

- Add an optional IR blaster to a TV's entry in `tvs.json`, for example `"ir": {"url": "http://192.168.0.x", "token": "..."}`. Only the Living Room gets one.
- Store the learned codes in a git-ignored `ir.json` (or with the TV entry), keyed by button name.
- For a TV with a blaster:
  - `volume_up`, `volume_down` and `mute` go to the blaster.
  - **Mute becomes the Samsung's real mute.** The current set-volume-to-0 trick is only for Apple TV volume.
  - Everything else still goes to the Apple TV via pyatv.
- Add a new endpoint for the Samsung remote page, for example `POST /ir {tv, button}`, with the same auth, CSRF and error codes as `/key`.
- `/tvs` reports whether a TV has a blaster, and whether the blaster is reachable.
- Add a learning script, `scripts/learn_ir.py`, that walks through the remote layout above and records each button via the board's learn mode.

### 3. Samsung remote page (Living Room only)

- For the Living Room, a toggle between the **Apple TV remote** (today's picture) and a **Samsung remote** picture drawn from the layout above.
- **Touch screens:** tap the buttons. No change from today.
- **Laptop:** click the buttons with the mouse, plus the same keyboard keys as the Apple TV remote.
- **KaiOS phone:** the same keys as the Apple TV remote, mapped to the matching Samsung buttons:
  - 2/4/6/8 for the arrow pad, 5 for select, 1 for return, 3 for home, 0 for mute.
  - The side keys are VOL+ and VOL-, Call is power, and 9 is the next TV.
  - 7's mapping is to be decided: the Samsung remote has separate play and pause.
- **Virtual cursor** for the other buttons (digits, colours, Netflix …): on the Samsung page, **the phone's D-pad moves a highlight between buttons, and the D-pad centre presses the highlighted one.** It doesn't send arrow presses.
  - Base it on foursure's KaiOS navigation (`frontend/js/puzzle.js`: `selectables()`, `focused()`, `setFocus()`, `moveFocus()`). Buttons carry `nav-selectable="true"`, and the current one gets `nav-selected="true"`.
  - `moveFocus` groups buttons into rows by on-screen Y. Left and right move within a row. Up and down go to the same column in the next row, clamped to that row's length, wrapping at the edges. That suits the remote grid as is.
  - **Differences from foursure:**
    - Don't call `el.focus()`. Real focus has to stay in the `#keys` number box, or the KaiOS browser takes back 0, 1, 2, 3, 5 and #. The highlight is purely visual.
    - The buttons are SVG, so draw the highlight as a stroke or extra ring on the shape, not CSS `outline` or `box-shadow`. foursure also found `outline` doesn't render on real KaiOS hardware, so test the highlight on the phone.
  - The laptop should probably get the same cursor on the arrow keys, for consistency. Confirm with the user.
- Open questions for the page:
  - Which key switches between the Apple TV and Samsung remotes on KaiOS? The cursor can reach an on-screen toggle, but a key would be quicker.
  - Do the D-pad keys reliably reach the page while the number box is focused? The README notes they might move the text caret. Test on the Nokia before building on it.

## Order of work when the parts arrive

1. Assemble the shield, emitter and receiver. Flash a minimal sketch that sends Vol+ from a hardcoded code every few seconds, and confirm the TV reacts. This settles the IRremote-on-R4 question early.
2. Learn mode: record all 44 buttons on the BN59-01315A, and test the unverified codes (separate power on/off, HDMI 1 and HDMI 2).
3. Wi-Fi and the HTTP endpoint with the Mac mini allowlist and token. Add a DHCP reservation.
4. Server: send Living Room volume and mute to the blaster. This is the original bug, so ship it first.
5. Samsung remote page with the virtual cursor, then test on the Nokia, a laptop and a touch screen.
