// IR blaster: an Arduino Uno R4 WiFi that sends Samsung TV IR codes when asked over HTTP.
//
// Hardware: Grove IR emitter on D3 (Grove IR receiver on D2 later, for learning codes).
// Wi-Fi settings: copy secrets.example.h to secrets.h (git-ignored) and fill it in.
//
// Login: open http://<board IP>/ and an 8-digit code appears on the LED matrix. Typing it in gives
// a session cookie (browsers) or a bearer token (scripts, e.g. the Apple TV remote server).
// Sessions are kept in flash, so they survive a reboot. See README.md in this folder for the API.

#include <Arduino.h>
#include <EEPROM.h>
#include <SoftwareATSE.h>
#include <WiFiS3.h>
#define IR_SEND_PIN 3
#include <IRremote.hpp>

#include "display.h"
#include "types.h"
#include "page.h"
#include "secrets.h"

#ifndef HOSTNAME
#define HOSTNAME "ir-blaster"
#endif

// --- Buttons ---------------------------------------------------------------------------------
// Everything the API offers. The codes were learned from the BN59-01315A remote (Samsung32,
// address 0x07); the recording is codes/Samsung_BN59-01315A.json. The page lays the buttons out
// like that remote, matching them by id, so a new id here also needs a place in page.h.
// vol_up, vol_down and mute are used by the Apple TV remote server (server/ir.py): keep those ids.

#define SAMSUNG(cmd) PROTO_SAMSUNG, 0x07, cmd
#define NO_KEYS "[]"

