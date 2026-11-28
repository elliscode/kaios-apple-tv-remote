# Feasibility: how to control an Apple TV from a KaiOS phone (and anything else)

Decision (2026-11-27): **a small server on the Mac mini (Option C)**. The phone, a laptop or a tablet
opens `https://appletv.elliscode.com`. The server talks to the Apple TVs over the LAN with
pyatv.

## The protocols

| Question | Answer |
|---|---|
| Basic remote (arrows, select, menu, home, play/pause) | **Companion** protocol (`_hidC` HID button messages). On tvOS 15+, pyatv also uses **MRP tunneled inside AirPlay 2** for media commands and state. |
| Pairing | Both are HAP-style pair-setup with a 4-digit PIN shown on the TV, then pair-verify on every connection. |
| Crypto | SRP-6a (3072-bit, SHA-512), Ed25519 signatures, X25519 key exchange, HKDF-SHA512, ChaCha20-Poly1305 for every frame. |
| Ports | Companion: dynamic TCP port, usually 49153 (advertised over mDNS). AirPlay: TCP 7000, then negotiated data and event ports. |
| mDNS services | `_companion-link._tcp` (Companion), `_airplay._tcp` (AirPlay/MRP tunnel), `_raop._tcp`. `_mediaremotetv._tcp` (standalone MRP) is gone since tvOS 15. |
| tvOS versions | Companion: Apple TV 4/4K, all current tvOS. Standalone MRP: tvOS ≤ 14 only. Tested here: Apple TV 4K (gen 3), tvOS 27.2.1. |
| Browser JavaScript? | No. See below. |

Companion frames are a 1-byte type plus a 3-byte big-endian length, then an OPACK body. The
types are PS_Start 0x03, PS_Next 0x04, PV_Start 0x05, PV_Next 0x06 and E_OPACK 0x08. After pair-verify, each frame is
ChaCha20-Poly1305 encrypted:
- keys: HKDF-SHA512 with an empty salt, info `ClientEncrypt-main` / `ServerEncrypt-main`;
- nonce: a 12-byte little-endian counter per direction;
- AAD: the 4-byte header.

Button codes: Up 1, Down 2, Left 3, Right 4, Menu 5, Select 6, Home 7, VolUp 8, VolDown 9,
PlayPause 14. Each press is sent as `_hBtS` 1 (down), then 2 (up).

## Option A: browser only. Not possible

- **No raw TCP.** Both protocols are custom binary framing on a raw TCP stream that switches to
  encryption partway through the same connection.
  - WebSocket needs an HTTP `Upgrade` handshake the TV never answers.
  - fetch and XHR can't hold or frame a raw stream, and CORS/private-network rules would block reading the replies anyway.
- **No mDNS.** No web API can send or receive multicast DNS, so the TV can't even be found.

## Option B: KaiOS packaged app. Possible on paper, rejected

- `navigator.mozTCPSocket` exists for `privileged` apps with the `tcp-socket` permission. That's
  enough for Companion, with JS crypto (tweetnacl, BigInt SRP, a hand-written ChaCha20-Poly1305).
- **`udp-socket` was removed in KaiOS 3.0**, so there is no mDNS discovery: only a manually
  entered IP and a guessed port.
- A personal privileged app can't go on the KaiStore. Installing it means the sideload/OStore
  signature shim used for the keyboard, phone by phone.
- It would only ever work on the KaiOS phone.

## Option C: LAN server. Chosen

- pyatv does the protocols, pairing, credential storage and reconnects. All of it is mature and maintained.
- One Python process (aiohttp, already a pyatv dependency) serves the page, the login gate and
  connections to both TVs.
- Works from any browser. The KaiOS phone only needs XHR.
- The cost: the Mac mini has to stay on. That's already true for android.elliscode.com and iphone.elliscode.com.
