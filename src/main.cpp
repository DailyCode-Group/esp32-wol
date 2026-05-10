#include "Client.h"
#include "HardwareSerial.h"
#include "Stream.h"
#include "WiFiClient.h"
#include "env.h"
#include "esp32-hal.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <cstdint>

// GND -> TIP
// INPUT -> SLEEVE
#define BUTTON_PIN 4
#define ROTARY_ENCODER_BUTTON 27
#define ROTARY_CLK 25
#define ROTARY_DT 26

unsigned long startTime;
unsigned long endTime;

// volatile int  = 0;
volatile int lastEncoded = 0;

int status = WL_IDLE_STATUS; // the Wifi radio's status

// UDP broadcast address and port

typedef enum { UP, DOWN, NONE } VolumeControl;

volatile VolumeControl volumeControl = NONE;
volatile unsigned long lastInterruptTime = 0;

IPAddress espIp(staticIpEsp);        // static assigned IP of ESP module
IPAddress gatewayAddress(gatewayIp); // IP of the gateway (router ip address)
IPAddress subnetMaskIp(subnetMask);  // IP subnet of network to connect to.

WiFiUDP udp;
WiFiClient client;

void initWiFi() {
  if (WiFi.status() == WL_CONNECTED) {
#ifdef DEV_MODE
    Serial.println("WiFi already connected!");
#endif
    return;
  }
  if (!WiFi.config(espIp, gatewayAddress, subnetMaskIp)) {
#ifdef DEV_MODE
    Serial.println("STA Failed to configure");
#endif
  }
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  // WiFi.begin(ssid, password, wifiChannel, bssid); -- no longer in use.
  // Activate only if required.

#ifdef DEV_MODE
  Serial.print("Connecting to WiFi ..");
#endif

  unsigned int counter = 0;
  while (WiFi.status() != WL_CONNECTED) {
    counter++;
    delay(5);
    if (counter == 50) {
      counter = 0;

#ifdef DEV_MODE
      Serial.print('.');
#endif
    }
  }

  Serial.println(WiFi.localIP());
#ifdef DEV_MODE
  Serial.println(WiFi.localIP());
#endif
}

/**
 * Create and send the magic packet to the passed Mac Address
 */
void sendWOL(const byte *macAddress) {

#ifdef DEV_MODE
  Serial.println("Sending WOL Packet... ");

#endif
  byte magicPacket[102];        // 6 bytes of 0xFF + 16 * 6 bytes of MAC
  memset(magicPacket, 0xFF, 6); // First 6 bytes are 0xFF
  for (int i = 6; i < 102; i++) {
    magicPacket[i] = macAddress[(i - 6) % 6];
  }

  // Send the magic packet over UDP
  udp.beginPacket(broadcastIP, wolPort);
  udp.write(magicPacket, sizeof(magicPacket));
  udp.endPacket();

#ifdef DEV_MODE
  Serial.println("Sent WOL Packet... ");
#endif
}

void sendWOLcommands() {
  initWiFi();
  sendWOL(targetMac);
}

void sendVolumeChange(const char *command) {
  initWiFi();
  if (client.connect("10.0.0.4", 23)) {
    Serial.print("Connected to reciever! Mock send command: ");
    Serial.println(command);
    client.write(command);
    client.flush();
  }
  client.stop();
}

void IRAM_ATTR readEncoder() {
    unsigned long now = millis();

    // ignore interrupts within 2000 µs (2 ms)
    if (now - lastInterruptTime < 5) {
        return;
    }

    lastInterruptTime = now;

  int MSB = digitalRead(ROTARY_CLK);
  int LSB = digitalRead(ROTARY_DT);

  int encoded = (MSB << 1) | LSB;
  int sum = (lastEncoded << 2) | encoded;

  if (sum == 0b1101 || sum == 0b0100 || sum == 0b0010 || sum == 0b1011) {
    volumeControl = DOWN;
  } else if (sum == 0b1110 || sum == 0b0111 || sum == 0b0001 || sum == 0b1000) {
    volumeControl = UP;
  } else {
    volumeControl = NONE;
  }

  lastEncoded = encoded;
}