const Button BUTTONS[] = {
  {"power",    "Power",       "[\"p\",\"P\"]",            SAMSUNG(0xE6), nullptr},
  {"source",   "Source",      "[\"s\",\"S\"]",            SAMSUNG(0x01), nullptr},
  {"num_1",    "1",           "[\"1\"]",                  SAMSUNG(0x04), nullptr},
  {"num_2",    "2",           "[\"2\"]",                  SAMSUNG(0x05), nullptr},
  {"num_3",    "3",           "[\"3\"]",                  SAMSUNG(0x06), nullptr},
  {"num_4",    "4",           "[\"4\"]",                  SAMSUNG(0x08), nullptr},
  {"num_5",    "5",           "[\"5\"]",                  SAMSUNG(0x09), nullptr},
  {"num_6",    "6",           "[\"6\"]",                  SAMSUNG(0x0A), nullptr},
  {"num_7",    "7",           "[\"7\"]",                  SAMSUNG(0x0C), nullptr},
  {"num_8",    "8",           "[\"8\"]",                  SAMSUNG(0x0D), nullptr},
  {"num_9",    "9",           "[\"9\"]",                  SAMSUNG(0x0E), nullptr},
  {"num_0",    "0",           "[\"0\"]",                  SAMSUNG(0x11), nullptr},
  {"dash",     "–",           NO_KEYS,                    SAMSUNG(0x23), nullptr},
  {"pre_ch",   "Pre-Ch",      NO_KEYS,                    SAMSUNG(0x13), nullptr},
  {"vol_up",   "Vol +",       "[\"+\",\"=\"]",            SAMSUNG(0x07), display::ICON_UP},
  {"vol_down", "Vol −",       "[\"-\",\"_\"]",            SAMSUNG(0x0B), display::ICON_DOWN},
  {"mute",     "Mute",        "[\"m\",\"M\"]",            SAMSUNG(0x0F), display::ICON_MUTE},
  {"ch_list",  "Ch list",     NO_KEYS,                    SAMSUNG(0x6B), nullptr},
  {"ch_up",    "Ch up",       "[\"PageUp\"]",             SAMSUNG(0x12), display::ICON_UP},
  {"ch_down",  "Ch down",     "[\"PageDown\"]",           SAMSUNG(0x10), display::ICON_DOWN},
  {"netflix",  "Netflix",     NO_KEYS,                    SAMSUNG(0xF3), nullptr},
  {"home",     "Home",        "[\"h\",\"H\"]",            SAMSUNG(0x79), nullptr},
  {"prime",    "Prime Video", NO_KEYS,                    SAMSUNG(0xF4), nullptr},
  {"hulu",     "Hulu",        NO_KEYS,                    SAMSUNG(0xBB), nullptr},
  {"guide",    "Guide",       "[\"g\",\"G\"]",            SAMSUNG(0x4F), nullptr},
  {"up",       "Up",          "[\"ArrowUp\"]",            SAMSUNG(0x60), display::ICON_UP},
  {"down",     "Down",        "[\"ArrowDown\"]",          SAMSUNG(0x61), display::ICON_DOWN},
  {"left",     "Left",        "[\"ArrowLeft\"]",          SAMSUNG(0x65), nullptr},
  {"right",    "Right",       "[\"ArrowRight\"]",         SAMSUNG(0x62), nullptr},
  {"select",   "Select",      "[\"Enter\"]",              SAMSUNG(0x68), nullptr},
  {"return",   "Return",      "[\"r\",\"R\",\"Escape\"]", SAMSUNG(0x58), nullptr},
  {"exit",     "Exit",        "[\"x\",\"X\"]",            SAMSUNG(0x2D), nullptr},
  {"red",      "A (red)",     NO_KEYS,                    SAMSUNG(0x6C), nullptr},
  {"green",    "B (green)",   NO_KEYS,                    SAMSUNG(0x14), nullptr},
  {"yellow",   "C (yellow)",  NO_KEYS,                    SAMSUNG(0x15), nullptr},
  {"blue",     "D (blue)",    NO_KEYS,                    SAMSUNG(0x16), nullptr},
  {"settings", "Settings",    NO_KEYS,                    SAMSUNG(0x1A), nullptr},
  {"info",     "Info",        "[\"i\",\"I\"]",            SAMSUNG(0x1F), nullptr},
  {"cc",       "CC/VD",       NO_KEYS,                    SAMSUNG(0x25), nullptr},
  {"stop",     "Stop",        NO_KEYS,                    SAMSUNG(0x46), nullptr},
  {"rewind",   "Rewind",      "[\",\",\"<\"]",            SAMSUNG(0x45), nullptr},
  {"play",     "Play",        NO_KEYS,                    SAMSUNG(0x47), nullptr},
  {"pause",    "Pause",       "[\" \"]",                  SAMSUNG(0x4A), nullptr},
  {"ff",       "Fast forward", "[\".\",\">\"]",           SAMSUNG(0x48), nullptr},
};
const size_t BUTTON_COUNT = sizeof BUTTONS / sizeof BUTTONS[0];

void sendButton(const Button &b) {
  switch (b.protocol) {
    case PROTO_SAMSUNG: IrSender.sendSamsung(b.address, b.command, 0); break;
  }
  display::flash(b.icon ? b.icon : display::ICON_DOT);
  Serial.print("sent ");
  Serial.println(b.id);
}

const Button *findButton(const char *id) {
  for (size_t i = 0; i < BUTTON_COUNT; i++)
    if (strcmp(BUTTONS[i].id, id) == 0) return &BUTTONS[i];
  return nullptr;
}

// --- Randomness ------------------------------------------------------------------------------
// From the ESP32-S3 Wi-Fi chip's hardware RNG. If it fails we refuse to log anyone in.

bool randomBytes(uint8_t *out, size_t n) { return SATSE.random(out, n) == 1; }

// --- Sessions (kept in the EEPROM emulation in data flash) -----------------------------------

void saveStore() { EEPROM.put(0, store); }

void loadStore() {
  EEPROM.get(0, store);
  if (store.magic != STORE_MAGIC || store.next >= MAX_SESSIONS) {
    memset(&store, 0, sizeof store);
    store.magic = STORE_MAGIC;
    saveStore();
  }
}

void revokeAll() {
  memset(store.used, 0, sizeof store.used);
  memset(store.token, 0, sizeof store.token);
  store.next = 0;
  saveStore();
  Serial.println("all sessions revoked");
}

