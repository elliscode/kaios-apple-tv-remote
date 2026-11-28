"""Pair one Apple TV and add it to tvs.json. Run once per TV, on the Mac that runs the server:

    .venv/bin/python scripts/pair.py            # scan the network and pick a TV
    .venv/bin/python scripts/pair.py 192.168.0.40   # or give its IP address

It pairs two protocols, Companion (buttons) and AirPlay (media control on tvOS 15+). For each one
the TV shows a 4-digit PIN to type here. The credentials are saved in ~/.pyatv.conf.

(pyatv's own atvremote can't be used for this on Python 3.14: it crashes at startup.)
"""
import asyncio
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import pyatv  # noqa: E402
from pyatv.const import OperatingSystem, Protocol  # noqa: E402
from pyatv.storage.file_storage import FileStorage  # noqa: E402

from server.tvs import STORAGE_FILE, TVS_FILE, load_entries, save_entries  # noqa: E402

PAIRING_NAME = "Apple TV Remote (web)"


async def ask(prompt):
    # input() in a thread, so the pairing connection isn't starved while we wait for typing.
    return (await asyncio.get_running_loop().run_in_executor(None, input, prompt)).strip()


async def pick(loop, storage, hosts):
    print("Scanning for Apple TVs ..." + (" (" + ", ".join(hosts) + ")" if hosts else ""))
    confs = await pyatv.scan(loop, hosts=hosts, storage=storage, timeout=5)
    # pyatv only knows the models it shipped with: newer ones (e.g. AppleTV18,1) come back with
    # operating_system Unknown, so also accept anything whose raw model says it's an Apple TV.
    tvs = [c for c in confs
           if c.device_info.operating_system == OperatingSystem.TvOS
           or (c.device_info.raw_model or "").startswith("AppleTV")]
    if not tvs:
        print("No Apple TV found. Is it on, and on the same network as this Mac?")
        return None
    tvs.sort(key=lambda c: c.name.lower())
    for i, c in enumerate(tvs, 1):
        print("  %d. %s  %s  %s" % (i, c.name, c.address, c.device_info.model_str))
    if len(tvs) == 1:
        return tvs[0]
    while True:
        answer = await ask("Which one? [1-%d] " % len(tvs))
        if answer.isdigit() and 1 <= int(answer) <= len(tvs):
            return tvs[int(answer) - 1]


async def pair_protocol(loop, storage, conf, protocol):
    service = conf.get_service(protocol)
    if not service:
        print("%s: not offered by this TV, skipped" % protocol.name)
        return True
    if service.credentials:
        again = await ask("%s: already paired. Pair again? [y/N] " % protocol.name)
        if again.lower() != "y":
            return True
    handler = await pyatv.pair(conf, protocol, loop, storage=storage, name=PAIRING_NAME)
    try:
        await handler.begin()
        if handler.device_provides_pin:
            pin = await ask("%s: enter the PIN shown on the TV: " % protocol.name)
            handler.pin(pin)
        else:
            handler.pin(1234)
            await ask("%s: enter 1234 on the TV, then press Return here " % protocol.name)
        await handler.finish()
        if handler.has_paired:
            print("%s: paired" % protocol.name)
            return True
        print("%s: pairing did not complete" % protocol.name)
        return False
    except Exception as err:
        print("%s: pairing failed: %s" % (protocol.name, err or err.__class__.__name__))
        return False
    finally:
        await handler.close()


async def main(argv):
    loop = asyncio.get_running_loop()
    storage = FileStorage(STORAGE_FILE, loop)
    await storage.load()
    conf = await pick(loop, storage, argv[:1] or None)
    if not conf:
        return 1
    print("Pairing %s (%s)" % (conf.name, conf.identifier))
    ok = True
    for protocol in (Protocol.Companion, Protocol.AirPlay):
        ok = await pair_protocol(loop, storage, conf, protocol) and ok
    await storage.save()
    if not ok:
        print("Not added to tvs.json. Run this again to retry.")
        return 1

    entries = [e for e in load_entries() if e["id"] != conf.identifier]
    name = await ask("Name for the web page [%s]: " % conf.name) or conf.name
    entries.append({"id": conf.identifier, "name": name, "address": str(conf.address)})
    save_entries(entries)
    print("Saved %s to %s (credentials in %s)." % (name, TVS_FILE, STORAGE_FILE))
    print("Restart the server to pick it up.")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(asyncio.run(main(sys.argv[1:])))
    except KeyboardInterrupt:
        sys.exit(130)
