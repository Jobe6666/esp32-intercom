// ESP32 push-to-talk intercom with Home Assistant (MQTT) integration.
//
// Audio goes directly between units over UDP on the local network.
// MQTT is used for Home Assistant entities, for units to learn each other's
// IP address and caller name, and for the time and room temperature shown on
// the screen. If the broker is down, units fall back to UDP broadcast, so the
// intercom keeps working without Home Assistant.

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include <driver/i2s.h>
#include <sys/time.h>
#include <time.h>
#include "config.h"
#include "display.h"

#ifndef UNIT_ID
#error "UNIT_ID is not set - build with one of the environments in platformio.ini"
#endif
#define STR_(x) #x
#define STR(x) STR_(x)

static const int      SAMPLE_RATE = 16000;
static const int      CHUNK       = 320;     // samples per packet (20 ms)
static const uint16_t AUDIO_PORT  = 3333;
static const uint8_t  HEADER[4]   = {'I', 'C', 1, 0};
static const uint32_t RX_IDLE_MS  = 300;     // gap that ends an incoming call
static const int      MAX_PEERS   = 8;
// Playback cushion: at the start of each incoming call the speaker is given
// this many 20 ms chunks of silence before the voice, so packets that arrive
// in uneven bursts (common for the first second after the WiFi has been
// quiet) still play smoothly. Costs that much delay.
static const int      CUSHION_CHUNKS = 6;    // 120 ms
static const int      SPK_BUFFERS    = 12;   // 240 ms of speaker buffer
// While idle, send each peer a tiny packet this often so the WiFi link and
// network addresses stay fresh and the first call after a quiet spell is clean.
static const uint32_t KEEPALIVE_MS   = 20000;
static const int      NAME_LEN    = 48;      // bytes, room for 20 UTF-8 characters

static const i2s_port_t MIC_PORT = I2S_NUM_0;
static const i2s_port_t SPK_PORT = I2S_NUM_1;

struct Peer {
  bool      used;
  char      id[24];
  bool      hasIp;
  IPAddress ip;
  char      name[NAME_LEN];
  bool      offline;        // its MQTT status says offline (e.g. unplugged)
};

static const char *unitId = STR(UNIT_ID);
static char unitName[48];          // "Office Intercom", shown in Home Assistant
static char defaultCaller[24];     // "Office"
static char callerName[NAME_LEN];  // what other units show when this one talks
static char baseTopic[48];

static WiFiClient   wifiClient;
static PubSubClient mqtt(wifiClient);
static WiFiUDP      udp;
static Preferences  prefs;

static Peer     peers[MAX_PEERS];
static bool     netReady       = false;
static bool     talking        = false;
static bool     receiving      = false;
static bool     dnd            = false;
static bool     screenOn       = true;
static uint8_t  volume         = DEFAULT_VOLUME;
static bool     chimeRequested = false;
static uint32_t lastRxMs       = 0;
static uint32_t lastMqttTryMs  = 0;
static bool     mqttTried      = false;
static char     rxCaller[NAME_LEN] = "";

static int32_t micRaw[CHUNK];
static int32_t micRawMin = 0, micRawMax = 0;   // raw mic values seen, for the mic test log
static int     micBytes = 0;
static int16_t pcm[CHUNK];
static int16_t stereo[CHUNK * 2];
static uint8_t packet[sizeof(HEADER) + CHUNK * 2];

// ---------------------------------------------------------------- audio I/O

static void setupMic() {
  i2s_config_t cfg = {};
  cfg.mode                 = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX);
  cfg.sample_rate          = SAMPLE_RATE;
  cfg.bits_per_sample      = I2S_BITS_PER_SAMPLE_32BIT;
  cfg.channel_format       = MIC_CHANNEL;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.intr_alloc_flags     = ESP_INTR_FLAG_LEVEL1;
  cfg.dma_buf_count        = 10;     // 200 ms, covers pauses for screen redraws
  cfg.dma_buf_len          = CHUNK;
  i2s_driver_install(MIC_PORT, &cfg, 0, NULL);

  i2s_pin_config_t pins = {};
  pins.mck_io_num   = I2S_PIN_NO_CHANGE;
  pins.bck_io_num   = PIN_MIC_SCK;
  pins.ws_io_num    = PIN_MIC_WS;
  pins.data_out_num = I2S_PIN_NO_CHANGE;
  pins.data_in_num  = PIN_MIC_SD;
  i2s_set_pin(MIC_PORT, &pins);
  // The INMP441 only drives SD during its own channel's half of each frame;
  // the datasheet asks for a pull-down so the line doesn't float otherwise.
  gpio_pulldown_en((gpio_num_t)PIN_MIC_SD);
  gpio_pullup_dis((gpio_num_t)PIN_MIC_SD);
}