uint8_t sessionCount() {
  uint8_t n = 0;
  for (uint8_t i = 0; i < MAX_SESSIONS; i++) n += store.used[i];
  return n;
}

bool parseToken(const char *hex, uint8_t out[TOKEN_BYTES]) {
  for (size_t i = 0; i < TOKEN_BYTES; i++) {
    uint8_t v = 0;
    for (int j = 0; j < 2; j++) {
      char c = hex[i * 2 + j];
      v <<= 4;
      if (c >= '0' && c <= '9') v |= c - '0';
      else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
      else return false;
    }
    out[i] = v;
  }
  return true;
}

void tokenHex(const uint8_t t[TOKEN_BYTES], char out[TOKEN_BYTES * 2 + 1]) {
  static const char H[] = "0123456789abcdef";
  for (size_t i = 0; i < TOKEN_BYTES; i++) {
    out[i * 2] = H[t[i] >> 4];
    out[i * 2 + 1] = H[t[i] & 15];
  }
  out[TOKEN_BYTES * 2] = 0;
}

// Slot of the session with this token, or -1. Constant time per slot.
int findSession(const uint8_t t[TOKEN_BYTES]) {
  int found = -1;
  for (uint8_t i = 0; i < MAX_SESSIONS; i++) {
    uint8_t diff = 0;
    for (size_t j = 0; j < TOKEN_BYTES; j++) diff |= store.token[i][j] ^ t[j];
    if (store.used[i] && diff == 0) found = i;
  }
  return found;
}

bool newSession(char hexOut[TOKEN_BYTES * 2 + 1]) {
  uint8_t t[TOKEN_BYTES];
  if (!randomBytes(t, TOKEN_BYTES)) return false;
  uint8_t slot = store.next;
  memcpy(store.token[slot], t, TOKEN_BYTES);
  store.used[slot] = 1;
  store.next = (slot + 1) % MAX_SESSIONS;
  saveStore();
  tokenHex(t, hexOut);
  return true;
}

// --- Login codes -----------------------------------------------------------------------------

const uint32_t CODE_TTL_MS = 5UL * 60 * 1000;
const uint8_t CODE_STARTS_PER_WINDOW = 10;  // codes shown per 10 minutes, so guessing is hopeless
const uint32_t CODE_WINDOW_MS = 10UL * 60 * 1000;

char pendingCode[9] = "";  // "" = none; one guess per code
IPAddress pendingIp;
uint32_t pendingAt = 0;
uint32_t windowAt = 0;
uint8_t windowStarts = 0;

void clearCode() {
  if (!pendingCode[0]) return;
  pendingCode[0] = 0;
  display::clear();
}

// --- HTTP ------------------------------------------------------------------------------------

WiFiServer server(80);


bool readLine(WiFiClient &c, char *buf, size_t n, uint32_t deadline) {
  size_t i = 0;
  while ((int32_t)(millis() - deadline) < 0) {
    if (!c.available()) {
      if (!c.connected()) return false;
      delay(1);
      continue;
    }
    char ch = c.read();
    if (ch == '\r') continue;
    if (ch == '\n') { buf[i] = 0; return true; }
    if (i < n - 1) buf[i++] = ch;  // overlong lines are truncated
  }
  return false;
}

// Copies the 64-hex-char token that follows `prefix` in `s`, if there is one.
void grabToken(const char *s, const char *prefix, char *out) {
  const char *p = strstr(s, prefix);
  if (!p) return;
  p += strlen(prefix);
  size_t n = 0;
  while (n < TOKEN_BYTES * 2 && isxdigit((unsigned char)p[n])) n++;
  if (n == TOKEN_BYTES * 2) { memcpy(out, p, n); out[n] = 0; }
}

