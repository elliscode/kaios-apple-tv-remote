// The web page served at "/". One page for both login and the remote: it asks the API for the
// button list, and shows the login form instead if that answers 401.
// Plain ES2015 with promises (no async/await) so older browsers such as KaiOS 2.5 run it too.
#pragma once

const char PAGE_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>IR blaster</title>
<style>
  body { margin: 0; font: 16px system-ui, sans-serif; background: #111; color: #eee;
         display: flex; flex-direction: column; align-items: center; padding: 16px; }
  h1 { font-size: 18px; font-weight: 600; margin: 0 0 16px; }
  .hidden { display: none !important; }
  #remote { display: grid; grid-template-columns: repeat(3, 88px); gap: 12px; }
  #remote button { height: 64px; font-size: 18px; border: 0; border-radius: 12px;
                   background: #333; color: #eee; touch-action: manipulation; user-select: none; }
  #remote button.on { background: #2a6; }
  form { display: flex; flex-direction: column; gap: 12px; align-items: center; max-width: 300px; }
  input { font-size: 28px; letter-spacing: 4px; text-align: center; width: 9em; padding: 8px;
          border-radius: 8px; border: 1px solid #555; background: #222; color: #eee; }
  form button, #logout { font-size: 16px; padding: 10px 18px; border: 0; border-radius: 8px;
                         background: #2a6; color: #fff; }
  #newcode, #logout { background: #444; }
  #msg { min-height: 1.3em; color: #f88; text-align: center; }
  p { color: #aaa; text-align: center; margin: 0; }
  #logout { margin-top: 32px; }
</style>
</head>
<body>
<h1>IR blaster</h1>

<form id="login" class="hidden">
  <p>Enter the 8-digit code shown on the blaster's LED matrix. It shows two digits at a time; the bar along the bottom shows which pair.</p>
  <input id="code" inputmode="numeric" autocomplete="one-time-code" maxlength="8" pattern="[0-9]{8}" required>
  <button type="submit">Log in</button>
  <button type="button" id="newcode">Show a new code</button>
</form>

<div id="remote" class="hidden"></div>
<button id="logout" class="hidden">Log out</button>
<div id="msg"></div>

<script>
var $ = function (id) { return document.getElementById(id); };
var HEADERS = { 'X-Blaster': '1', 'Content-Type': 'application/json' };

function api(method, path, body) {
  return fetch(path, { method: method, headers: HEADERS, credentials: 'same-origin',
                       body: body ? JSON.stringify(body) : undefined })
    .then(function (r) {
      if (r.status === 401) { showLogin(); throw new Error('Not logged in'); }
      return r.text().then(function (t) {
        var data = t ? JSON.parse(t) : {};
        if (!r.ok) throw new Error(data.error || ('HTTP ' + r.status));
        return data;
      });
    });
}

function say(text) { $('msg').textContent = text || ''; }

var loginShown = false;
function showLogin() {
  $('remote').classList.add('hidden');
  $('logout').classList.add('hidden');
  $('login').classList.remove('hidden');
  if (!loginShown) { loginShown = true; newCode(); }
  $('code').focus();
}

function newCode() {
  say('');
  $('code').value = '';
  api('POST', '/api/login/start').catch(function (e) { say(e.message); });
}

$('newcode').onclick = newCode;
$('login').onsubmit = function (e) {
  e.preventDefault();
  api('POST', '/api/login', { code: $('code').value.replace(/\D/g, '') })
    .then(function () { loginShown = false; $('login').classList.add('hidden'); say(''); load(); })
    .catch(function (e) { say(e.message); $('code').value = ''; });
};

$('logout').onclick = function () {
  api('POST', '/api/logout').then(function () { location.reload(); });
};

// --- remote ---
var keys = {};  // keyboard key -> button id

function press(id, el) {
  if (el) { el.classList.add('on'); setTimeout(function () { el.classList.remove('on'); }, 150); }
  return api('POST', '/api/press/' + id).then(function () { say(''); }, function (e) { say(e.message); });
}

// Holding a button repeats it, like a real remote.
function holdable(el, id) {
  var timer = null;
  function stop() { clearTimeout(timer); timer = null; }
  function start(e) {
    e.preventDefault();
    stop();
    press(id, el);
    var again = function () { press(id, el); timer = setTimeout(again, 180); };
    timer = setTimeout(again, 450);
  }
  el.addEventListener('touchstart', start);
  el.addEventListener('mousedown', start);
  ['touchend', 'touchcancel', 'mouseup', 'mouseleave'].forEach(function (ev) { el.addEventListener(ev, stop); });
  el.addEventListener('click', function (e) { if (e.detail === 0) press(id, el); }); // keyboard activation
}

function load() {
  api('GET', '/api/buttons').then(function (data) {
    var box = $('remote');
    box.innerHTML = '';
    keys = {};
    data.buttons.forEach(function (b) {
      var el = document.createElement('button');
      el.textContent = b.label;
      el.id = 'b-' + b.id;
      holdable(el, b.id);
      box.appendChild(el);
      (b.keys || []).forEach(function (k) { keys[k] = b.id; });
    });
    box.classList.remove('hidden');
    $('logout').classList.remove('hidden');
  }).catch(function (e) { if (e.message !== 'Not logged in') say(e.message); });
}

document.addEventListener('keydown', function (e) {
  if (!$('remote').classList.contains('hidden') && keys[e.key]) {
    e.preventDefault();
    press(keys[e.key], $('b-' + keys[e.key]));
  }
});

load();
</script>
</body>
</html>
)HTML";