static void setupSpeaker() {
  i2s_config_t cfg = {};
  cfg.mode                 = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
  cfg.sample_rate          = SAMPLE_RATE;
  cfg.bits_per_sample      = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format       = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.intr_alloc_flags     = ESP_INTR_FLAG_LEVEL1;
  cfg.dma_buf_count        = SPK_BUFFERS;   // room for the start-of-call cushion
  cfg.dma_buf_len          = CHUNK;
  cfg.tx_desc_auto_clear   = true;   // play silence, not noise, when no audio is queued
  i2s_driver_install(SPK_PORT, &cfg, 0, NULL);

  i2s_pin_config_t pins = {};
  pins.mck_io_num   = I2S_PIN_NO_CHANGE;
  pins.bck_io_num   = PIN_AMP_BCLK;
  pins.ws_io_num    = PIN_AMP_LRC;
  pins.data_out_num = PIN_AMP_DIN;
  pins.data_in_num  = I2S_PIN_NO_CHANGE;
  i2s_set_pin(SPK_PORT, &pins);
}

// The amp is switched off through its SD pin whenever nothing is playing, so
// it can't hum or buzz between calls.
static const uint32_t AMP_OFF_MS = 500;   // after the last sound, allows the queue to drain
static bool     ampOn       = false;
static uint32_t lastPlayMs  = 0;

static void setAmp(bool on) {
#ifdef PIN_AMP_SD
  if (on == ampOn) return;
  ampOn = on;
  digitalWrite(PIN_AMP_SD, on ? HIGH : LOW);
  if (on) delay(2);                       // amp start-up time
#endif
}

static void setupAmpPower() {
#ifdef PIN_AMP_SD
  pinMode(PIN_AMP_SD, OUTPUT);
  digitalWrite(PIN_AMP_SD, LOW);
#endif
}

static void ampIdleOff() {
  if (ampOn && millis() - lastPlayMs > AMP_OFF_MS) setAmp(false);
}

// Bass cut before the speaker. A small speaker can't reproduce the low end of
// a voice and distorts trying to; removing it keeps speech clear and loses
// nothing that matters for understanding it (phones do the same).
static const float HIGHPASS_HZ = 300.0f;
static float hpB0, hpB1, hpB2, hpA1, hpA2;
static float hpX1 = 0, hpX2 = 0, hpY1 = 0, hpY2 = 0;

static void setupHighpass() {   // second-order Butterworth
  float w = 2.0f * PI * HIGHPASS_HZ / SAMPLE_RATE;
  float alpha = sinf(w) / sqrtf(2.0f);
  float c = cosf(w);
  float a0 = 1.0f + alpha;
  hpB0 = (1.0f + c) / 2.0f / a0;
  hpB1 = -(1.0f + c) / a0;
  hpB2 = hpB0;
  hpA1 = -2.0f * c / a0;
  hpA2 = (1.0f - alpha) / a0;
}

static float highpass(float x) {
  float y = hpB0 * x + hpB1 * hpX1 + hpB2 * hpX2 - hpA1 * hpY1 - hpA2 * hpY2;
  hpX2 = hpX1; hpX1 = x;
  hpY2 = hpY1; hpY1 = y;
  return y;
}

// With the boost, loud moments can exceed what the amp can be sent. Instead
// of clipping them harshly, round them off smoothly above 75% of full scale.
// Samples played, and how many of them the limiter had to round off (logged
// per call: a high share means the incoming audio is too hot and distorts).
static uint32_t playedSamples = 0, limitedSamples = 0;

