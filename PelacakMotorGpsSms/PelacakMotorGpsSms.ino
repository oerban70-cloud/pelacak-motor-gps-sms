/*
 * Video YouTube (Short): https://youtube.com/shorts/Ved8D3_1kGM
 * Video tutorial lengkap: https://www.youtube.com/watch?v=B8pgPYBFQBg
 * Channel: Sagalana — https://www.youtube.com/@sagalana8347
 *
 * PELACAK MOTOR GPS + SMS — ESP32 + NEO-6M + SIM800L (TANPA LAYAR)
 * ================================================================
 * Alat tersembunyi di bodi motor. GPS membaca posisi, SIM800L
 * MENGIRIMNYA ke HP pemilik lewat SMS berisi tautan Google Maps.
 * Ini perbaikan konsep Short 29 Nov 2026 yang hanya menampilkan
 * koordinat di OLED di motor (pemilik tidak menerima apa-apa).
 *
 * Perintah SMS dari nomor pemilik:
 *   LOKASI        -> dibalas tautan peta + kecepatan
 *   PARKIR        -> simpan titik parkir sekarang + aktifkan mode jaga
 *   JAGA OFF      -> matikan mode jaga
 *   MATI 1234     -> relay memutus pengapian (HANYA bila motor
 *                    berhenti / kecepatan GPS < 5 km/jam, demi keselamatan)
 *   HIDUP 1234    -> relay menyambung lagi
 * Ganti PIN_SMS dan NOMOR_PEMILIK di bawah sebelum dipakai!
 *
 * Wiring (sesuai schematic.png):
 *   NEO-6M  TX -> GPIO16 (RX2), RX <- GPIO17 (TX2), VCC 3V3, GND
 *   SIM800L TX -> GPIO27 (RX1), RX <- GPIO26 (TX1) lewat pembagi
 *           1k + 5,6k (3,3V -> sekitar 2,8V), VCC 4,0V dari buck
 *           (JANGAN 5V, JANGAN pin 3V3 ESP32), GND bersama,
 *           kapasitor 1000uF di VCC-GND modul
 *   SW-420  DO -> GPIO33 (bangun dari deep sleep saat motor digoyang)
 *   Relay   IN <- GPIO25, VCC 5V, GND; COM/NC seri di jalur pengapian (normal tersambung)
 *   LED     GPIO2 seri 220 ohm (penanda di dalam kotak, bukan layar)
 *   Daya    Aki 12V -> buck 5V; 18650 + TP4056 + boost 5V cadangan
 *           lewat dioda OR; buck 5V -> 4,0V khusus SIM800L
 *
 * Tanpa library eksternal: NMEA $GPRMC diurai manual, AT command manual.
 * SIM800L hanya jaringan 2G — pastikan operator di daerahmu masih
 * menyediakan 2G dan kartu SIM punya pulsa SMS.
 */
#include <HardwareSerial.h>
#include <Preferences.h>
#include <math.h>
#include <esp_sleep.h>

// ---------- KONFIGURASI (WAJIB DIGANTI) ----------
static const char *NOMOR_PEMILIK = "+6281234567890";  // nomor HP pemilik
static const char *PIN_SMS       = "1234";            // PIN perintah relay
static const double RADIUS_JAGA_M = 100.0;            // geofence parkir
static const unsigned long INTERVAL_LAPOR_MS = 5UL * 60UL * 1000UL;
static const uint64_t TIDUR_DETIK = 15ULL * 60ULL;    // cek SMS berkala

// ---------- PIN ----------
static const int PIN_GPS_RX = 16, PIN_GPS_TX = 17;
static const int PIN_GSM_RX = 27, PIN_GSM_TX = 26;
static const int PIN_GETAR  = 33;
static const int PIN_RELAY  = 25;
static const int PIN_LED    = 2;

HardwareSerial gpsSerial(2);
HardwareSerial gsmSerial(1);
Preferences prefs;

// ---------- STATUS GPS ----------
double lat = 0, lon = 0, kecepatanKmh = 0;
bool adaFix = false;
unsigned long fixTerakhirMs = 0;
String barisNmea;

// ---------- STATUS JAGA ----------
bool modeJaga = false;
double latParkir = 0, lonParkir = 0;
bool sudahPeringatan = false;
unsigned long laporTerakhirMs = 0;
bool relayPutus = false;

// ================= UTIL =================
double haversineM(double la1, double lo1, double la2, double lo2) {
  const double R = 6371000.0;
  double dLa = radians(la2 - la1), dLo = radians(lo2 - lo1);
  double a = sin(dLa / 2) * sin(dLa / 2) +
             cos(radians(la1)) * cos(radians(la2)) *
             sin(dLo / 2) * sin(dLo / 2);
  return 2 * R * atan2(sqrt(a), sqrt(1 - a));
}