bool readRequest(WiFiClient &c, Request &r) {
  memset(&r, 0, sizeof r);
  uint32_t deadline = millis() + 3000;
  char line[512];
  if (!readLine(c, line, sizeof line, deadline)) return false;
  char *sp1 = strchr(line, ' ');
  if (!sp1) return false;
  *sp1 = 0;
  char *path = sp1 + 1;
  char *sp2 = strchr(path, ' ');
  if (sp2) *sp2 = 0;
  char *q = strchr(path, '?');
  if (q) *q = 0;
  strncpy(r.method, line, sizeof r.method - 1);
  strncpy(r.path, path, sizeof r.path - 1);

  while (readLine(c, line, sizeof line, deadline) && line[0]) {
    if (strncasecmp(line, "Cookie:", 7) == 0) grabToken(line + 7, "irb_session=", r.cookieToken);
    else if (strncasecmp(line, "Authorization:", 14) == 0) grabToken(line + 14, "Bearer ", r.bearerToken);
    else if (strncasecmp(line, "X-Blaster:", 10) == 0) r.xBlaster = true;
    else if (strncasecmp(line, "Content-Length:", 15) == 0) r.contentLength = strtoul(line + 15, nullptr, 10);
  }
  size_t want = min(r.contentLength, sizeof r.body - 1), got = 0;
  while (got < want && (int32_t)(millis() - deadline) < 0) {
    if (c.available()) r.body[got++] = c.read();
    else if (!c.connected()) break;
    else delay(1);
  }
  r.body[got] = 0;
  return true;
}

const char *statusText(int status) {
  switch (status) {
    case 200: return "OK";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 429: return "Too Many Requests";
    default: return "Internal Server Error";
  }
}

void writeAll(WiFiClient &c, const char *data, size_t len) {
  while (len) {
    size_t n = min(len, (size_t)1024);
    size_t w = c.write((const uint8_t *)data, n);
    if (w == 0) return;
    data += w;
    len -= w;
  }
}

void respond(WiFiClient &c, int status, const char *type, const char *body, const char *extra = "") {
  size_t len = body ? strlen(body) : 0;
  char head[512];
  snprintf(head, sizeof head,
           "HTTP/1.1 %d %s\r\n"
           "Content-Type: %s\r\n"
           "Content-Length: %u\r\n"
           "Cache-Control: no-store\r\n"
           "X-Content-Type-Options: nosniff\r\n"
           "X-Frame-Options: DENY\r\n"
           "%s"
           "Connection: close\r\n\r\n",
           status, statusText(status), type, (unsigned)len, extra);
  writeAll(c, head, strlen(head));
  if (len) writeAll(c, body, len);
}

void json(WiFiClient &c, int status, const char *body, const char *extra = "") {
  respond(c, status, "application/json", body, extra);
}

void error(WiFiClient &c, int status, const char *message) {
  char body[160];
  snprintf(body, sizeof body, "{\"error\":\"%s\"}", message);
  json(c, status, body);
}

// The 8 digits of {"code":"12345678"}, or false.
bool bodyCode(const char *body, char out[9]) {
  const char *p = strstr(body, "\"code\"");
  if (!p) return false;
  p = strchr(p + 6, '"');
  if (!p) return false;
  p++;
  for (int i = 0; i < 8; i++) {
    if (!isdigit((unsigned char)p[i])) return false;
    out[i] = p[i];
  }
  out[8] = 0;
  return p[8] == '"';
}

// --- Routes ----------------------------------------------------------------------------------

void loginStart(WiFiClient &c, IPAddress ip) {
  uint32_t now = millis();
  if (now - windowAt > CODE_WINDOW_MS) { windowAt = now; windowStarts = 0; }
  if (windowStarts >= CODE_STARTS_PER_WINDOW) return error(c, 429, "Too many codes. Try again in a few minutes");
  uint32_t v;
  do {  // 4,200,000,000 is a multiple of 10^8, so this is unbiased
    if (!randomBytes((uint8_t *)&v, sizeof v)) return error(c, 500, "No random numbers available");
  } while (v >= 4200000000UL);
  windowStarts++;
  snprintf(pendingCode, sizeof pendingCode, "%08lu", (unsigned long)(v % 100000000UL));
  pendingIp = ip;
  pendingAt = now;
  display::showText(pendingCode, true);
  Serial.print("login code shown for ");
  Serial.println(ip);
  json(c, 200, "{\"ok\":true}");
}

