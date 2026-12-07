"""Connections to the paired Apple TVs, one per entry in tvs.json (written by scripts/pair.py).

Each TV keeps one pyatv connection open and reconnects by itself when it drops (1 s, 2 s, 4 s ...
up to 30 s between tries). A key press while a TV is disconnected tries to connect right away.
Presses to one TV are sent one at a time, in order.

Pairing credentials live in pyatv's own file storage, ~/.pyatv.conf (PYATV_STORAGE to change it),
outside this repo.

Command line, for testing without the web server:
    .venv/bin/python -m server.tvs list
    .venv/bin/python -m server.tvs press <tv id or name> <key> [hold|double]
"""
import asyncio
import json
import logging
import os
import sys
from pathlib import Path

import pyatv
from pyatv import exceptions
from pyatv.const import InputAction, PowerState
from pyatv.interface import DeviceListener
from pyatv.storage.file_storage import FileStorage

from server.ir import Blaster

ROOT = Path(__file__).resolve().parent.parent
TVS_FILE = Path(os.environ.get("TVS_FILE", ROOT / "tvs.json"))
STORAGE_FILE = os.environ.get("PYATV_STORAGE", str(Path.home() / ".pyatv.conf"))

# Keys the web page can send: pyatv RemoteControl method names, plus "mute" and "power", which
# are handled here (the Siri Remote has both buttons, but pyatv has no single call for them).
KEYS = (
    "up", "down", "left", "right", "select", "menu", "home",
    "play_pause", "volume_up", "volume_down", "mute", "power",
)
UNMUTE_DEFAULT = 20.0  # volume (0-100) to restore if we never saw the level before muting
# Keys whose pyatv method takes an InputAction (tap / double tap / hold).
ACTION_KEYS = {"up", "down", "left", "right", "select", "menu", "home"}
ACTIONS = {"tap": InputAction.SingleTap, "double": InputAction.DoubleTap, "hold": InputAction.Hold}

SCAN_TIMEOUT = 5
MAX_BACKOFF = 30

log = logging.getLogger("tvs")


class NotConnected(Exception):
    pass


def load_entries():
    """tvs.json: [{"id", "name", "address", optional "ir"}]. Missing file = no TVs yet."""
    try:
        entries = json.loads(TVS_FILE.read_text())
    except FileNotFoundError:
        return []
    return [e for e in entries if isinstance(e, dict) and e.get("id")]


def save_entries(entries):
    tmp = TVS_FILE.with_suffix(".json.tmp")
    tmp.write_text(json.dumps(entries, indent=2) + "\n")
    tmp.replace(TVS_FILE)


