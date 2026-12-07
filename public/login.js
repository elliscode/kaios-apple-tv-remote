// Login page (copied from android-on-kaios) for KaiOS 3 / Gecko 84 and desktop browsers: XHR only (no fetch), ES5-style syntax.
// The 8-digit code is printed in the server log each time this page loads (from home only).
(function () {
  'use strict';

  var input = document.getElementById('code');
  var status = document.getElementById('status');
  var busy = false;

  input.focus();

  // Enter submits; so does typing the 8th digit, because touch keyboards often have no Enter.
  input.addEventListener('keydown', function (e) {
    if (e.key !== 'Enter') return;
    e.preventDefault();
    submit();
  });
  input.addEventListener('input', function () {
    if (input.value.replace(/\D/g, '').length === 8) submit();
  });

  function submit() {
    var code = input.value.replace(/\D/g, '');
    if (code.length !== 8) {
      status.textContent = 'Enter all 8 digits';
      return;
    }
    if (busy) return;
    busy = true;
    status.textContent = 'Checking...';
    var xhr = new XMLHttpRequest();
    xhr.open('POST', '/login', true);
    xhr.setRequestHeader('Content-Type', 'application/json');
    xhr.responseType = 'json';
    xhr.onloadend = function () {
      busy = false;
      if (xhr.status === 200 && xhr.response && xhr.response.ok) {
        status.textContent = 'OK';
        location.replace('/');
        return;
      }
      input.value = '';
      status.textContent = (xhr.response && xhr.response.error) || 'Login failed (' + xhr.status + ')';
    };
    xhr.send(JSON.stringify({ code: code }));
  }
})();
