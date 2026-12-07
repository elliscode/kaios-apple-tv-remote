"""Client for the Arduino IR blaster (arduino/ir-blaster), for TVs that ignore CEC volume.

A TV entry in tvs.json can have an "ir" block, written by scripts/pair_ir.py:

    {"id": ..., "name": "Living Room", "address": ..., "ir": {"url": "http://192.168.0.50", "token": "..."}}

For that TV, the remote's volume and mute keys go to the blaster as IR, and everything else still
goes to the Apple TV.
"""
import aiohttp

# Remote page key -> blaster button id (see BUTTONS in arduino/ir-blaster/ir-blaster.ino).
KEY_TO_BUTTON = {"volume_up": "vol_up", "volume_down": "vol_down", "mute": "mute"}
TIMEOUT = aiohttp.ClientTimeout(total=4)


class BlasterError(Exception):
    pass


class Blaster:
    def __init__(self, config):
        self.url = str(config["url"]).rstrip("/")
        self.token = str(config["token"])
        self._session = None

    def handles(self, key):
        return key in KEY_TO_BUTTON

    async def press(self, key):
        if self._session is None:
            self._session = aiohttp.ClientSession(timeout=TIMEOUT)
        url = self.url + "/api/press/" + KEY_TO_BUTTON[key]
        try:
            async with self._session.post(url, headers={"Authorization": "Bearer " + self.token}) as r:
                if r.status == 204:
                    return
                try:
                    message = (await r.json()).get("error")
                except (aiohttp.ContentTypeError, ValueError):
                    message = None
                if r.status == 401:
                    message = "blaster rejected the token (run scripts/pair_ir.py again)"
                raise BlasterError(message or "IR blaster answered HTTP %d" % r.status)
        except (aiohttp.ClientError, TimeoutError) as err:
            raise BlasterError("IR blaster unreachable at %s (%s)" % (self.url, err.__class__.__name__)) from err

    async def close(self):
        if self._session:
            await self._session.close()
            self._session = None