// ddmm.mmmm -> derajat desimal
double nmeaKeDerajat(const String &v, char hemi) {
  if (v.length() < 4) return 0;
  double mentah = v.toDouble();
  int derajat = (int)(mentah / 100);
  double menit = mentah - derajat * 100;
  double hasil = derajat + menit / 60.0;
  if (hemi == 'S' || hemi == 'W') hasil = -hasil;
  return hasil;
}

void uraiRmc(const String &s) {
  // $GPRMC,hhmmss,A,lat,N,lon,E,speedKn,course,ddmmyy,...
  String f[12];
  int idx = 0, awal = 0;
  for (int i = 0; i <= (int)s.length() && idx < 12; i++) {
    if (i == (int)s.length() || s[i] == ',') {
      f[idx++] = s.substring(awal, i);
      awal = i + 1;
    }
  }
  if (idx < 8 || f[2] != "A") return;  // A = fix valid
  lat = nmeaKeDerajat(f[3], f[4].length() ? f[4][0] : 'N');
  lon = nmeaKeDerajat(f[5], f[6].length() ? f[6][0] : 'E');
  kecepatanKmh = f[7].toDouble() * 1.852;  // knot -> km/jam
  adaFix = true;
  fixTerakhirMs = millis();
}

void bacaGps() {
  while (gpsSerial.available()) {
    char c = gpsSerial.read();
    if (c == '\n') {
      if (barisNmea.startsWith("$GPRMC") || barisNmea.startsWith("$GNRMC"))
        uraiRmc(barisNmea);
      barisNmea = "";
    } else if (c != '\r' && barisNmea.length() < 120) {
      barisNmea += c;
    }
  }
}

String tautanPeta() {
  char buf[160];
  snprintf(buf, sizeof(buf),
           "https://maps.google.com/?q=%.6f,%.6f Kecepatan %.0f km/jam",
           lat, lon, kecepatanKmh);
  return String(buf);
}

// ================= SIM800L =================
String kirimAt(const String &cmd, unsigned long tungguMs = 1000) {
  gsmSerial.println(cmd);
  String resp;
  unsigned long mulai = millis();
  while (millis() - mulai < tungguMs) {
    while (gsmSerial.available()) resp += (char)gsmSerial.read();
    if (resp.indexOf("OK") >= 0 || resp.indexOf("ERROR") >= 0) break;
  }
  return resp;
}

bool kirimSms(const String &nomor, const String &isi) {
  kirimAt("AT+CMGF=1", 800);
  gsmSerial.print("AT+CMGS=\"");
  gsmSerial.print(nomor);
  gsmSerial.println("\"");
  unsigned long mulai = millis();
  bool prompt = false;
  while (millis() - mulai < 5000) {
    if (gsmSerial.available() && gsmSerial.read() == '>') { prompt = true; break; }
  }
  if (!prompt) return false;
  gsmSerial.print(isi);
  gsmSerial.write(26);  // Ctrl+Z
  String resp;
  mulai = millis();
  while (millis() - mulai < 15000) {
    while (gsmSerial.available()) resp += (char)gsmSerial.read();
    if (resp.indexOf("+CMGS") >= 0) return true;
    if (resp.indexOf("ERROR") >= 0) return false;
  }
  return false;
}

void simpanStatus() {
  prefs.begin("pelacak", false);
  prefs.putBool("jaga", modeJaga);
  prefs.putDouble("latP", latParkir);
  prefs.putDouble("lonP", lonParkir);
  prefs.putBool("relay", relayPutus);
  prefs.end();
}

void terapkanRelay() {
  // Modul relay umum aktif LOW: LOW = kontak berpindah = pengapian putus.
  // Sesuaikan bila modulmu aktif HIGH.
  digitalWrite(PIN_RELAY, relayPutus ? LOW : HIGH);
}

void prosesPerintah(const String &pengirim, String isi) {
  isi.trim();
  isi.toUpperCase();
  if (pengirim.indexOf(String(NOMOR_PEMILIK).substring(3)) < 0) return;

  if (isi == "LOKASI") {
    kirimSms(NOMOR_PEMILIK, adaFix ? "Motor di: " + tautanPeta()
                                   : "GPS belum dapat sinyal satelit. "
                                     "Coba lagi di tempat terbuka.");
  } else if (isi == "PARKIR") {
    if (adaFix) {
      latParkir = lat; lonParkir = lon;
      modeJaga = true; sudahPeringatan = false;
      simpanStatus();
      kirimSms(NOMOR_PEMILIK,
               "Mode jaga aktif. Titik parkir: " + tautanPeta());
    } else {
      kirimSms(NOMOR_PEMILIK, "Belum ada fix GPS, titik parkir belum tersimpan.");
    }
  } else if (isi == "JAGA OFF") {
    modeJaga = false; sudahPeringatan = false;
    simpanStatus();
    kirimSms(NOMOR_PEMILIK, "Mode jaga mati.");
  } else if (isi == String("MATI ") + PIN_SMS) {
    // KESELAMATAN: jangan putus pengapian saat motor melaju.
    if (adaFix && kecepatanKmh >= 5.0) {
      kirimSms(NOMOR_PEMILIK,
               "Ditolak: motor sedang bergerak. Perintah MATI hanya "
               "dijalankan saat motor berhenti.");
    } else {
      relayPutus = true; terapkanRelay(); simpanStatus();
      kirimSms(NOMOR_PEMILIK, "Pengapian diputus. " +
               (adaFix ? tautanPeta() : String("")));
    }
  } else if (isi == String("HIDUP ") + PIN_SMS) {
    relayPutus = false; terapkanRelay(); simpanStatus();
    kirimSms(NOMOR_PEMILIK, "Pengapian disambung lagi.");
  }
}