void login(WiFiClient &c, const Request &r, IPAddress ip) {
  if (!pendingCode[0]) return error(c, 400, "No code is showing. Ask for a new one");
  if (ip != pendingIp) return error(c, 403, "That code was asked for by another device");
  char code[9];
  bool ok = bodyCode(r.body, code);
  uint8_t diff = 0;
  for (int i = 0; ok && i < 8; i++) diff |= code[i] ^ pendingCode[i];
  clearCode();  // one guess per code
  if (!ok || diff) {
    Serial.print("wrong code from ");
    Serial.println(ip);
    return error(c, 403, "Wrong code. Ask for a new one");
  }
  char token[TOKEN_BYTES * 2 + 1];
  if (!newSession(token)) return error(c, 500, "No random numbers available");
  Serial.print("new session for ");
  Serial.println(ip);
  char cookie[200], body[120];
  snprintf(cookie, sizeof cookie,
           "Set-Cookie: irb_session=%s; Path=/; Max-Age=315360000; HttpOnly; SameSite=Lax\r\n", token);
  // Scripts ask for the token with {"token":true}; browsers just get the cookie.
  if (strstr(r.body, "\"token\":true")) snprintf(body, sizeof body, "{\"ok\":true,\"token\":\"%s\"}", token);
  else strcpy(body, "{\"ok\":true}");
  json(c, 200, body, cookie);
}

void listButtons(WiFiClient &c) {
  static char body[4096];  // the 44 buttons need about 2 KB
  size_t n = snprintf(body, sizeof body, "{\"buttons\":[");
  for (size_t i = 0; i < BUTTON_COUNT && n < sizeof body; i++) {
    const Button &b = BUTTONS[i];
    n += snprintf(body + n, sizeof body - n, "%s{\"id\":\"%s\",\"label\":\"%s\",\"keys\":%s}",
                  i ? "," : "", b.id, b.label, b.keysJson);
  }
  if (n + 3 > sizeof body) return error(c, 500, "Button list too long for its buffer");
  snprintf(body + n, sizeof body - n, "]}");
  json(c, 200, body);
}

void handle(WiFiClient &c) {
  Request r;
  if (!readRequest(c, r)) return;
  IPAddress ip = c.remoteIP();
  bool get = strcmp(r.method, "GET") == 0, post = strcmp(r.method, "POST") == 0;

  // Who is asking. A bearer token is for scripts; a cookie only counts on POSTs that also carry
  // X-Blaster, which another website's page can't add (no CORS here), so no CSRF.
  uint8_t t[TOKEN_BYTES];
  int slot = -1;
  bool viaCookie = false;
  if (r.bearerToken[0] && parseToken(r.bearerToken, t)) slot = findSession(t);
  else if (r.cookieToken[0] && parseToken(r.cookieToken, t)) { slot = findSession(t); viaCookie = true; }
  bool authed = slot >= 0 && (!viaCookie || get || r.xBlaster);

  if (get && strcmp(r.path, "/") == 0) return respond(c, 200, "text/html; charset=utf-8", PAGE_HTML);
  if (get && strcmp(r.path, "/api/health") == 0) return json(c, 200, "{\"name\":\"ir-blaster\",\"ok\":true}");

  if (strncmp(r.path, "/api/login", 10) == 0 || strcmp(r.path, "/api/logout") == 0) {
    if (!post) return error(c, 405, "Use POST");
    if (!r.xBlaster) return error(c, 403, "Missing X-Blaster header");
    if (strcmp(r.path, "/api/login/start") == 0) return loginStart(c, ip);
    if (strcmp(r.path, "/api/login") == 0) return login(c, r, ip);
    if (strcmp(r.path, "/api/logout") == 0) {
      if (slot >= 0) { store.used[slot] = 0; memset(store.token[slot], 0, TOKEN_BYTES); saveStore(); }
      return json(c, 200, "{\"ok\":true}", "Set-Cookie: irb_session=; Path=/; Max-Age=0; HttpOnly; SameSite=Lax\r\n");
    }
    return error(c, 404, "Not found");
  }

  if (strncmp(r.path, "/api/", 5) != 0) return error(c, 404, "Not found");
  if (!authed) return error(c, 401, "Log in first");

  if (strcmp(r.path, "/api/buttons") == 0) {
    if (!get) return error(c, 405, "Use GET");
    return listButtons(c);
  }
  if (strncmp(r.path, "/api/press/", 11) == 0) {
    if (!post) return error(c, 405, "Use POST");
    const Button *b = findButton(r.path + 11);
    if (!b) return error(c, 404, "No such button");
    sendButton(*b);
    return respond(c, 204, "text/plain", nullptr);
  }
  error(c, 404, "Not found");
}