static float softLimit(float x) {
  const float knee = 24576.0f;            // 75% of full scale
  const float room = 32767.0f - knee;
  float a = fabsf(x);
  playedSamples++;
  if (a <= knee) return x;
  limitedSamples++;
  float over = a - knee;
  float limited = knee + over / (1.0f + over / room);   // approaches full scale
  return x < 0 ? -limited : limited;
}

// Play mono samples on the speaker at the current volume.
static void playAudio(const int16_t *samples, int count) {
  setAmp(true);
  lastPlayMs = millis();
  if (count > CHUNK) count = CHUNK;
  const float gain = SPEAKER_BOOST * volume / 100.0f;
  for (int i = 0; i < count; i++) {
    float f = softLimit(highpass(samples[i]) * gain);
    int16_t s = (int16_t)f;
    stereo[2 * i]     = s;
    stereo[2 * i + 1] = s;
  }
  size_t written;
  i2s_write(SPK_PORT, stereo, count * 4, &written, pdMS_TO_TICKS(100));
}

// Read one 20 ms chunk from the mic into pcm[].
static void readMic() {
  size_t bytes = 0;
  i2s_read(MIC_PORT, micRaw, sizeof(micRaw), &bytes, portMAX_DELAY);
  int count = bytes / 4;
  micBytes += bytes;
  for (int i = 0; i < CHUNK; i++) {
    if (i < count) {
      if (micRaw[i] < micRawMin) micRawMin = micRaw[i];
      if (micRaw[i] > micRawMax) micRawMax = micRaw[i];
    }
    int32_t s = (i < count) ? (micRaw[i] >> MIC_SHIFT) : 0;
    if (s > 32767) s = 32767;
    if (s < -32768) s = -32768;
    pcm[i] = (int16_t)s;
  }
}

// Throw away mic audio captured before the talker was meant to speak.
static void flushMic() {
  size_t bytes;
  do {
    i2s_read(MIC_PORT, micRaw, sizeof(micRaw), &bytes, 0);
  } while (bytes > 0);
}

// -------------------------------------------------------------------- peers

static Peer *findPeer(const char *id, bool create) {
  for (int i = 0; i < MAX_PEERS; i++) {
    if (peers[i].used && strcmp(peers[i].id, id) == 0) return &peers[i];
  }
  if (!create) return nullptr;
  for (int i = 0; i < MAX_PEERS; i++) {
    if (!peers[i].used) {
      memset(&peers[i], 0, sizeof(Peer));
      peers[i].used = true;
      strlcpy(peers[i].id, id, sizeof(peers[i].id));
      return &peers[i];
    }
  }
  return nullptr;   // table full
}

// Display name for the unit at this address.
static void callerForAddress(IPAddress ip, char *out, size_t size) {
  for (int i = 0; i < MAX_PEERS; i++) {
    if (!peers[i].used || !peers[i].hasIp || peers[i].ip != ip) continue;
    if (peers[i].name[0]) {
      strlcpy(out, peers[i].name, size);
    } else {
      strlcpy(out, peers[i].id, size);   // no name yet: use the room id
      out[0] = toupper(out[0]);
    }
    return;
  }
  strlcpy(out, "Another room", size);
}

// ------------------------------------------------------------------ network

static bool sendTo(IPAddress ip, int length) {
  if (!udp.beginPacket(ip, AUDIO_PORT)) return false;
  udp.write(packet, length);
  return udp.endPacket();
}

// A unit that's switched off can't be reached, and sending to it anyway fills
// the network buffers until every send fails. Skip units whose MQTT status
// says offline. A failed send to a live unit (a brief WiFi hiccup) is just a
// dropped packet; keep sending.
static bool peerReachable(Peer &p) {
  return p.used && p.hasIp && !p.offline;
}

// Packets sent and failed during the current call, for the log.
static uint32_t callSent = 0, callFailed = 0;

static void sendToPeer(Peer &p, int length) {
  if (sendTo(p.ip, length)) callSent++;
  else callFailed++;
}

