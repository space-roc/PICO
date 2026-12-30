#pragma once
#include <Arduino.h>
#include <FFat.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include "CatalogCsv.h"
#include "CelestrakCA.h"
#include "SatTrack.h"
#include "WatchConfig.h"

// Background work for the STARLINK screen, in its own task on core 0:
//  - Keeps the Starlink orbital elements: loaded from flash (the FAT
//    partition) at start-up, downloaded from CelesTrak over Wi-Fi when
//    SAT_REFRESH_HOURS old, and saved back to flash. Downloads are never
//    tried more often than every 2 hours (CelesTrak updates the data about
//    that often and blocks addresses that ask more), and only once a day
//    after CelesTrak refuses one (HTTP 403).
//  - Runs SGP4 for each satellite in turn and writes a sat::Record, which the
//    screen moves along to the current time each frame (SatTrack.h).
// Wi-Fi belongs to the sketch: this asks for it with satWifiWanted, and the
// sketch turns it on, then off again once both this and the time sync are done.

extern volatile bool clockReady;
extern volatile bool satWifiWanted;   // Set here: Wi-Fi is needed for a download.
extern volatile bool satWifiGaveUp;   // Set by the sketch: Wi-Fi did not connect.
extern volatile bool satDownloadNow;  // Serial "L": download now, whatever the timers say.
extern volatile bool debugOutput;
bool wifiConfigured();

