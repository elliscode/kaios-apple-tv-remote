// Prototype: send Samsung TV volume codes from a Grove IR emitter on D3.
// Control it from the serial monitor (115200 baud):
//   +  volume up      -  volume down      m  mute
// Samsung32 protocol, address 0x07 (remote BN59-01315A).

#include <Arduino.h>
#define IR_SEND_PIN 3
#include <IRremote.hpp>

const uint16_t SAMSUNG_ADDR = 0x07;
const uint8_t CMD_VOL_UP = 0x07;
const uint8_t CMD_VOL_DOWN = 0x0B;
const uint8_t CMD_MUTE = 0x0F;

void send(uint8_t cmd, const char *name) {
  digitalWrite(LED_BUILTIN, HIGH);
  IrSender.sendSamsung(SAMSUNG_ADDR, cmd, 0);
  digitalWrite(LED_BUILTIN, LOW);
  Serial.print("sent ");
  Serial.println(name);
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  Serial.begin(115200);
  unsigned long start = millis();
  while (!Serial && millis() - start < 3000) {}
  IrSender.begin();
  Serial.println("IR volume prototype ready. Send + / - / m");
}

void loop() {
  if (!Serial.available()) return;
  char c = Serial.read();
  switch (c) {
    case '+': case '=': send(CMD_VOL_UP, "vol+"); break;
    case '-': case '_': send(CMD_VOL_DOWN, "vol-"); break;
    case 'm': case 'M': send(CMD_MUTE, "mute"); break;
    case '\n': case '\r': break;
    default: Serial.println("? use + - m");
  }
}