// Baca SMS masuk yang tersimpan di SIM (AT+CMGL), proses, lalu hapus.
void cekSmsMasuk() {
  String resp = kirimAt("AT+CMGL=\"REC UNREAD\"", 3000);
  int pos = 0;
  while (true) {
    int h = resp.indexOf("+CMGL:", pos);
    if (h < 0) break;
    int eol = resp.indexOf('\n', h);
    String header = resp.substring(h, eol);
    int q1 = header.indexOf('"', header.indexOf(','));
    int q2 = header.indexOf('"', q1 + 1);
    String pengirim = (q1 >= 0 && q2 > q1) ? header.substring(q1 + 1, q2) : "";
    int eol2 = resp.indexOf('\n', eol + 1);
    String isi = resp.substring(eol + 1, eol2 < 0 ? resp.length() : eol2);
    prosesPerintah(pengirim, isi);
    pos = (eol2 < 0) ? resp.length() : eol2;
  }
  if (resp.indexOf("+CMGL:") >= 0) kirimAt("AT+CMGD=1,4", 2000);
}

void tidurHemat() {
  // Bangun oleh getaran SW-420 (GPIO33 HIGH) atau timer cek SMS.
  // CATATAN JUJUR: SIM800L tetap berdaya agar bisa menerima SMS;
  // yang tidur hanya ESP32+GPS. Arus total didominasi SIM800L idle.
  esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_GETAR, 1);
  esp_sleep_enable_timer_wakeup(TIDUR_DETIK * 1000000ULL);
  esp_deep_sleep_start();
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_RELAY, OUTPUT);
  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_GETAR, INPUT);
  prefs.begin("pelacak", true);
  modeJaga = prefs.getBool("jaga", false);
  latParkir = prefs.getDouble("latP", 0);
  lonParkir = prefs.getDouble("lonP", 0);
  relayPutus = prefs.getBool("relay", false);
  prefs.end();
  terapkanRelay();

  gpsSerial.begin(9600, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
  gsmSerial.begin(9600, SERIAL_8N1, PIN_GSM_RX, PIN_GSM_TX);
  delay(3000);  // SIM800L registrasi jaringan
  kirimAt("AT", 1000);
  kirimAt("ATE0", 800);
  kirimAt("AT+CMGF=1", 800);
  kirimAt("AT+CNMI=2,1,0,0,0", 800);  // SMS disimpan, kita baca berkala

  // Tunggu fix GPS maks 90 detik (cold start di tempat terbuka).
  unsigned long mulai = millis();
  while (!adaFix && millis() - mulai < 90000) {
    bacaGps();
    digitalWrite(PIN_LED, (millis() / 250) % 2);
  }
  digitalWrite(PIN_LED, adaFix ? HIGH : LOW);
  cekSmsMasuk();
}

void loop() {
  bacaGps();
  static unsigned long cekSmsTerakhir = 0;
  if (millis() - cekSmsTerakhir > 10000) {
    cekSmsTerakhir = millis();
    cekSmsMasuk();
  }

  if (modeJaga && adaFix) {
    double jarak = haversineM(latParkir, lonParkir, lat, lon);
    if (jarak > RADIUS_JAGA_M) {
      if (!sudahPeringatan ||
          millis() - laporTerakhirMs > INTERVAL_LAPOR_MS) {
        sudahPeringatan = true;
        laporTerakhirMs = millis();
        char buf[220];
        snprintf(buf, sizeof(buf),
                 "PERINGATAN: motor bergerak %.0f m dari titik parkir! %s",
                 jarak, tautanPeta().c_str());
        kirimSms(NOMOR_PEMILIK, buf);
      }
    }
  }

  // Motor diam lama + tidak mode jaga aktif bergerak: tidur hemat.
  // Bangun oleh getaran atau timer; status jaga/relay tersimpan di NVS.
  static unsigned long diamSejak = 0;
  if (kecepatanKmh < 1.0 && digitalRead(PIN_GETAR) == LOW) {
    if (diamSejak == 0) diamSejak = millis();
    if (millis() - diamSejak > 120000) tidurHemat();
  } else {
    diamSejak = 0;
  }
  delay(50);
}