// While idle, send each peer a header-only packet now and then. Receivers
// ignore it (no audio in it), but it keeps both units' network address
// lookups and the router's WiFi tuning for them fresh, so the first call after
// a quiet spell doesn't arrive in garbled bursts.
static void keepPeersWarm() {
  static uint32_t lastMs = 0;
  if (!netReady || millis() - lastMs < KEEPALIVE_MS) return;
  lastMs = millis();
  memcpy(packet, HEADER, sizeof(HEADER));
  for (int i = 0; i < MAX_PEERS; i++) {
    if (peerReachable(peers[i])) sendTo(peers[i].ip, sizeof(HEADER));
  }
}

// Send mono samples to every other unit.
static void sendAudio(const int16_t *samples, int count) {
  if (!netReady) return;
  memcpy(packet, HEADER, sizeof(HEADER));
  memcpy(packet + sizeof(HEADER), samples, count * 2);
  int length = sizeof(HEADER) + count * 2;

  bool knownPeers = false;
  for (int i = 0; i < MAX_PEERS; i++) {
    if (peers[i].used && peers[i].hasIp && !peers[i].offline) knownPeers = true;
    if (peerReachable(peers[i])) sendToPeer(peers[i], length);
  }
  // No other units known from MQTT (e.g. Home Assistant is down): broadcast so
  // the intercom still works.
  if (!knownPeers) {
    if (sendTo(WiFi.broadcastIP(), length)) callSent++;
    else callFailed++;
  }
}

// Two-tone chime. With toPeers it also plays on the other units, which is how
// a call announces itself; the local copy tells the talker when to speak.
static void chime(bool toPeers) {
  static const int freqs[2] = {880, 1175};
  static const int chunksPerTone = 6;   // 120 ms each
  TickType_t wake = xTaskGetTickCount();
  for (int t = 0; t < 2; t++) {
    float phase = 0;
    float step = 2.0f * PI * freqs[t] / SAMPLE_RATE;
    for (int c = 0; c < chunksPerTone; c++) {
      for (int i = 0; i < CHUNK; i++) {
        float gain = 7000.0f;
        if (c == 0) gain *= (float)i / CHUNK;                       // fade in
        if (c == chunksPerTone - 1) gain *= 1.0f - (float)i / CHUNK; // fade out
        pcm[i] = (int16_t)(gain * sinf(phase));
        phase += step;
        if (phase > 2.0f * PI) phase -= 2.0f * PI;
      }
      if (toPeers) sendAudio(pcm, CHUNK);
      playAudio(pcm, CHUNK);
      vTaskDelayUntil(&wake, pdMS_TO_TICKS(20));
    }
  }
}

// Packets received in the current incoming call, for the log.
static uint32_t rxPackets = 0, rxStartMs = 0, rxMaxGapMs = 0;

// Play whatever audio packets have arrived.
static void receiveAudio() {
  int length;
  while ((length = udp.parsePacket()) > 0) {
    IPAddress from = udp.remoteIP();
    int got = udp.read(packet, sizeof(packet));
    if (from == WiFi.localIP()) continue;                 // our own broadcast
    if (got <= (int)sizeof(HEADER)) continue;
    if (memcmp(packet, HEADER, 3) != 0) continue;         // not an intercom packet
    if (dnd) continue;

    uint32_t now = millis();
    if (now - lastRxMs > RX_IDLE_MS) {
      // Start of a call: note who it's from, and queue the cushion of
      // silence so packets that arrive in bursts still play smoothly.
      callerForAddress(from, rxCaller, sizeof(rxCaller));
      rxPackets = 0;
      rxStartMs = now;
      rxMaxGapMs = 0;
      memset(pcm, 0, sizeof(pcm));
      for (int i = 0; i < CUSHION_CHUNKS; i++) playAudio(pcm, CHUNK);
      playedSamples = limitedSamples = 0;
    } else if (now - lastRxMs > rxMaxGapMs) {
      rxMaxGapMs = now - lastRxMs;
    }
    lastRxMs = millis();
    receiving = true;
    rxPackets++;

    int count = (got - sizeof(HEADER)) / 2;
    if (count > CHUNK) count = CHUNK;
    memcpy(pcm, packet + sizeof(HEADER), count * 2);
    playAudio(pcm, count);
  }
}

// Discard incoming audio while we are the one talking.
static void discardIncoming() {
  while (udp.parsePacket() > 0) udp.flush();
}

