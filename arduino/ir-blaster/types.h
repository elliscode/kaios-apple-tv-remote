// Types and constants, in a header so the Arduino builder's generated prototypes can see them.
#pragma once
#include <Arduino.h>

enum Protocol : uint8_t { PROTO_SAMSUNG };

struct Button {
  const char *id;        // used in the API: POST /api/press/<id>
  const char *label;     // shown on the page
  const char *keysJson;  // keyboard keys (KeyboardEvent.key) that press it on the page
  Protocol protocol;
  uint16_t address;
  uint8_t command;
  const char *const *icon;  // flashed on the matrix when sent
};

const uint32_t STORE_MAGIC = 0x31425249;  // "IRB1"
const uint8_t MAX_SESSIONS = 16;           // the oldest is dropped when a 17th logs in
const size_t TOKEN_BYTES = 32;             // 64 hex characters

struct Store {
  uint32_t magic;
  uint8_t next;  // slot the next login goes into
  uint8_t used[MAX_SESSIONS];
  uint8_t token[MAX_SESSIONS][TOKEN_BYTES];
};
Store store;

struct Request {
  char method[8];
  char path[64];
  char cookieToken[TOKEN_BYTES * 2 + 1];
  char bearerToken[TOKEN_BYTES * 2 + 1];
  bool xBlaster;
  size_t contentLength;
  char body[256];
};