namespace satservice {

constexpr const char* URL = "https://celestrak.org/NORAD/elements/gp.php?GROUP=starlink&FORMAT=csv";
constexpr const char* CACHE = "/starlink.bin";
constexpr const char* CACHE_NEW = "/starlink.new";
constexpr uint32_t MIN_RETRY_SECONDS = 2 * 3600;
constexpr uint32_t REFUSED_RETRY_SECONDS = 24 * 3600;
constexpr uint32_t WORK_SLICE_MS = 10;  // SGP4 work between pauses for other tasks.
constexpr int NOT_UPDATED = 304;  // fetch(): CelesTrak has nothing newer than our last download.
constexpr char MAGIC[8] = {'S', 'T', 'L', 'K', 'C', 'A', 'T', '1'};

struct CacheHeader {
  char magic[8];
  uint32_t count, reserved;
  double downloadedUtc;
};

inline sat::Store store;  // What the screen reads.
inline portMUX_TYPE statusLock = portMUX_INITIALIZER_UNLOCKED;
inline char statusText[32] = "STARTING";

inline void setStatus(const char* text) {
  portENTER_CRITICAL(&statusLock);
  strncpy(statusText, text, sizeof statusText - 1);
  statusText[sizeof statusText - 1] = 0;
  portEXIT_CRITICAL(&statusLock);
}
// Copy of the catalogue's state for the screen ("" when all is well).
inline void status(char* out, size_t size) {
  portENTER_CRITICAL(&statusLock);
  strncpy(out, statusText, size - 1);
  out[size - 1] = 0;
  portEXIT_CRITICAL(&statusLock);
}

inline void* psram(size_t n) { return heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

class Service {
 public:
  void run() {
    vTaskDelay(pdMS_TO_TICKS(2500));  // Let USB serial reconnect, so the start-up report is seen.
    begin();
    for (;;) {
      uint32_t now = uint32_t(time(nullptr));
      if (downloadDue(now)) download(now);
      step();
    }
  }

 private:
  sat::Elements* elements_ = nullptr;  // The catalogue in use (this task only).
  int count_ = 0;
  double downloadedUtc_ = 0;
  bool fs_ = false, prefs_ = false;
  Preferences prefs;
  void* orbit_ = nullptr;  // SGP4 working state.
  int cursor_ = 0, stale_ = 0, passes_ = 0;
  uint32_t passStartS_ = 0, passStartMs_ = 0;

  void begin() {
    store.records = static_cast<sat::Record*>(psram(sizeof(sat::Record) * sat::MAX_SATS));
    store.names = static_cast<char(*)[sat::NAME_LEN]>(psram(size_t(sat::NAME_LEN) * sat::MAX_SATS));
    orbit_ = malloc(orbitStateSize());
    if (!store.records || !store.names || !orbit_) {
      setStatus("SATELLITE MEMORY FULL");
      Serial.println("Starlink: out of memory.");
      for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
    }
    prefs_ = prefs.begin("starlink", false);
    // The FAT partition holds only this cache. Formatted the first time.
    fs_ = FFat.begin(true);
    if (!fs_) Serial.println("Starlink: flash file system unavailable; orbits will not be kept.");
    if (fs_ && load()) {
      setStatus("");
      Serial.printf("Starlink: %d orbits from flash, downloaded %.1f hours ago.\n", count_,
                    clockReady ? (time(nullptr) - downloadedUtc_) / 3600.0 : -1.0);
    } else {
      setStatus(wifiConfigured() ? "NO STARLINK DATA YET" : "NEEDS WIFI FOR DATA");
      if (fs_) Serial.println("Starlink: no orbits in flash yet.");
    }
  }

  // Makes elements (with names already in store.names) the catalogue in use.
  void install(sat::Elements* elements, int n, double downloadedUtc) {
    free(elements_);
    elements_ = elements;
    count_ = n;
    downloadedUtc_ = downloadedUtc;
    memset(store.records, 0, sizeof(sat::Record) * sat::MAX_SATS);
    cursor_ = 0;
    passStartS_ = 0;
    store.count = n;
  }

  bool load() {
    File f = FFat.open(CACHE, "r");
    if (!f) return false;
    CacheHeader h{};
    bool ok = f.read(reinterpret_cast<uint8_t*>(&h), sizeof h) == sizeof h && !memcmp(h.magic, MAGIC, 8) &&
              h.count > 0 && h.count <= uint32_t(sat::MAX_SATS) &&
              f.size() == sizeof h + h.count * (sizeof(sat::Elements) + sat::NAME_LEN);
    auto* el = ok ? static_cast<sat::Elements*>(psram(sizeof(sat::Elements) * h.count)) : nullptr;
    size_t elBytes = sizeof(sat::Elements) * h.count, nameBytes = size_t(sat::NAME_LEN) * h.count;
    ok = el && f.read(reinterpret_cast<uint8_t*>(el), elBytes) == elBytes &&
         f.read(reinterpret_cast<uint8_t*>(store.names), nameBytes) == nameBytes;  // store.count is 0 here.
    f.close();
    if (!ok) {
      free(el);
      Serial.println("Starlink: cached orbits unreadable; ignoring them.");
      return false;
    }
    install(el, int(h.count), h.downloadedUtc);
    return true;
  }

  void save() {
    if (!fs_) return;
    File f = FFat.open(CACHE_NEW, "w");
    if (!f) { Serial.println("Starlink: could not save orbits."); return; }
    CacheHeader h{};
    memcpy(h.magic, MAGIC, 8);
    h.count = uint32_t(count_);
    h.downloadedUtc = downloadedUtc_;
    size_t elBytes = sizeof(sat::Elements) * count_, nameBytes = size_t(sat::NAME_LEN) * count_;
    bool ok = f.write(reinterpret_cast<const uint8_t*>(&h), sizeof h) == sizeof h &&
              f.write(reinterpret_cast<const uint8_t*>(elements_), elBytes) == elBytes &&
              f.write(reinterpret_cast<const uint8_t*>(store.names), nameBytes) == nameBytes;
    f.close();
    if (ok) {
      FFat.remove(CACHE);
      ok = FFat.rename(CACHE_NEW, CACHE);
    }
    Serial.println(ok ? "Starlink: orbits saved to flash." : "Starlink: could not save orbits.");
  }

  bool downloadDue(uint32_t now) {
    if (!clockReady || !wifiConfigured()) return false;
    if (satDownloadNow) {
      satDownloadNow = false;
      return true;
    }
    uint32_t last = prefs_ ? prefs.getULong("attempt", 0) : 0;
    int code = prefs_ ? prefs.getInt("code", 0) : 0;
    uint32_t wait = code == 403 ? REFUSED_RETRY_SECONDS : MIN_RETRY_SECONDS;
    if (last && now >= last && now - last < wait) return false;
    return count_ == 0 || now - downloadedUtc_ >= SAT_REFRESH_HOURS * 3600.0;
  }

  void download(uint32_t now) {
    if (prefs_) prefs.putULong("attempt", now);
    if (!count_) setStatus("WAITING FOR WIFI");
    satWifiGaveUp = false;
    satWifiWanted = true;
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED) {
      if (satWifiGaveUp || millis() - t0 > (WIFI_TIMEOUT_SECONDS + 15) * 1000UL) {
        satWifiWanted = false;
        if (prefs_) prefs.putInt("code", -1);
        if (!count_) setStatus("NO WIFI - RETRY IN 2H");
        Serial.println("Starlink: no Wi-Fi; download skipped.");
        return;
      }
      step();  // Keep positions fresh while waiting.
    }
    if (!count_) setStatus("DOWNLOADING ORBITS");
    Serial.println("Starlink: downloading orbits from CelesTrak.");
    int code = fetch();
    satWifiWanted = false;
    if (prefs_) prefs.putInt("code", code);
    if (code == NOT_UPDATED) {
      if (!count_) setStatus("NO NEW DATA - RETRY IN 2H");
    } else if (code == 200) {
      setStatus("");
    } else if (!count_) {
      char buf[32];
      snprintf(buf, sizeof buf, code > 0 ? "DOWNLOAD FAILED: HTTP %d" : "DOWNLOAD FAILED (%d)", code);
      setStatus(buf);
    }
  }

  // Downloads and checks the catalogue; installs and saves it if good.
  // Returns the HTTP status, or a negative number for other failures.
  int fetch() {
    uint32_t t0 = millis();
    NetworkClientSecure client;
    client.setCACert(CELESTRAK_CA);
    HTTPClient http;
    http.setConnectTimeout(15000);
    http.setTimeout(15000);
    http.useHTTP10(true);  // Plain body, no chunked encoding.
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    if (!http.begin(client, URL)) return -2;
    http.setUserAgent("ESP32-LCARS-Clock/1.0");
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
      char reason[161] = "";
      if (code > 0) {  // CelesTrak explains refusals in the body.
        Stream* in = http.getStreamPtr();
        in->setTimeout(2000);
        size_t n = in->readBytes(reason, sizeof reason - 1);
        reason[n] = 0;
        for (char* c = reason; *c; c++) if (*c == '\r' || *c == '\n') *c = ' ';
      }
      // CelesTrak sends 403 both for a blocked address and for asking again
      // before new data is out; only the first needs the long wait.
      if (code == 403 && strstr(reason, "has not updated")) {
        Serial.printf("Starlink: no new data yet; will retry later. (%s)\n", reason);
        http.end();
        return NOT_UPDATED;
      }
      if (code < 0) {  // No reply: say why the connection failed.
        char tls[100] = "";
        client.lastError(tls, sizeof tls);
        snprintf(reason, sizeof reason, "(%s; TLS: %s; free RAM %u, largest %u)", http.errorToString(code).c_str(),
                 tls, unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                 unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
      }
      Serial.printf("Starlink: download failed, HTTP %d %s\n", code, reason);
      http.end();
      return code;
    }
    const int size = http.getSize();
    auto* el = static_cast<sat::Elements*>(psram(sizeof(sat::Elements) * sat::MAX_SATS));
    auto* names = static_cast<char(*)[sat::NAME_LEN]>(psram(size_t(sat::NAME_LEN) * sat::MAX_SATS));
    if (!el || !names) {
      free(el);
      free(names);
      http.end();
      Serial.println("Starlink: no memory for the download.");
      return -3;
    }
    Stream* in = http.getStreamPtr();
    static char block[4096], line[512];
    CatalogCsv csv;
    bool header = false, broken = false;
    int good = 0, bad = 0, len = 0;
    long bytes = 0;
    // One CSV line; false stops the download.
    auto take = [&](char* text) {
      if (!text[0]) return true;
      if (!header) return header = csv.header(text);
      OrbitElements e;
      if (good < sat::MAX_SATS && csv.row(text, e)) {
        el[good] = sat::compact(e);
        strncpy(names[good], e.name, sat::NAME_LEN - 1);
        good++;
      } else {
        bad++;
      }
      return true;
    };
    uint32_t lastData = millis();
    while (!broken && (size <= 0 || bytes < size)) {
      int ready = in->available();
      if (ready <= 0) {
        if (!http.connected()) break;  // End of the file.
        if (millis() - lastData > 20000) { broken = true; break; }
        vTaskDelay(pdMS_TO_TICKS(5));
        continue;
      }
      int n = in->readBytes(block, ready < int(sizeof block) ? ready : int(sizeof block));
      if (n <= 0) continue;
      lastData = millis();
      bytes += n;
      for (int i = 0; i < n && !broken; i++) {
        char c = block[i];
        if (c == '\n') {
          if (len && line[len - 1] == '\r') len--;
          line[len] = 0;
          len = 0;
          if (!take(line)) broken = true;
        } else if (len < int(sizeof line) - 1) {
          line[len++] = c;
        } else {
          broken = true;  // Line too long.
        }
      }
      vTaskDelay(1);  // Let other tasks run between blocks.
    }
    if (!broken && len) {  // Last line without a newline.
      line[len] = 0;
      if (!take(line)) broken = true;
    }
    http.end();
    bool complete = size <= 0 || bytes >= size;
    if (broken || !header || !complete || good < 100 || bad > good / 20) {
      Serial.printf("Starlink: download rejected (%d good rows, %d bad, %ld of %d bytes%s).\n", good, bad, bytes,
                    size, broken ? ", broken" : "");
      free(el);
      free(names);
      return -4;
    }
    // Swap in: hide everything from the screen while the names change.
    store.count = 0;
    vTaskDelay(pdMS_TO_TICKS(300));  // Longer than any frame.
    memcpy(store.names, names, size_t(sat::NAME_LEN) * good);
    free(names);
    auto* fitted = static_cast<sat::Elements*>(psram(sizeof(sat::Elements) * good));
    if (fitted) {
      memcpy(fitted, el, sizeof(sat::Elements) * good);
      free(el);
      el = fitted;
    }
    install(el, good, double(time(nullptr)));
    Serial.printf("Starlink: %d orbits downloaded in %.1f s (%d rows skipped).\n", good, (millis() - t0) / 1000.0, bad);
    save();
    return code;
  }

  // One slice of SGP4 work: the next few satellites of the current pass.
  // A pass starts SAT_PASS_SECONDS after the last one started (at once if it
  // took longer).
  void step() {
    if (!clockReady || count_ == 0) {
      vTaskDelay(pdMS_TO_TICKS(250));
      return;
    }
    uint32_t now = uint32_t(time(nullptr));
    if (cursor_ >= count_) {
      if (now - passStartS_ < SAT_PASS_SECONDS) {
        vTaskDelay(pdMS_TO_TICKS(200));
        return;
      }
      cursor_ = 0;
    }
    if (cursor_ == 0) {
      passStartS_ = now;
      passStartMs_ = millis();
      stale_ = 0;
    }
    uint32_t began = millis();
    while (cursor_ < count_ && millis() - began < WORK_SLICE_MS) {
      const int i = cursor_++;
      const sat::Elements& c = elements_[i];
      sat::Record rec{};
      rec.id = c.id;
      const uint32_t t = uint32_t(time(nullptr));
      if (fabs(t - c.epoch) > sat::MAX_ELEMENT_AGE_DAYS * 86400) {
        stale_++;
      } else {
        OrbitElements e = sat::expand(c);
        double r0[3], v0[3], r1[3], v1[3];
        if (orbitInit(&e, orbit_) && orbitPropagate(orbit_, t, r0, v0) &&
            orbitPropagate(orbit_, t + sat::RATE_SPAN_S, r1, v1))
          rec = sat::makeRecord(r0, v0, r1, sat::RATE_SPAN_S, t, c.id);
      }
      sat::writeRecord(store.records[i], rec);  // Epoch 0 hides it.
    }
    if (cursor_ >= count_) {
      passes_++;
      if (passes_ == 1 || debugOutput)
        Serial.printf("Starlink pass %d: %d satellites in %.1f s, %d with old elements hidden.\n", passes_, count_,
                      (millis() - passStartMs_) / 1000.0, stale_);
      setStatus(stale_ == count_ ? "ORBITS OUT OF DATE" : "");
    }
    vTaskDelay(1);  // Let the idle task and the sky task run.
  }
};

inline void task(void*) {
  static Service service;  // Static: keeps the task stack for SGP4 and TLS.
  service.run();
}

}  // namespace satservice