// Mic test, for checking one unit on its own: records a few seconds from the
// mic, then plays it back on the speaker. Started from Home Assistant.
static const int MIC_TEST_CHUNKS = 150;   // 3 seconds
static bool micTestRequested = false;

static void runMicTest() {
  int16_t *rec = (int16_t *)malloc(MIC_TEST_CHUNKS * CHUNK * sizeof(int16_t));
  if (!rec) {
    Serial.println("Mic test: not enough memory");
    return;
  }

  displayUpdate(DISPLAY_MIC_RECORD, "");
  chime(false);
  delay(150);                       // let the chime finish before recording
  flushMic();

  int peak = 0;
  int64_t sumSquares = 0;
  micRawMin = micRawMax = 0;
  micBytes = 0;
  for (int c = 0; c < MIC_TEST_CHUNKS; c++) {
    readMic();
    memcpy(rec + c * CHUNK, pcm, sizeof(pcm));
    for (int i = 0; i < CHUNK; i++) {
      int v = abs((int)pcm[i]);
      if (v > peak) peak = v;
      sumSquares += (int32_t)pcm[i] * pcm[i];
    }
  }
  int rms = (int)sqrt((double)sumSquares / (MIC_TEST_CHUNKS * CHUNK));
  int percent = peak * 100 / 32767;
  Serial.printf("Mic test: peak %d (%d%%), average %d\n", peak, percent, rms);
  Serial.printf("Mic test: %d bytes read, raw values %ld to %ld\n",
                micBytes, (long)micRawMin, (long)micRawMax);
  Serial.print("Mic test: last raw samples");
  for (int i = 0; i < 16; i++) Serial.printf(" %08lx", (unsigned long)micRaw[i]);
  Serial.println();

  char level[24];
  if (peak < 30) snprintf(level, sizeof(level), "No sound from mic");
  else if (peak >= 32000) snprintf(level, sizeof(level), "Level %d%% - too loud", percent);
  else snprintf(level, sizeof(level), "Level %d%%", percent);
  displayUpdate(DISPLAY_MIC_PLAYBACK, level);

  for (int c = 0; c < MIC_TEST_CHUNKS; c++) playAudio(rec + c * CHUNK, CHUNK);
  free(rec);

  delay(1500);                      // leave the level on screen
  discardIncoming();                // anything that arrived meanwhile is stale
}

// --------------------------------------------------------------------- MQTT

static void publishState(const char *name, const char *value, bool retain = true) {
  if (!mqtt.connected()) return;
  char topic[80];
  snprintf(topic, sizeof(topic), "%s/%s", baseTopic, name);
  mqtt.publish(topic, value, retain);
}

static void publishVolume() {
  char value[8];
  snprintf(value, sizeof(value), "%d", volume);
  publishState("volume", value);
}

static void publishDiscovery(const char *component, const char *object,
                             const char *name, const char *extra) {
  char topic[112];
  char payload[700];
  snprintf(topic, sizeof(topic), "homeassistant/%s/intercom_%s/%s/config",
           component, unitId, object);
  snprintf(payload, sizeof(payload),
           "{\"name\":\"%s\",\"uniq_id\":\"intercom_%s_%s\","
           "\"avty_t\":\"%s/status\",%s,"
           "\"dev\":{\"ids\":[\"intercom_%s\"],\"name\":\"%s\","
           "\"mf\":\"DIY\",\"mdl\":\"ESP32 intercom\"}}",
           name, unitId, object, baseTopic, extra, unitId, unitName);
  mqtt.publish(topic, payload, true);
}