// void readEncoder() {
//   int MSB = digitalRead(ROTARY_CLK);
//   int LSB = digitalRead(ROTARY_DT);

//   int encoded = (MSB << 1) | LSB;
//   int sum = (lastEncoded << 2) | encoded;

//   // if (sum == 0b1101 || sum == 0b0100 || sum == 0b0010 || sum == 0b1011)
//   //   counter++;
//   // if (sum == 0b1110 || sum == 0b0111 || sum == 0b0001 || sum == 0b1000)
//   //   counter--;

//   // if (sum == 0b1011)
//   //   counter++;
//   // if (sum == 0b1000)
//   //   counter--;

//   if (sum == 0b1101 || sum == 0b0100 || sum == 0b0010 || sum == 0b1011) {
//     volumeControl = DOWN;
//   } else if (sum == 0b1110 || sum == 0b0111 || sum == 0b0001 || sum ==
//   0b1000) {
//     volumeControl = UP;
//   } else {
//     volumeControl = NONE;
//   }

//   lastEncoded = encoded;
// }

// int8_t readEncoder() {
//   int MSB = digitalRead(ROTARY_CLK);
//   int LSB = digitalRead(ROTARY_DT);

//   int encoded = (MSB << 1) | LSB;
//   int sum = (lastEncoded << 2) | encoded;

//   // if (sum == 0b1101 || sum == 0b0100 || sum == 0b0010 || sum == 0b1011)
//   //   counter++;
//   // if (sum == 0b1110 || sum == 0b0111 || sum == 0b0001 || sum == 0b1000)
//   //   counter--;

//   lastEncoded = encoded;

//   if (sum == 0b1011)
//     return -1;
//   if (sum == 0b1000)
//     return +1;

//   return 0;

// }

void setup() {
  setCpuFrequencyMhz(80);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(ROTARY_ENCODER_BUTTON, INPUT_PULLUP);


  // Initialize serial and wait for port to open. Only used in development mode.

#ifdef DEV_MODE
  Serial.begin(9600);
  delay(500);
  Serial.println("Starting Chip!");
#endif

  {
    startTime = millis();
    initWiFi();
    endTime = millis();

#ifdef DEV_MODE
    Serial.print("Connected WIFI after (ms): ");
    Serial.println(endTime - startTime);
#endif

    delay(500);
    // only start Interrupt processing now to avoid sending a command without input
    attachInterrupt(digitalPinToInterrupt(ROTARY_CLK), readEncoder, CHANGE);
    attachInterrupt(digitalPinToInterrupt(ROTARY_DT), readEncoder, CHANGE);
  }
}

void loop() {
  if (digitalRead(BUTTON_PIN) == LOW) {
    sendWOLcommands();
    delay(250);
  }

  if (digitalRead(ROTARY_ENCODER_BUTTON) == LOW) {

#ifdef DEV_MODE
    Serial.println("Detechted Rotary encoder button press!");
#endif
sendVolumeChange("PWON\rSITV\rZ2OFF\r");
    delay(250);
  }

   

  switch (volumeControl) {
  case UP:
    Serial.println("Volume was turned up");
    sendVolumeChange("MVUP\r");
    delay(25);
    break;
  case DOWN:
    Serial.println("Volume was turned down");
    sendVolumeChange("MVDOWN\r");
    delay(25);
    break;
  case NONE:
    break;
  }
  volumeControl = NONE;
  // if (val == 1) {
  //   Serial.println("Volume was turned down");
  // } else if (counter < last) {
  //   Serial.println("Volume was turned up");
  // }
  //   // detect change on A
  // if (counter != last) {

  //   Serial.println(counter);

  //   last = counter;
  //   delay(250);
  // }
}