// --- Wi-Fi -----------------------------------------------------------------------------------

uint32_t wifiCheckAt = 0;

void connectWifi() {
  display::drawIcon(display::ICON_DOT);
  Serial.print("joining ");
  Serial.println(WIFI_SSID);
  WiFi.setHostname(HOSTNAME);
  while (WiFi.begin(WIFI_SSID, WIFI_PASSWORD) != WL_CONNECTED) {
    Serial.println("  failed, retrying in 5 s");
    delay(5000);
  }
  // DHCP can take a moment to fill in the address after joining.
  for (int i = 0; i < 50 && WiFi.localIP() == IPAddress(0, 0, 0, 0); i++) delay(100);
  server.begin();
  char ip[20];
  snprintf(ip, sizeof ip, "%s", WiFi.localIP().toString().c_str());
  Serial.print("ready at http://");
  Serial.println(ip);
  display::showText(ip, false, 1200);  // show the address once
}

// --- Serial commands (USB, 115200): + - m send, i prints the IP, R revokes all sessions -----

void serialCommands() {
  if (!Serial.available()) return;
  char ch = Serial.read();
  switch (ch) {
    case '+': sendButton(*findButton("vol_up")); break;
    case '-': sendButton(*findButton("vol_down")); break;
    case 'm': sendButton(*findButton("mute")); break;
    case 'i':
      Serial.print("http://");
      Serial.print(WiFi.localIP());
      Serial.print("/  sessions: ");
      Serial.println(sessionCount());
      break;
    case 'R': revokeAll(); break;
  }
}

// --- Main ------------------------------------------------------------------------------------

void setup() {
  Serial.begin(115200);
  uint32_t start = millis();
  while (!Serial && millis() - start < 2000) {}
  display::begin();
  IrSender.begin();
  loadStore();
  Serial.print("IR blaster, sessions stored: ");
  Serial.println(sessionCount());
  if (WiFi.status() == WL_NO_MODULE) {
    Serial.println("Wi-Fi module not found");
    while (true) delay(1000);
  }
  Serial.print("Wi-Fi firmware ");
  Serial.println(WiFi.firmwareVersion());
  uint8_t probe[4];
  if (!randomBytes(probe, sizeof probe))
    Serial.println("WARNING: no hardware random numbers, so logins are refused. Update the Wi-Fi "
                   "firmware (Arduino IDE: Tools > Firmware Updater); 0.2.1 lacks them, 0.6.1 works.");
  connectWifi();
}

void loop() {
  display::tick();
  serialCommands();

  if (pendingCode[0] && millis() - pendingAt > CODE_TTL_MS) clearCode();

  if (millis() - wifiCheckAt > 10000) {
    wifiCheckAt = millis();
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("Wi-Fi lost, reconnecting");
      WiFi.disconnect();
      connectWifi();
    }
  }

  WiFiClient client = server.available();
  if (client) {
    handle(client);
    client.flush();
    client.stop();
  }
}