static void publishAllDiscovery() {
  char extra[256];

  snprintf(extra, sizeof(extra),
           "\"stat_t\":\"%s/talking\",\"icon\":\"mdi:microphone\"", baseTopic);
  publishDiscovery("binary_sensor", "talking", "Talking", extra);

  snprintf(extra, sizeof(extra),
           "\"stat_t\":\"%s/receiving\",\"icon\":\"mdi:volume-high\"", baseTopic);
  publishDiscovery("binary_sensor", "receiving", "Receiving", extra);

  snprintf(extra, sizeof(extra),
           "\"stat_t\":\"%s/dnd\",\"cmd_t\":\"%s/dnd/set\",\"icon\":\"mdi:bell-off\"",
           baseTopic, baseTopic);
  publishDiscovery("switch", "dnd", "Do not disturb", extra);

  snprintf(extra, sizeof(extra),
           "\"stat_t\":\"%s/volume\",\"cmd_t\":\"%s/volume/set\",\"min\":0,\"max\":100,"
           "\"step\":5,\"unit_of_measurement\":\"%%\",\"icon\":\"mdi:volume-medium\"",
           baseTopic, baseTopic);
  publishDiscovery("number", "volume", "Volume", extra);

  snprintf(extra, sizeof(extra),
           "\"cmd_t\":\"%s/chime\",\"icon\":\"mdi:bell-ring\"", baseTopic);
  publishDiscovery("button", "chime", "Chime", extra);

  snprintf(extra, sizeof(extra),
           "\"cmd_t\":\"%s/mictest\",\"icon\":\"mdi:microphone-message\","
           "\"entity_category\":\"diagnostic\"", baseTopic);
  publishDiscovery("button", "mictest", "Mic test", extra);

#if HAS_DISPLAY
  snprintf(extra, sizeof(extra),
           "\"stat_t\":\"%s/display\",\"cmd_t\":\"%s/display/set\",\"icon\":\"mdi:monitor\"",
           baseTopic, baseTopic);
  publishDiscovery("switch", "display", "Screen", extra);
#endif

  snprintf(extra, sizeof(extra),
           "\"stat_t\":\"%s/name\",\"cmd_t\":\"%s/name/set\",\"max\":20,"
           "\"icon\":\"mdi:account-voice\"",
           baseTopic, baseTopic);
  publishDiscovery("text", "name", "Caller name", extra);
}

static void setCallerName(const char *value) {
  if (value[0] == '\0') value = defaultCaller;
  strlcpy(callerName, value, sizeof(callerName));
  prefs.putString("name", callerName);
  publishState("name", callerName);
}

static void handleUnitCommand(const char *command, const char *value) {
  if (strcmp(command, "dnd/set") == 0) {
    dnd = (strcmp(value, "ON") == 0);
    prefs.putBool("dnd", dnd);
    publishState("dnd", dnd ? "ON" : "OFF");
  } else if (strcmp(command, "volume/set") == 0) {
    int v = atoi(value);
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    volume = (uint8_t)v;
    prefs.putUChar("vol", volume);
    publishVolume();
  } else if (strcmp(command, "chime") == 0) {
    chimeRequested = true;
  } else if (strcmp(command, "mictest") == 0) {
    micTestRequested = true;
  } else if (strcmp(command, "display/set") == 0) {
    screenOn = (strcmp(value, "ON") == 0);
    prefs.putBool("screen", screenOn);
    displaySetEnabled(screenOn);
    publishState("display", screenOn ? "ON" : "OFF");
  } else if (strcmp(command, "name/set") == 0) {
    setCallerName(value);
  } else if (strcmp(command, "temperature") == 0) {
    displaySetTemperature(value);
  }
}

static void onMqttMessage(char *topic, byte *payload, unsigned int length) {
  char value[64];
  if (length >= sizeof(value)) length = sizeof(value) - 1;
  memcpy(value, payload, length);
  value[length] = '\0';

  // Time from Home Assistant, in seconds since 1970 (UTC).
  if (strcmp(topic, "intercom/time") == 0) {
    long long epoch = atoll(value);
    if (epoch > 1700000000LL) {
      struct timeval tv = {(time_t)epoch, 0};
      settimeofday(&tv, nullptr);
    }
    return;
  }

  // Everything else is intercom/<unit id>/<rest>
  const char *prefix = "intercom/";
  if (strncmp(topic, prefix, strlen(prefix)) != 0) return;
  const char *idStart = topic + strlen(prefix);
  const char *slash = strchr(idStart, '/');
  if (!slash) return;
  char id[24];
  size_t idLen = slash - idStart;
  if (idLen == 0 || idLen >= sizeof(id)) return;
  memcpy(id, idStart, idLen);
  id[idLen] = '\0';
  const char *rest = slash + 1;

  if (strcmp(id, unitId) == 0) {
    handleUnitCommand(rest, value);
    return;
  }

  // Another unit announcing its address or caller name.
  if (strcmp(rest, "addr") == 0) {
    IPAddress ip;
    if (value[0] != '\0' && ip.fromString(value)) {
      Peer *p = findPeer(id, true);
      if (p) {
        p->ip = ip;
        p->hasIp = true;
        Serial.printf("Peer %s at %s\n", id, value);
      }
    } else {
      Peer *p = findPeer(id, false);
      if (p) p->hasIp = false;
    }
  } else if (strcmp(rest, "name") == 0) {
    Peer *p = findPeer(id, true);
    if (p) strlcpy(p->name, value, sizeof(p->name));
  } else if (strcmp(rest, "status") == 0) {
    // "offline" is published by the broker when a unit loses power or WiFi.
    Peer *p = findPeer(id, true);
    if (p) {
      bool offline = (strcmp(value, "offline") == 0);
      if (offline != p->offline) {
        Serial.printf("Peer %s is %s\n", id, offline ? "offline" : "online");
      }
      p->offline = offline;
    }
  }
}

