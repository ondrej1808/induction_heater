/**
 * @file main.cpp
 * @brief ESP32 MiniKit: transparent Wi-Fi bridge TCP port 5025 <-> UART2 (IO16 RX, IO17 TX)
 *        to the Pico induction-heater controller (SCPI on its UART0, GP0/GP1, 115200 Bd).
 *
 * USB console (115200): "wifi <ssid> <password>" stores credentials in NVS and reconnects,
 * "status" prints IP / RSSI / client. Credentials are never compiled in.
 * Safety: when the TCP client disconnects, "OUTP OFF" is sent to the Pico.
 * mDNS name: heater.local
 */
#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Preferences.h>

static const int PIN_RX2 = 16;
static const int PIN_TX2 = 17;
static const uint16_t SCPI_PORT = 5025;

static WiFiServer server(SCPI_PORT);
static WiFiClient client;
static Preferences prefs;
static String usbLine;
static bool mdnsUp = false;

/**
 * @brief Start Wi-Fi station with credentials from NVS (if any).
 * @return nothing
 */
static void wifiStart() {
    prefs.begin("wifi", true);
    String ssid = prefs.getString("ssid", "");
    String pass = prefs.getString("pass", "");
    prefs.end();
    if (ssid.isEmpty()) {
        Serial.println("no Wi-Fi credentials: use  wifi <ssid> <password>");
        return;
    }
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setHostname("heater");
    WiFi.begin(ssid.c_str(), pass.c_str());
    Serial.printf("connecting to %s ...\n", ssid.c_str());
}

/**
 * @brief Print bridge status to the USB console.
 * @return nothing
 */
static void printStatus() {
    if (WiFi.status() == WL_CONNECTED)
        Serial.printf("Wi-Fi OK  IP %s  RSSI %d dBm  port %u  client %s\n",
                      WiFi.localIP().toString().c_str(), WiFi.RSSI(), SCPI_PORT,
                      client && client.connected() ? client.remoteIP().toString().c_str() : "-");
    else
        Serial.println("Wi-Fi not connected");
}

/**
 * @brief Handle one USB console command line.
 * @param line command text without line ending
 * @return nothing; may store credentials and restart Wi-Fi
 */
static void usbCommand(const String &line) {
    if (line.startsWith("wifi ")) {
        int sp = line.indexOf(' ', 5);
        String ssid = sp > 0 ? line.substring(5, sp) : line.substring(5);
        String pass = sp > 0 ? line.substring(sp + 1) : "";
        prefs.begin("wifi", false);
        prefs.putString("ssid", ssid);
        prefs.putString("pass", pass);
        prefs.end();
        Serial.println("saved");
        WiFi.disconnect();
        wifiStart();
    } else if (line == "status") {
        printStatus();
    } else if (line.length()) {
        Serial.println("commands: wifi <ssid> <password> | status");
    }
}

/**
 * @brief Arduino setup: USB console, UART2 to Pico, Wi-Fi, TCP server.
 * @return nothing
 */
void setup() {
    Serial.begin(115200);
    Serial2.begin(115200, SERIAL_8N1, PIN_RX2, PIN_TX2);
    delay(200);
    Serial.println("\nheater SCPI bridge (TCP 5025 <-> UART2)");
    WiFi.mode(WIFI_STA);   /* brings up lwIP before server.begin(), even without credentials */
    wifiStart();
    server.begin();
    server.setNoDelay(true);
}

/**
 * @brief Arduino loop: USB console, client accept, byte pumping both ways, mDNS.
 * @return nothing
 */
void loop() {
    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\n' || c == '\r') { usbLine.trim(); usbCommand(usbLine); usbLine = ""; }
        else if (usbLine.length() < 128) usbLine += c;
    }

    if (WiFi.status() == WL_CONNECTED && !mdnsUp) {
        mdnsUp = MDNS.begin("heater");
        if (mdnsUp) MDNS.addService("scpi-raw", "tcp", SCPI_PORT);
        printStatus();
    }

    if (server.hasClient()) {
        WiFiClient nc = server.available();
        if (client && client.connected()) { nc.println("busy"); nc.stop(); }
        else { client = nc; client.setNoDelay(true); Serial.println("client connected"); }
    }

    if (client) {
        if (!client.connected()) {
            Serial2.print("OUTP OFF\n");   /* safety: lost remote control -> heater off */
            client.stop();
            Serial.println("client gone -> OUTP OFF");
        } else {
            uint8_t buf[256];
            int n = client.available();
            if (n > 0) Serial2.write(buf, client.read(buf, min(n, (int)sizeof buf)));
            n = Serial2.available();
            if (n > 0) client.write(buf, Serial2.readBytes(buf, min(n, (int)sizeof buf)));
        }
    } else {
        while (Serial2.available()) Serial2.read();   /* drop Pico output with no client */
    }
}
