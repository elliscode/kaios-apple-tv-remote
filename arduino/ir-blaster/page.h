// The web page served at "/". One page for both login and the remote: it asks the API for the
// button list, and shows the login form instead if that answers 401.
// The remote is drawn in HTML and CSS to look like the Samsung BN59-01315A. Each key names its
// button with data-id, matching an id in BUTTONS; a key whose id the API doesn't list is greyed out.
// Keys with data-hold repeat while held, like the real remote; the rest send once per tap.
// Plain ES2015 with promises (no async/await) and flexbox rather than grid, so older browsers such
// as KaiOS 2.5 run it too.
#pragma once

const char PAGE_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>IR blaster</title>
<style>
  body { margin: 0; font: 16px system-ui, -apple-system, "Segoe UI", Roboto, sans-serif;
         background: #0b0b0c; color: #eee; display: flex; flex-direction: column;
         align-items: center; padding: 16px 8px; }
  h1 { font-size: 18px; font-weight: 600; margin: 0 0 16px; }
  .hidden { display: none !important; }
  form { display: flex; flex-direction: column; align-items: center; max-width: 300px; }
  form > * { margin-bottom: 12px; }
  input { font-size: 28px; letter-spacing: 4px; text-align: center; width: 9em; padding: 8px;
          border-radius: 8px; border: 1px solid #555; background: #222; color: #eee; }
  form button, #logout { font-size: 16px; padding: 10px 18px; border: 0; border-radius: 8px;
                         background: #2a6; color: #fff; }
  #newcode, #logout { background: #444; }
  #msg { min-height: 1.3em; color: #f88; text-align: center; margin-top: 12px; }
  p { color: #aaa; text-align: center; margin: 0; }
  #logout { margin-top: 20px; }

  /* --- the remote --- */
  .remote { width: 100%; max-width: 290px; box-sizing: border-box; padding: 22px 14px 26px;
            border-radius: 40px 40px 48px 48px; border: 1px solid #2c2c2e;
            background:
              repeating-linear-gradient(90deg, rgba(255,255,255,.018) 0, rgba(255,255,255,.018) 1px, transparent 1px, transparent 3px),
              linear-gradient(180deg, #232325 0%, #19191a 55%, #141415 100%);
            box-shadow: inset 0 1px 0 rgba(255,255,255,.08), 0 18px 40px rgba(0,0,0,.6); }
  .row { display: flex; align-items: stretch; margin-bottom: 10px; }
  .row > * { flex: 1 1 0; margin: 0 5px; min-width: 0; }
  .row.tight { margin-bottom: 4px; }
  .spacer { visibility: hidden; }

  .k { position: relative; height: 40px; padding: 0; border: 1px solid #000; border-radius: 9px;
       background: linear-gradient(180deg, #2b2b2d, #1b1b1c); color: #f2f2f2;
       box-shadow: inset 0 1px 0 rgba(255,255,255,.10), 0 2px 2px rgba(0,0,0,.5);
       font: 600 13px system-ui, -apple-system, "Segoe UI", Roboto, sans-serif; letter-spacing: .3px;
       display: flex; flex-direction: column; align-items: center; justify-content: center;
       cursor: pointer; touch-action: manipulation; user-select: none; -webkit-user-select: none;
       -webkit-tap-highlight-color: transparent; }
  .k svg { width: 20px; height: 20px; fill: none; stroke: currentColor; stroke-width: 2;
           stroke-linecap: round; stroke-linejoin: round; }
  .k svg.solid { fill: currentColor; stroke: none; }
  .k small { font-size: 10px; line-height: 1; margin-top: 2px; font-weight: 600; }
  .k.on, .k:active { background: linear-gradient(180deg, #3a3a3d, #2a2a2c); transform: translateY(1px); }
  .k[disabled] { opacity: .3; cursor: default; }
  .k:focus { outline: none; }
  .k:focus-visible { outline: 2px solid #4af; outline-offset: 1px; }

  .num { font-size: 26px; font-weight: 400; height: 42px; }
  .label { font-size: 12px; }

  .power { flex: 0 0 52px; height: 52px; border-radius: 50%; margin-left: 4px; border-color: #5a0d0f;
           background: radial-gradient(circle at 50% 35%, #ff4a4a, #d71f26 60%, #a5141a);
           box-shadow: inset 0 1px 0 rgba(255,255,255,.3), 0 3px 4px rgba(0,0,0,.6); }
  .power.on, .power:active { background: radial-gradient(circle at 50% 35%, #ff6b6b, #e3343a 60%, #b81c22); }
  .power svg { width: 26px; height: 26px; stroke-width: 2.6; }
  .top { align-items: center; margin-bottom: 14px; }
  .source { flex: 0 0 64px; height: 38px; margin-left: auto; }
  .source svg { width: 16px; height: 16px; }

  .rockers { height: 132px; margin: 14px 0 12px; }
  .rocker { display: flex; flex-direction: column; border: 1px solid #000; border-radius: 14px;
            background: linear-gradient(180deg, #2b2b2d, #1b1b1c);
            box-shadow: inset 0 1px 0 rgba(255,255,255,.10), 0 2px 2px rgba(0,0,0,.5); overflow: hidden; }
  .rocker .k { flex: 1 1 0; height: auto; border: 0; border-radius: 0; box-shadow: none; background: transparent; }
  .rocker .k.on, .rocker .k:active { background: rgba(255,255,255,.08); transform: none; }
  .rocker .k svg { width: 26px; height: 26px; stroke-width: 2.6; }
  .rocker .name { flex: 0 0 auto; text-align: center; font-size: 19px; font-weight: 500; letter-spacing: .5px;
                  line-height: 1; padding: 2px 0; pointer-events: none; }
  .middle { display: flex; flex-direction: column; justify-content: space-between; }
  .middle .k { height: 56px; flex: 0 0 auto; font-size: 11px; line-height: 1.15; }
  .middle .k svg { width: 18px; height: 18px; margin-top: 2px; }

  .app { font-weight: 800; height: 38px; border-color: #111; }
  .netflix { background: linear-gradient(180deg, #fafafa, #dcdcdc); color: #e50914; font-size: 11px;
             letter-spacing: .2px; transform: none; }
  .prime { background: linear-gradient(180deg, #fafafa, #dcdcdc); color: #1f8fc6; font-size: 11px;
           line-height: 1; }
  .prime b { color: #232f3e; font-weight: 700; font-size: 10px; }
  .hulu { background: linear-gradient(180deg, #fafafa, #dcdcdc); color: #1ba849; font-size: 15px;
          font-weight: 800; letter-spacing: 0; }
  .app.on, .app:active { background: #bdbdbd; }
  .home svg { width: 22px; height: 22px; }

  .arrow { height: 46px; }
  .arrow svg { width: 18px; height: 18px; }
  .dpad .k { height: 38px; }
  .dpad .side { flex-grow: 1.2; }
  .dpad .select { flex: 0 0 52px; }

  .colors .k { height: 26px; border-radius: 6px; font-size: 13px; }
  .red    { background: linear-gradient(180deg, #d63a3a, #b02525); }
  .green  { background: linear-gradient(180deg, #1f9a5a, #157544); }
  .yellow { background: linear-gradient(180deg, #e0a23a, #c0841e); }
  .blue   { background: linear-gradient(180deg, #2f5fd6, #2146a8); }
  .colors .k.on, .colors .k:active { filter: brightness(1.25); }

  .fn .k { height: 28px; font-size: 10px; letter-spacing: 0; }
  .fn .stop svg { width: 12px; height: 12px; }
  .marks { height: 10px; margin-bottom: 2px; }
  .marks span { display: flex; justify-content: center; color: #bbb; }
  .marks svg { width: 14px; height: 9px; fill: currentColor; }
  .transport .k { height: 32px; }
  .transport .k svg { width: 16px; height: 16px; }

  .model { font: 600 10px system-ui, sans-serif; color: #999; margin: 14px 0 0 8px; letter-spacing: .3px; }
  .brand { text-align: center; font: 800 23px "Arial Black", "Helvetica Neue", Arial, sans-serif;
           letter-spacing: 4px; color: #c9c9cc; margin-top: 18px;
           text-shadow: 0 1px 0 rgba(0,0,0,.8), 0 -1px 0 rgba(255,255,255,.08); }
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

<div id="remote" class="remote hidden">
  <div class="row top">
    <button class="k power" data-id="power"><svg viewBox="0 0 24 24"><path d="M12 3.5v8M7.2 6.6a7.2 7.2 0 1 0 9.6 0"/></svg></button>
    <button class="k source" data-id="source"><svg viewBox="0 0 24 24"><path d="M5 8V4h15v16H5v-4M2.5 12h10M9.5 9l3 3-3 3"/></svg><small>SOURCE</small></button>
  </div>

  <div class="row"><button class="k num" data-id="num_1">1</button><button class="k num" data-id="num_2">2</button><button class="k num" data-id="num_3">3</button></div>
  <div class="row"><button class="k num" data-id="num_4">4</button><button class="k num" data-id="num_5">5</button><button class="k num" data-id="num_6">6</button></div>
  <div class="row"><button class="k num" data-id="num_7">7</button><button class="k num" data-id="num_8">8</button><button class="k num" data-id="num_9">9</button></div>
  <div class="row"><button class="k num" data-id="dash">&ndash;</button><button class="k num" data-id="num_0">0</button><button class="k label" data-id="pre_ch">PRE-CH</button></div>

  <div class="row rockers">
    <div class="rocker">
      <button class="k" data-id="vol_up" data-hold><svg viewBox="0 0 24 24"><path d="M12 5v14M5 12h14"/></svg></button>
      <span class="name">VOL</span>
      <button class="k" data-id="vol_down" data-hold><svg viewBox="0 0 24 24"><path d="M5 12h14"/></svg></button>
    </div>
    <div class="middle">
      <button class="k" data-id="mute">MUTE<svg viewBox="0 0 24 24"><path d="M3.5 9.5h4l5-4v13l-5-4h-4zM16 9.5l5 5M21 9.5l-5 5"/></svg></button>
      <button class="k" data-id="ch_list">CH<br>LIST</button>
    </div>
    <div class="rocker">
      <button class="k" data-id="ch_up" data-hold><svg viewBox="0 0 24 24"><path d="M5 15l7-7 7 7"/></svg></button>
      <span class="name">CH</span>
      <button class="k" data-id="ch_down" data-hold><svg viewBox="0 0 24 24"><path d="M5 9l7 7 7-7"/></svg></button>
    </div>
  </div>

  <div class="row">
    <button class="k app netflix" data-id="netflix">NETFLIX</button>
    <button class="k home" data-id="home"><svg viewBox="0 0 24 24"><path d="M4 11l8-7 8 7M6 9.5V20h4.5v-6h3v6H18V9.5"/></svg></button>
    <button class="k app prime" data-id="prime"><b>prime</b>video</button>
  </div>
  <div class="row">
    <button class="k app hulu" data-id="hulu">hulu</button>
    <button class="k arrow" data-id="up" data-hold><svg class="solid" viewBox="0 0 24 24"><path d="M12 6l8 11H4z"/></svg></button>
    <button class="k label" data-id="guide">GUIDE</button>
  </div>
  <div class="row dpad">
    <button class="k side" data-id="left" data-hold><svg class="solid" viewBox="0 0 24 24"><path d="M6 12l11-8v16z"/></svg></button>
    <button class="k select" data-id="select"><svg viewBox="0 0 24 24"><path d="M4 6V4h16v16H4v-2M2 12h10M9 9l3 3-3 3"/></svg></button>
    <button class="k side" data-id="right" data-hold><svg class="solid" viewBox="0 0 24 24"><path d="M18 12L7 4v16z"/></svg></button>
  </div>
  <div class="row">
    <button class="k" data-id="return"><svg viewBox="0 0 24 24"><path d="M5 4v5h5M5.6 9A7.5 7.5 0 1 1 6 16"/></svg><small>RETURN</small></button>
    <button class="k arrow" data-id="down" data-hold><svg class="solid" viewBox="0 0 24 24"><path d="M12 18L4 7h16z"/></svg></button>
    <button class="k" data-id="exit"><svg viewBox="0 0 24 24"><path d="M14 4H4v16h10M9 12h11M17 9l3 3-3 3"/></svg><small>EXIT</small></button>
  </div>

  <div class="row colors">
    <button class="k red" data-id="red">A</button><button class="k green" data-id="green">B</button><button class="k yellow" data-id="yellow">C</button><button class="k blue" data-id="blue">D</button>
  </div>
  <div class="row fn tight">
    <button class="k" data-id="settings">SETTINGS</button><button class="k" data-id="info">INFO</button><button class="k" data-id="cc">CC/VD</button>
    <button class="k stop" data-id="stop"><svg class="solid" viewBox="0 0 24 24"><rect x="4" y="4" width="16" height="16"/></svg></button>
  </div>
  <div class="row marks">
    <span><svg viewBox="0 0 24 14"><path d="M2 1h3v12H2zM13 1L5 7l8 6zM22 1l-8 6 8 6z"/></svg></span><span></span><span></span>
    <span><svg viewBox="0 0 24 14"><path d="M2 1l8 6-8 6zM11 1l8 6-8 6zM19 1h3v12h-3z"/></svg></span>
  </div>
  <div class="row transport">
    <button class="k" data-id="rewind" data-hold><svg class="solid" viewBox="0 0 24 24"><path d="M11.5 5L2 12l9.5 7zM22 5l-9.5 7 9.5 7z"/></svg></button>
    <button class="k" data-id="play"><svg class="solid" viewBox="0 0 24 24"><path d="M6 4l14 8-14 8z"/></svg></button>
    <button class="k" data-id="pause"><svg class="solid" viewBox="0 0 24 24"><path d="M5 4h5v16H5zM14 4h5v16h-5z"/></svg></button>
    <button class="k" data-id="ff" data-hold><svg class="solid" viewBox="0 0 24 24"><path d="M2 5l9.5 7L2 19zM12.5 5l9.5 7-9.5 7z"/></svg></button>
  </div>

  <div class="model">BN59-01315A</div>
  <div class="brand">SAMSUNG</div>
</div>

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
var keys = {};     // keyboard key -> button id
var byId = {};     // button id -> its element on the page

function press(id) {
  var el = byId[id];
  if (el) { el.classList.add('on'); setTimeout(function () { el.classList.remove('on'); }, 150); }
  return api('POST', '/api/press/' + id).then(function () { say(''); }, function (e) { say(e.message); });
}

// Holding one of these repeats it, like a real remote. Touching one doesn't scroll the page.
function holdable(el, id) {
  var timer = null;
  function stop() { clearTimeout(timer); timer = null; }
  function start(e) {
    if (el.disabled || (e.type === 'mousedown' && e.button !== 0)) return;
    e.preventDefault();
    stop();
    press(id);
    var again = function () { press(id); timer = setTimeout(again, 180); };
    timer = setTimeout(again, 450);
  }
  el.addEventListener('touchstart', start);
  el.addEventListener('mousedown', start);
  ['touchend', 'touchcancel', 'mouseup', 'mouseleave'].forEach(function (ev) { el.addEventListener(ev, stop); });
  el.addEventListener('click', function (e) { if (e.detail === 0) press(id); }); // keyboard activation
}

// The rest send once per tap. A click doesn't fire when the finger scrolls, so these are safe to start a scroll on.
function tappable(el, id) {
  el.addEventListener('click', function () { press(id); });
}

var wired = false;
function wire() {
  if (wired) return;
  wired = true;
  var els = document.querySelectorAll('#remote [data-id]');
  for (var i = 0; i < els.length; i++) {
    var el = els[i], id = el.getAttribute('data-id');
    byId[id] = el;
    if (el.hasAttribute('data-hold')) holdable(el, id); else tappable(el, id);
  }
}

function load() {
  api('GET', '/api/buttons').then(function (data) {
    wire();
    keys = {};
    var known = {};
    data.buttons.forEach(function (b) {
      known[b.id] = true;
      if (byId[b.id]) { byId[b.id].title = b.label; byId[b.id].setAttribute('aria-label', b.label); }
      (b.keys || []).forEach(function (k) { keys[k] = b.id; });
    });
    Object.keys(byId).forEach(function (id) { byId[id].disabled = !known[id]; });
    $('remote').classList.remove('hidden');
    $('logout').classList.remove('hidden');
  }).catch(function (e) { if (e.message !== 'Not logged in') say(e.message); });
}

document.addEventListener('keydown', function (e) {
  if (e.ctrlKey || e.metaKey || e.altKey) return;
  var id = keys[e.key];
  if (!$('remote').classList.contains('hidden') && id && byId[id] && !byId[id].disabled) {
    e.preventDefault();
    press(id);
  }
});

load();
</script>
</body>
</html>
)HTML";