static void subscribe(const char *suffix) {
  char topic[80];
  snprintf(topic, sizeof(topic), "%s/%s", baseTopic, suffix);
  mqtt.subscribe(topic);
}

static void connectMqtt() {
  char clientId[48];
  char willTopic[80];
  snprintf(clientId, sizeof(clientId), "intercom_%s", unitId);
  snprintf(willTopic, sizeof(willTopic), "%s/status", baseTopic);

  const char *user = strlen(MQTT_USER) ? MQTT_USER : NULL;
  const char *pass = strlen(MQTT_USER) ? MQTT_PASSWORD : NULL;
  if (!mqtt.connect(clientId, user, pass, willTopic, 0, true, "offline")) {
    Serial.printf("MQTT connect failed (state %d)\n", mqtt.state());
    return;
  }
  Serial.println("MQTT connected");

  publishAllDiscovery();
  publishState("status", "online");
  publishState("addr", WiFi.localIP().toString().c_str());
  publishState("name", callerName);
  publishState("talking", talking ? "ON" : "OFF");
  publishState("receiving", receiving ? "ON" : "OFF");
  publishState("dnd", dnd ? "ON" : "OFF");
#if HAS_DISPLAY
  publishState("display", screenOn ? "ON" : "OFF");
#endif
  publishVolume();

  subscribe("dnd/set");
  subscribe("volume/set");
  subscribe("chime");
  subscribe("mictest");
  subscribe("display/set");
  subscribe("name/set");
  subscribe("temperature");
  mqtt.subscribe("intercom/+/addr");
  mqtt.subscribe("intercom/+/name");
  mqtt.subscribe("intercom/+/status");
  mqtt.subscribe("intercom/time");
}

static void serviceNetwork() {
  if (WiFi.status() != WL_CONNECTED) {
    netReady = false;
    return;
  }
  if (!netReady) {
    udp.begin(AUDIO_PORT);
    netReady = true;
    Serial.printf("WiFi connected, IP %s\n", WiFi.localIP().toString().c_str());
  }
  if (mqtt.connected()) {
    mqtt.loop();
    return;
  }
  // Reconnecting can block for a few seconds, so never do it mid-call.
  if (talking || receiving) return;
  if (!mqttTried || millis() - lastMqttTryMs > 15000) {
    mqttTried = true;
    lastMqttTryMs = millis();
    connectMqtt();
  }
}

// ------------------------------------------------------------------- button

static uint32_t buttonEdges = 0;   // raw changes on the button pin, for the log

static bool buttonPressed() {
  static bool stable = false;
  static bool last = false;
  static uint32_t changedMs = 0;
  bool raw = (digitalRead(PIN_BUTTON) == LOW);
  if (raw != last) {
    last = raw;
    changedMs = millis();
    buttonEdges++;
  }
  if (millis() - changedMs > 30) stable = raw;
  return stable;
}