class TV(DeviceListener):
    def __init__(self, entry, storage):
        self.id = entry["id"]
        self.name = entry.get("name") or self.id
        self.address = entry.get("address")
        ir = entry.get("ir")
        self.ir = Blaster(ir) if isinstance(ir, dict) and ir.get("url") and ir.get("token") else None
        self.atv = None
        self.error = "not connected yet"
        self._storage = storage
        self._lock = asyncio.Lock()
        self._task = None    # the running connect attempt, shared by everyone waiting on it
        self._retry = None   # timer handle for the next automatic attempt
        self._backoff = 1
        self._closing = False

    @property
    def connected(self):
        return self.atv is not None

    def status(self):
        return {"id": self.id, "name": self.name, "connected": self.connected,
                "error": None if self.connected else self.error, "ir": self.ir is not None}

    # --- connecting ----------------------------------------------------------------------------

    def connect_soon(self):
        """Start a connect attempt in the background (no-op if connected or already trying)."""
        if self._closing or self.atv or self._task:
            return
        if self._retry:
            self._retry.cancel()
            self._retry = None
        self._task = asyncio.ensure_future(self._connect())

    async def ensure_connected(self):
        self.connect_soon()
        if self._task:
            await asyncio.shield(self._task)
        if not self.atv:
            raise NotConnected(self.error)
        return self.atv

    async def _find(self):
        loop = asyncio.get_running_loop()
        # Unicast to the saved address first (fast, no multicast needed), then a normal mDNS
        # scan in case the TV got a new IP address.
        if self.address:
            confs = await pyatv.scan(loop, identifier=self.id, hosts=[self.address],
                                     storage=self._storage, timeout=SCAN_TIMEOUT)
            if confs:
                return confs[0]
        confs = await pyatv.scan(loop, identifier=self.id, storage=self._storage,
                                 timeout=SCAN_TIMEOUT)
        if not confs:
            return None
        new_address = str(confs[0].address)
        if new_address != self.address:
            log.info("%s: found at new address %s (was %s)", self.name, new_address, self.address)
            self.address = new_address
            self._save_address()
        return confs[0]

    def _save_address(self):
        try:
            entries = load_entries()
            for e in entries:
                if e["id"] == self.id:
                    e["address"] = self.address
            save_entries(entries)
        except OSError as err:
            log.warning("could not update %s: %s", TVS_FILE, err)

    async def _connect(self):
        try:
            conf = await self._find()
            if conf is None:
                raise NotConnected("not found on the network")
            atv = await pyatv.connect(conf, asyncio.get_running_loop(), storage=self._storage)
            if self._closing:
                atv.close()
                return
            atv.listener = self
            self.atv = atv
            self.error = None
            self._backoff = 1
            log.info("%s: connected (%s)", self.name, conf.address)
        except Exception as err:  # pyatv raises many kinds; all mean "try again later"
            self.error = str(err) or err.__class__.__name__
            log.warning("%s: connect failed: %s (retry in %d s)", self.name, self.error, self._backoff)
            self._schedule_retry()
        finally:
            self._task = None

    def _schedule_retry(self):
        if self._closing or self._retry:
            return
        delay = self._backoff
        self._backoff = min(self._backoff * 2, MAX_BACKOFF)
        self._retry = asyncio.get_running_loop().call_later(delay, self._retry_now)

    def _retry_now(self):
        self._retry = None
        self.connect_soon()

    # pyatv DeviceListener
    def connection_lost(self, exception):
        self.atv = None
        self.error = "connection lost: " + (str(exception) or exception.__class__.__name__)
        log.warning("%s: %s", self.name, self.error)
        self._backoff = 1
        self._schedule_retry()

    def connection_closed(self):
        self.atv = None
        self.error = "connection closed"
        if not self._closing:
            log.warning("%s: connection closed by the device", self.name)
            self._backoff = 1
            self._schedule_retry()

    # --- commands ------------------------------------------------------------------------------

    async def press(self, key, action=None):
        if key not in KEYS:
            raise ValueError("unknown key " + repr(key))
        if action is not None and action not in ACTIONS:
            raise ValueError("unknown action " + repr(action))
        if self.ir and self.ir.handles(key):
            # This TV ignores CEC volume, so the IR blaster sends it (and a real mute) instead.
            # It doesn't need the Apple TV, so it works even while that's disconnected.
            await self.ir.press(key)
            return
        atv = await self.ensure_connected()
        async with self._lock:
            try:
                if key == "mute":
                    await self._toggle_mute(atv)
                elif key == "power":
                    await self._toggle_power(atv)
                elif key in ("volume_up", "volume_down"):
                    try:
                        await getattr(atv.remote_control, key)()
                    except exceptions.NotSupportedError:
                        await getattr(atv.audio, key)()
                elif action and key in ACTION_KEYS:
                    await getattr(atv.remote_control, key)(action=ACTIONS[action])
                else:
                    await getattr(atv.remote_control, key)()
            except exceptions.NotSupportedError as err:
                # What pyatv says when it has no credentials for the protocol behind this key.
                raise exceptions.NotSupportedError(
                    "%s (not paired? run scripts/pair.py on the server)" % err) from err

    async def _toggle_mute(self, atv):
        """Mute = volume 0; pressing again restores the level from before. Only works where
        pyatv can read and set the volume (AirPlay audio), not for TV volume over HDMI-CEC/IR."""
        level = atv.audio.volume  # raises NotSupportedError when the volume isn't known
        if level > 0:
            self._unmute_level = level
            await atv.audio.set_volume(0.0)
        else:
            await atv.audio.set_volume(getattr(self, "_unmute_level", None) or UNMUTE_DEFAULT)

    async def _toggle_power(self, atv):
        if atv.power.power_state == PowerState.On:
            await atv.power.turn_off()
        else:
            await atv.power.turn_on()

    async def reconnect(self):
        if self.atv:
            atv, self.atv = self.atv, None
            self._closing = True   # our own close: don't let connection_closed schedule a retry
            try:
                await asyncio.gather(*atv.close(), return_exceptions=True)
            finally:
                self._closing = False
        self._backoff = 1
        await self.ensure_connected()

    async def close(self):
        self._closing = True
        if self.ir:
            await self.ir.close()
        if self._retry:
            self._retry.cancel()
        if self._task:
            self._task.cancel()
        if self.atv:
            await asyncio.gather(*self.atv.close(), return_exceptions=True)
            self.atv = None


class TVs:
    def __init__(self):
        self.storage = None
        self.tvs = []

    async def start(self):
        self.storage = FileStorage(STORAGE_FILE, asyncio.get_running_loop())
        await self.storage.load()
        self.tvs = [TV(e, self.storage) for e in load_entries()]
        if not self.tvs:
            log.warning("no TVs in %s: run scripts/pair.py", TVS_FILE)
        for tv in self.tvs:
            tv.connect_soon()

    def get(self, ref):
        """A TV by id, or by name (any case)."""
        ref = str(ref or "")
        for tv in self.tvs:
            if tv.id == ref:
                return tv
        for tv in self.tvs:
            if tv.name.lower() == ref.lower():
                return tv
        return None

    def status(self):
        return [tv.status() for tv in self.tvs]

    async def close(self):
        await asyncio.gather(*(tv.close() for tv in self.tvs), return_exceptions=True)
        if self.storage:
            await self.storage.save()


async def _cli(args):
    tvs = TVs()
    await tvs.start()
    try:
        if args[:1] == ["list"]:
            await asyncio.gather(*(tv.ensure_connected() for tv in tvs.tvs), return_exceptions=True)
            for s in tvs.status():
                print(("OK   " if s["connected"] else "DOWN ") + s["name"] + "  " + s["id"] +
                      ("" if s["connected"] else "  (" + str(s["error"]) + ")"))
            return 0
        if args[:1] == ["press"] and len(args) in (3, 4):
            tv = tvs.get(args[1])
            if not tv:
                print("no such TV: " + args[1] + " (see: list)")
                return 1
            await tv.press(args[2], args[3] if len(args) == 4 else None)
            print("sent " + args[2] + " to " + tv.name)
            return 0
        print(__doc__)
        return 2
    finally:
        await tvs.close()


if __name__ == "__main__":
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(name)s %(message)s", datefmt="%H:%M:%S")
    sys.exit(asyncio.run(_cli(sys.argv[1:])))
