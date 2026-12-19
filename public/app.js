// Apple TV remote page. Runs on KaiOS 3 (Gecko 84) as well as desktop/tablet browsers:
// XHR only (no fetch), ES5-style syntax, no build step.
//
// Three kinds of device, one page:
// - KaiOS (T9 keypad): keys below, and the picture shows the keypad digit next to each button,
//   but only while the #keys box has focus. Without it, keys are left to the KaiOS browser.
// - Laptop/keyboard: arrows, Enter, Esc ... and the picture shows those keys instead.
// - Touch screen: no hints, just tap the buttons on the picture. (If a key is pressed on a touch
//   device, e.g. an iPad keyboard, the keyboard hints appear.)
(function () {
  'use strict';

  var POLL_MS = 5000;           // refresh the TV list (connection dots) this often while visible
  var REPEAT_MS = 125;          // held arrow/volume keys repeat at most this often
  var MAX_IN_FLIGHT = 4;        // drop repeats instead of queueing presses behind a slow TV
  var CLICK_AFTER_KEY_MS = 400; // ignore the click a KaiOS cursor makes for a key we handled

  var bar = document.getElementById('tvs');
  var remote = document.getElementById('remote');
  var msg = document.getElementById('msg');
  var keys = document.getElementById('keys');

  var csrfMeta = document.querySelector('meta[name="csrf"]');
  var CSRF = csrfMeta ? csrfMeta.getAttribute('content') : '';

  // Key -> remote button (server key name), or 'next' for the next TV.
  // T9 phone layout first; laptop keys after. Both work everywhere.
  var KEYMAP = {
    '2': 'up', '4': 'left', '6': 'right', '8': 'down', '5': 'select',
    'ArrowUp': 'up', 'ArrowLeft': 'left', 'ArrowRight': 'right', 'ArrowDown': 'down',
    'Enter': 'select',
    '1': 'menu',
    '3': 'home',
    '7': 'play_pause',
    '0': 'mute',
    '*': 'mute',   // * opens the KaiOS symbol pad on the phone, so 0 is the one shown
    '9': 'next',
    'Call': 'power',  // the phone's green Call key
    // The phone's side volume keys (KaiOS names first, then the older ones).
    'AudioVolumeUp': 'volume_up', 'AudioVolumeDown': 'volume_down',
    'VolumeUp': 'volume_up', 'VolumeDown': 'volume_down',
    'Escape': 'menu', 'Backspace': 'menu',
    'h': 'home',
    ' ': 'play_pause',
    'm': 'mute',
    '+': 'volume_up', '=': 'volume_up',
    '-': 'volume_down',
    't': 'next'
  };
  var REPEATABLE = { up: true, down: true, left: true, right: true, volume_up: true, volume_down: true };

  // What the picture shows next to each button.
  var HINTS = {
    t9: {
      up: '2', left: '4', right: '6', down: '8', select: '5',
      menu: '1', home: '3', play_pause: '7', mute: '0', volume_up: 'VOL+', volume_down: 'VOL-',
      next: '9 ⇄', power: 'Call'
    },
    keyboard: {
      up: '↑', left: '←', right: '→', down: '↓', select: '↵',
      menu: 'Esc', home: 'H', play_pause: 'Space', mute: 'M', volume_up: '+', volume_down: '−',
      next: 'T ⇄'
    }
  };

  var isKaiOS = /KAIOS/i.test(navigator.userAgent);
  var isTouch = !isKaiOS && window.matchMedia && window.matchMedia('(pointer: coarse)').matches;
  var mode = isKaiOS ? 't9' : (isTouch ? 'touch' : 'keyboard');

  var tvs = [];            // [{id, name, connected, error}] from /tvs
  var current = null;      // selected TV id, remembered per browser
  try { current = localStorage.getItem('atv.tv'); } catch (e) { /* storage blocked */ }
  var inFlight = 0;
  var lastRepeat = 0;
  var lastKeyAt = 0;
  var msgTimer = null;

  // On KaiOS the keys only work while the #keys box has focus, so the hints only show then.
  function keysActive() {
    return mode !== 't9' || document.activeElement === keys;
  }

  function setMode(m) {
    mode = m;
    document.body.className = m;
    renderHints(keysActive());
  }

  function renderHints(on) {
    var hints = on ? (HINTS[mode] || {}) : {};
    var els = document.querySelectorAll('[data-hint]');
    for (var i = 0; i < els.length; i++) {
      els[i].textContent = hints[els[i].getAttribute('data-hint')] || '';
    }
  }

  function show(text, sticky) {
    msg.textContent = text;
    if (msgTimer) clearTimeout(msgTimer);
    msgTimer = sticky ? null : setTimeout(function () { msg.textContent = ''; }, 4000);
  }

  // XHR with the CSRF header. A 401 means the session is gone: reload to the login page.
  function request(method, path, body, done) {
    var xhr = new XMLHttpRequest();
    xhr.open(method, path, true);
    xhr.setRequestHeader('X-CSRF-Token', CSRF);
    xhr.timeout = 15000;
    xhr.onloadend = function () {
      if (xhr.status === 401) { location.reload(); return; }
      var data = null;
      try { data = xhr.responseText ? JSON.parse(xhr.responseText) : null; } catch (e) { /* not JSON */ }
      if (done) done(xhr.status, data);
    };
    if (body) {
      xhr.setRequestHeader('Content-Type', 'application/json');
      xhr.send(JSON.stringify(body));
    } else {
      xhr.send();
    }
  }

  // --- TV selector -----------------------------------------------------------------------------

  function currentTv() {
    for (var i = 0; i < tvs.length; i++) if (tvs[i].id === current) return tvs[i];
    return null;
  }

  function select(id) {
    current = id;
    try { localStorage.setItem('atv.tv', id); } catch (e) { /* storage blocked */ }
    renderBar();
    var tv = currentTv();
    if (tv) show(tv.name + (tv.connected ? '' : ': not connected'), false);
  }

  function nextTv() {
    if (tvs.length < 2) return;
    var i = 0;
    while (i < tvs.length && tvs[i].id !== current) i++;
    select(tvs[(i + 1) % tvs.length].id);
  }

  function renderBar() {
    bar.innerHTML = '';
    for (var i = 0; i < tvs.length; i++) {
      var b = document.createElement('button');
      b.textContent = tvs[i].name;
      b.setAttribute('data-tv', tvs[i].id);
      b.title = tvs[i].connected ? 'connected' : (tvs[i].error || 'not connected');
      b.className = (tvs[i].id === current ? 'current ' : '') + (tvs[i].connected ? 'up' : '');
      bar.appendChild(b);
    }
    if (!tvs.length) show('No TVs paired. Run scripts/pair.py on the server.', true);
  }

  function loadTvs() {
    request('GET', '/tvs', null, function (status, data) {
      if (status !== 200 || !data) {
        show('Server unreachable (' + status + ')', true);
        return;
      }
      tvs = data;
      if (!currentTv() && tvs.length) current = tvs[0].id;
      renderBar();
    });
  }

  // --- Pressing buttons ------------------------------------------------------------------------

  // SVG elements: className is an object there, so use setAttribute('class').
  function flash(el, cls, ms) {
    if (!el) return;
    var base = (el.getAttribute('class') || '').replace(/ ?(flash|fail)/g, '');
    el.setAttribute('class', base + ' ' + cls);
    setTimeout(function () {
      el.setAttribute('class', (el.getAttribute('class') || '').replace(/ ?(flash|fail)/g, ''));
    }, ms);
  }

  function buttonFor(key) {
    return remote.querySelector('[data-key="' + key + '"]');
  }

  function press(key, repeat) {
    var tv = currentTv();
    if (!tv) { show('No TV selected', false); return; }
    if (repeat && inFlight >= MAX_IN_FLIGHT) return;
    var el = buttonFor(key);
    inFlight++;
    flash(el, 'flash', 150);
    request('POST', '/key', { tv: tv.id, key: key }, function (status, data) {
      inFlight--;
      if (status === 204) return;
      flash(el, 'fail', 600);
      show((data && data.error) || ('Failed (' + (status || 'network') + ')'), false);
      if (status === 503) loadTvs();
    });
  }

  // A key (e.key value) for the remote. Returns false if it isn't one of ours.
  function handleKey(name, repeat) {
    var action = KEYMAP[name] || KEYMAP[String(name).toLowerCase()];
    if (!action) return false;
    if (mode === 'touch') setMode('keyboard');
    lastKeyAt = Date.now();
    if (action === 'next') {
      if (!repeat) nextTv();
      return true;
    }
    if (repeat) {
      if (!REPEATABLE[action]) return true;
      if (lastKeyAt - lastRepeat < REPEAT_MS) return true;
      lastRepeat = lastKeyAt;
    }
    press(action, repeat);
    return true;
  }

  document.addEventListener('keydown', function (e) {
    if (e.ctrlKey || e.metaKey || e.altKey) return;
    // On KaiOS, leave every key to the browser (zoom, back, its own volume ...) unless the
    // #keys box has focus.
    if (!keysActive()) return;
    // One handler for every key the remote uses, and all of them are blocked: arrows would scroll
    // or move the KaiOS cursor, Backspace would leave the page, the side volume keys would change
    // the phone's own volume, and in the KaiOS key box the digit would be typed into it (so the
    // box always just says "Remote active ...").
    if (handleKey(e.key, e.repeat)) e.preventDefault();
  });

  // --- KaiOS key box ---------------------------------------------------------------------------
  // The KaiOS browser uses 0, 1, 2, 3, 5 and # itself (zoom, back, menu ...) unless a text box
  // has focus. So on KaiOS the page focuses this number box on load; while it has focus, keys
  // reach the keydown handler above. After leaving it, the user clicks it again ("Click here ...").
  // The box itself stays empty: only its placeholder text changes.

  var IDLE_TEXT = 'Click here to control the remote';
  var ACTIVE_TEXT = 'Remote active: use the keypad';

  keys.addEventListener('focus', function () {
    keys.placeholder = ACTIVE_TEXT;
    keys.value = '';
    renderHints(true);
  });
  keys.addEventListener('blur', function () {
    keys.placeholder = IDLE_TEXT;
    keys.value = '';
    renderHints(mode !== 't9');
  });
  // Backup for keys the browser types without a usable keydown (e.key "Unidentified"): read the
  // new characters, send them, and empty the box.
  keys.addEventListener('input', function () {
    var typed = keys.value;
    keys.value = '';
    for (var i = 0; i < typed.length; i++) handleKey(typed.charAt(i), false);
  });

  remote.addEventListener('click', function (e) {
    var el = e.target;
    while (el && el !== remote && !(el.getAttribute && el.getAttribute('data-key'))) el = el.parentNode;
    if (!el || el === remote) return;
    if (Date.now() - lastKeyAt < CLICK_AFTER_KEY_MS) return;
    press(el.getAttribute('data-key'), false);
  });

  bar.addEventListener('click', function (e) {
    var id = e.target && e.target.getAttribute && e.target.getAttribute('data-tv');
    if (e.target.blur) e.target.blur(); // keep Enter/Space from re-clicking it on laptops
    if (id) select(id);
  });

  // --- Start -----------------------------------------------------------------------------------

  var pollTimer = null;
  function startPolling() {
    if (pollTimer) return;
    loadTvs();
    pollTimer = setInterval(loadTvs, POLL_MS);
  }
  function stopPolling() {
    if (pollTimer) clearInterval(pollTimer);
    pollTimer = null;
  }
  document.addEventListener('visibilitychange', function () {
    if (document.hidden) stopPolling(); else startPolling();
  });

  setMode(mode);
  if (mode === 't9') keys.focus(); // after that, leaving the box is up to the user
  startPolling();
})();