// --------------------------------------------------------------- main logic

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);

  strlcpy(defaultCaller, unitId, sizeof(defaultCaller));
  defaultCaller[0] = toupper(defaultCaller[0]);
  snprintf(unitName, sizeof(unitName), "%s Intercom", defaultCaller);
  snprintf(baseTopic, sizeof(baseTopic), "intercom/%s", unitId);
  Serial.printf("\n%s starting\n", unitName);

  setenv("TZ", TIMEZONE, 1);
  tzset();

  prefs.begin("intercom", false);
  volume = prefs.getUChar("vol", DEFAULT_VOLUME);
  dnd = prefs.getBool("dnd", false);
  screenOn = prefs.getBool("screen", true);
  String saved = prefs.getString("name", defaultCaller);
  strlcpy(callerName, saved.length() ? saved.c_str() : defaultCaller, sizeof(callerName));

  displayBegin();
  displaySetEnabled(screenOn);

  setupAmpPower();
  setupHighpass();
  setupMic();
  setupSpeaker();

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);            // low, steady audio latency
  WiFi.setAutoReconnect(true);
  static char hostname[48];
  snprintf(hostname, sizeof(hostname), "intercom-%s", unitId);
  WiFi.setHostname(hostname);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setBufferSize(1024);
  mqtt.setSocketTimeout(3);
  mqtt.setCallback(onMqttMessage);
}

// Every 5 s: the slowest loop pass, network state and button activity. A slow
// loop means button presses can be missed.
static void logHeartbeat(uint32_t loopStartMs) {
  static uint32_t lastLogMs = 0;
  static uint32_t slowestMs = 0;
  uint32_t took = millis() - loopStartMs;
  if (took > slowestMs) slowestMs = took;
  if (millis() - lastLogMs < 5000) return;
  lastLogMs = millis();
  Serial.printf("alive: slowest loop %lu ms, wifi %d, mqtt %d, heap %u, button edges %lu, pin %d\n",
                (unsigned long)slowestMs, (int)WiFi.status(), mqtt.state(), ESP.getFreeHeap(),
                (unsigned long)buttonEdges, digitalRead(PIN_BUTTON));
  slowestMs = 0;
}

void loop() {
  uint32_t loopStartMs = millis();
  serviceNetwork();
  ampIdleOff();

  bool pressed = buttonPressed();
  if (pressed != talking) {
    Serial.printf("button %s at %lu ms\n", pressed ? "pressed" : "released",
                  (unsigned long)millis());
  }
  if (pressed && !talking) {
    talking = true;
    callSent = callFailed = 0;
    publishState("talking", "ON");
    displayUpdate(DISPLAY_TALKING, "");
    chime(true);
    displayRefresh();               // redraw in case the amp switching on upset the screen
    displayUpdate(DISPLAY_TALKING, "");
    flushMic();
  } else if (!pressed && talking) {
    talking = false;
    publishState("talking", "OFF");
    Serial.printf("call sent: %lu packets ok, %lu failed\n",
                  (unsigned long)callSent, (unsigned long)callFailed);
  }

  if (talking) {
    readMic();
    sendAudio(pcm, CHUNK);
    discardIncoming();
    logHeartbeat(loopStartMs);
    return;
  }

  if (netReady) receiveAudio();
  if (!receiving) keepPeersWarm();

  if (receiving && millis() - lastRxMs > RX_IDLE_MS) {
    receiving = false;
    Serial.printf("call received from %s: %lu packets over %lu ms, biggest gap %lu ms, "
                  "limited %lu.%lu%% of samples\n",
                  rxCaller, (unsigned long)rxPackets, (unsigned long)(lastRxMs - rxStartMs),
                  (unsigned long)rxMaxGapMs,
                  (unsigned long)(playedSamples ? limitedSamples * 100 / playedSamples : 0),
                  (unsigned long)(playedSamples ? limitedSamples * 1000 / playedSamples % 10 : 0));
  }
  static bool reportedReceiving = false;
  if (receiving != reportedReceiving) {
    reportedReceiving = receiving;
    publishState("receiving", receiving ? "ON" : "OFF");
  }

  if (chimeRequested) {
    chimeRequested = false;
    if (!receiving) chime(false);
  }

  if (micTestRequested) {
    micTestRequested = false;
    if (!receiving) runMicTest();
  }

  displayUpdate(receiving ? DISPLAY_RECEIVING : DISPLAY_IDLE, rxCaller);
  logHeartbeat(loopStartMs);
  delay(2);
}
