#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESP32Servo.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <time.h>
#include <string.h>

// Library Manager: ESP32Servo, PubSubClient, dan ArduinoJson versi 7.
// Konfigurasi lokal. Biarkan kosong untuk mengetes rangkaian tanpa Wi-Fi.
// Untuk menyimpan kode ke Git, letakkan kredensial asli di secrets.h
// dan kecualikan berkas itu dari repositori.
// Untuk MQTT, isi secrets.h secara lokal dan abaikan berkas itu di Git.
#if __has_include("secrets.h")
#include "secrets.h"
#else
constexpr char WIFI_SSID[] = "iya";
constexpr char WIFI_PASSWORD[] = "mie padeh";
constexpr char TB_HOST[] = "mqtt.eu.thingsboard.cloud";
constexpr char TB_TOKEN[] = "0uekopbof31062cj3102";

constexpr char TB_ROOT_CA[] = R"PEM(
-----BEGIN CERTIFICATE-----
MIIEMjCCAxqgAwIBAgIBATANBgkqhkiG9w0BAQUFADB7MQswCQYDVQQGEwJHQjEb
MBkGA1UECAwSR3JlYXRlciBNYW5jaGVzdGVyMRAwDgYDVQQHDAdTYWxmb3JkMRow
GAYDVQQKDBFDb21vZG8gQ0EgTGltaXRlZDEhMB8GA1UEAwwYQUFBIENlcnRpZmlj
YXRlIFNlcnZpY2VzMB4XDTA0MDEwMTAwMDAwMFoXDTI4MTIzMTIzNTk1OVowezEL
MAkGA1UEBhMCR0IxGzAZBgNVBAgMEkdyZWF0ZXIgTWFuY2hlc3RlcjEQMA4GA1UE
BwwHU2FsZm9yZDEaMBgGA1UECgwRQ29tb2RvIENBIExpbWl0ZWQxITAfBgNVBAMM
GEFBQSBDZXJ0aWZpY2F0ZSBTZXJ2aWNlczCCASIwDQYJKoZIhvcNAQEBBQADggEP
ADCCAQoCggEBAL5AnfRu4ep2hxxNRUSOvkbIgwadwSr+GB+O5AL686tdUIoWMQua
BtDFcCLNSS1UY8y2bmhGC1Pqy0wkwLxyTurxFa70VJoSCsN6sjNg4tqJVfMiWPPe
3M/vg4aijJRPn2jymJBGhCfHdr/jzDUsi14HZGWCwEiwqJH5YZ92IFCokcdmtet4
YgNW8IoaE+oxox6gmf049vYnMlhvB/VruPsUK6+3qszWY19zjNoFmag4qMsXeDZR
rOme9Hg6jc8P2ULimAyrL58OAd7vn5lJ8S3frHRNG5i1R8XlKdH5kBjHYpy+g8cm
ez6KJcfA3Z3mNWgQIJ2P2N7Sw4ScDV7oL8kCAwEAAaOBwDCBvTAdBgNVHQ4EFgQU
oBEKIz6W8Qfs4q8p74Klf9AwpLQwDgYDVR0PAQH/BAQDAgEGMA8GA1UdEwEB/wQF
MAMBAf8wewYDVR0fBHQwcjA4oDagNIYyaHR0cDovL2NybC5jb21vZG9jYS5jb20v
QUFBQ2VydGlmaWNhdGVTZXJ2aWNlcy5jcmwwNqA0oDKGMGh0dHA6Ly9jcmwuY29t
b2RvLm5ldC9BQUFDZXJ0aWZpY2F0ZVNlcnZpY2VzLmNybDANBgkqhkiG9w0BAQUF
AAOCAQEACFb8AvCb6P+k+tZ7xkSAzk/ExfYAWMymtrwUSWgEdujm7l3sAg9g1o1Q
GE8mTgHj5rCl7r+8dFRBv/38ErjHT1r0iWAFf2C3BUrz9vHCv8S5dIa2LX1rzNLz
Rt0vxuBqw8M0Ayx9lt1awg6nCpnBBYurDC/zXDrPbDdVCYfeU0BsWO/8tqtlbgT2
G9w84FoVxp7Z8VlIMCFlA2zs6SFz7JsDoeA3raAVGI/6ugLOpyypEBMs1OUIJqsi
l2D4kF501KKaU73yqWjgom7C12yxow+ev+to51byrvLjKzg6CYG1a4XXvi3tPxq3
smPi9WIsgtRqAEFQ8TmDn5XpNpaYbg==
-----END CERTIFICATE-----
)PEM";
#endif

// Logika pembacaan sensor, servo, dan konfirmasi paket.
struct InputStabil {
  bool kandidat = false;
  bool nilai = false;
  uint32_t sejak = 0;

  void mulai(bool kondisi, uint32_t sekarang) {
    kandidat = nilai = kondisi;
    sejak = sekarang;
  }

  bool baca(bool mentah, uint32_t sekarang, uint32_t jeda) {
    if (mentah != kandidat) {
      kandidat = mentah;
      sejak = sekarang;
    }
    if (sekarang - sejak >= jeda) nilai = kandidat;
    return nilai;
  }
};

enum class TargetSelot : uint8_t { BelumDiperintah, Buka, Kunci };

struct StatusPintu {
  bool tertutup = false;
  bool tangan = false;
  bool targetBuka = false;
  bool gagalTutup = false;
  bool gagalBuka = false;
  bool irLuarTerlaluLama = false;
  bool pwmSiap = false;
  bool pwmSelotSiap = false;
  TargetSelot targetSelot = TargetSelot::BelumDiperintah;
  uint16_t jarakPaketMm = 0;  // 0 berarti belum ada pengukuran valid.
  bool paketTerkonfirmasi = false;
  bool adaPaket = false;
  bool blokirIrLuar = true;
  bool sesiPemilik = false;
  bool punyaDurasi = false;
  uint32_t jumlahBuka = 0;
  uint32_t jumlahSiklus = 0;
  uint32_t durasiTerakhirMs = 0;
};

constexpr int PIN_IR = 27;
constexpr int PIN_REED = 26;
constexpr int PIN_TRIG = 14;
constexpr int PIN_ECHO = 32;  // Hubungkan lewat pembagi tegangan 5 V ke sekitar 3 V.
// Isi dengan median jarak ke dasar kotak kosong saat pintu rapat.
// Contoh: 27,4 cm ditulis 274. Nilai 0 mengaktifkan mode kalibrasi lokal.
constexpr uint16_t JARAK_KOSONG_MM = 142;
constexpr uint16_t SELISIH_PAKET_MM = 30;
constexpr uint16_t TOLERANSI_KOSONG_MM = 10;
constexpr uint16_t JARAK_MIN_MM = 20;
constexpr uint16_t JARAK_MAKS_MM = 1000;
constexpr uint32_t INTERVAL_ULTRASONIK_MS = 75;
constexpr uint32_t TIMEOUT_ECHO_US = 7000;
constexpr uint32_t KONFIRMASI_PAKET_MS = 1000;
static_assert(SELISIH_PAKET_MM > TOLERANSI_KOSONG_MM,
              "Ambang paket harus di luar toleransi kosong.");
static_assert(JARAK_KOSONG_MM == 0 ||
              (JARAK_KOSONG_MM >= JARAK_MIN_MM + SELISIH_PAKET_MM &&
               JARAK_KOSONG_MM + TOLERANSI_KOSONG_MM <= JARAK_MAKS_MM),
              "Jarak kalibrasi di luar rentang pengukuran sketch.");
constexpr int PIN_SERVO = 25;
constexpr int PIN_SERVO_SELOT = 33;  // Ubah jika GPIO33 sudah terpakai.
// Nilai awal untuk uji tanpa linkage. Kalibrasi sebelum memasang selot.
constexpr int SUDUT_SELOT_BUKA = 0;
constexpr int SUDUT_SELOT_KUNCI = 180;
constexpr uint32_t JEDA_SELOT_BUKA_MS = 700;  // Sesuaikan dengan hasil pengukuran.
constexpr int IR_AKTIF = LOW;
constexpr int REED_SAAT_TUTUP = LOW;
constexpr int SUDUT_TUTUP = 0;
constexpr int SUDUT_BUKA = 180;  // Kalibrasi dengan linkage lepas sebelum dipakai.
constexpr bool MODE_BASELINE_MQTT = false;  // true hanya untuk uji pembanding
constexpr uint32_t JEDA_PEMILIK_MS = 15000;
constexpr char TOPIK_RPC[] = "v1/devices/me/rpc/request/+";
constexpr char AWAL_TOPIK_RPC[] = "v1/devices/me/rpc/request/";
constexpr uint32_t HEARTBEAT_MS = 60000;
constexpr uint32_t ULANG_MQTT_MS = 5000;
constexpr char TOPIK[] = "v1/devices/me/telemetry";

Servo servo;
Servo servoSelot;
InputStabil ir;
InputStabil reed;
// State lokal ini hanya diakses dari setup() dan loop().
StatusPintu status;
uint32_t waktuTanganTerakhir = 0;
uint32_t waktuIrKosong = 0;
uint32_t waktuPosisiSesuai = 0;
uint32_t waktuMulaiBuka = 0;
bool paketTersimpan = false;
bool siapTerima = false;
bool irBolehPicu = false;
bool pemilikMintaTutup = false;
bool pemilikMenungguSelot = false;
bool perluTutupSaatBoot = false;
uint32_t waktuPerintahSelot = 0;
bool pernahBukaSaatAmbil = false;
uint32_t waktuAktifPemilik = 0;
Preferences memori;
bool memoriSiap = false;
bool sedangMengukur = false;
bool sedangPeriksaPaket = false;
bool kandidatPaket = false;
uint32_t waktuKandidatPaket = 0;
uint32_t waktuUkurPaket = 0;
uint32_t waktuLogJarak = 0;
QueueHandle_t antreanStatus = nullptr;
QueueHandle_t antreanPemilik = nullptr;

enum class PerintahPintu : uint8_t { Buka, Tutup };
char bootId[9];

// Deklarasi untuk fungsi yang memakai tipe StatusPintu.
bool statusBerubah(const StatusPintu& lama, const StatusPintu& baru);
const char* statusPaket(const StatusPintu& s);
const char* teksTargetSelot(const StatusPintu& s);
void perintahSelot(TargetSelot target, uint32_t sekarang);
bool selotSudahDiberiWaktuBuka(uint32_t sekarang);
void siapkanServoPintu();
void tampilkanStatus(const StatusPintu& s);
bool kirimTelemetri(PubSubClient& mqtt, const StatusPintu& s, uint32_t nomor);
void tugasJaringan(void*);
void terimaRpc(PubSubClient& mqtt, const char* topik, const uint8_t* payload, unsigned int panjang);
void setup();
void loop();

bool statusBerubah(const StatusPintu& lama, const StatusPintu& baru) {
  return lama.tertutup != baru.tertutup ||
         lama.tangan != baru.tangan ||
         lama.targetBuka != baru.targetBuka ||
         lama.gagalTutup != baru.gagalTutup ||
         lama.gagalBuka != baru.gagalBuka ||
         lama.pwmSiap != baru.pwmSiap ||
         lama.pwmSelotSiap != baru.pwmSelotSiap ||
         lama.targetSelot != baru.targetSelot ||
         lama.irLuarTerlaluLama != baru.irLuarTerlaluLama ||
         (lama.jarakPaketMm != 0) != (baru.jarakPaketMm != 0) ||
         lama.paketTerkonfirmasi != baru.paketTerkonfirmasi ||
         lama.adaPaket != baru.adaPaket ||
         lama.blokirIrLuar != baru.blokirIrLuar ||
         lama.sesiPemilik != baru.sesiPemilik ||
         lama.jumlahBuka != baru.jumlahBuka ||
         lama.jumlahSiklus != baru.jumlahSiklus;
}

const char* statusPaket(const StatusPintu& s) {
  if (JARAK_KOSONG_MM == 0) return "BELUM DIKALIBRASI";
  if (!s.paketTerkonfirmasi) return "BELUM DIKONFIRMASI";
  return s.adaPaket ? "ADA PAKET" : "KOSONG";
}

const char* teksTargetSelot(const StatusPintu& s) {
  if (!s.pwmSelotSiap) return "NONAKTIF";
  switch (s.targetSelot) {
    case TargetSelot::Buka: return "BUKA";
    case TargetSelot::Kunci: return "KUNCI";
    default: return "BELUM DIPERINTAH";
  }
}

void tampilkanStatus(const StatusPintu& s) {
  Serial.printf("[EDGE] IR=%d reed=%d | pintu=%s target=%s | paket=%s blokir_ir_luar=%d pemilik=%d | gagal_tutup=%d gagal_buka=%d ir_aktif_lama=%d pwm=%d | target_selot=%s | buka=%lu siklus=%lu\n",
    digitalRead(PIN_IR), digitalRead(PIN_REED),
    s.tertutup ? "TERTUTUP" : "BELUM TERTUTUP",
    !s.pwmSiap ? "NONAKTIF" : s.targetBuka ? "BUKA" : "TUTUP",
    statusPaket(s), s.blokirIrLuar, s.sesiPemilik, s.gagalTutup, s.gagalBuka,
    s.irLuarTerlaluLama, s.pwmSiap, teksTargetSelot(s),
    static_cast<unsigned long>(s.jumlahBuka), static_cast<unsigned long>(s.jumlahSiklus));
  if (antreanStatus != nullptr) xQueueOverwrite(antreanStatus, &s);
}

// Bab 3: susun JSON, lalu publish lewat PubSubClient.
bool kirimTelemetri(PubSubClient& mqtt, const StatusPintu& s, uint32_t nomor) {
  JsonDocument data;
  data["boot_id"] = bootId;
  data["mqtt_seq"] = nomor;
  data["pintu_tertutup"] = s.tertutup;
  data["tangan_terdeteksi"] = s.tangan;
  data["target_buka"] = s.targetBuka;
  data["gagal_tutup"] = s.gagalTutup;
  data["gagal_buka"] = s.gagalBuka;
  data["ir_luar_aktif_lama"] = s.irLuarTerlaluLama;
  data["pwm_servo_siap"] = s.pwmSiap;
  data["target_selot"] = teksTargetSelot(s);
  data["ir_dalam_aktif"] = false;  // Field lama untuk kompatibilitas dashboard.
  data["sensor_paket"] = "HC-SR04";
  data["jarak_paket_valid"] = s.jarakPaketMm != 0;
  if (s.jarakPaketMm != 0) data["jarak_paket_cm"] = s.jarakPaketMm / 10.0f;
  data["paket_terkonfirmasi"] = s.paketTerkonfirmasi;
  data["status_paket"] = statusPaket(s);
  data["blokir_ir_luar"] = s.blokirIrLuar;
  data["sesi_pemilik"] = s.sesiPemilik;
  data["jumlah_buka"] = s.jumlahBuka;
  data["jumlah_siklus"] = s.jumlahSiklus;
  if (s.punyaDurasi) data["durasi_buka_ms"] = s.durasiTerakhirMs;

  char payload[640];
  if (data.overflowed() || measureJson(data) >= sizeof(payload)) return false;
  serializeJson(data, payload);
  return mqtt.publish(TOPIK, payload);
}

// RPC hanya memasukkan perintah ke antrean. Servo tetap dijalankan oleh loop().
void terimaRpc(PubSubClient& mqtt, const char* topik, const uint8_t* payload, unsigned int panjang) {
  if (strncmp(topik, AWAL_TOPIK_RPC, sizeof(AWAL_TOPIK_RPC) - 1) != 0) return;
  const char* id = topik + sizeof(AWAL_TOPIK_RPC) - 1;
  if (!*id || strlen(id) > 48 || strchr(id, '/')) return;

  char balasan[88];
  snprintf(balasan, sizeof(balasan), "v1/devices/me/rpc/response/%s", id);
  JsonDocument rpc;
  if (panjang > 160 || deserializeJson(rpc, payload, panjang)) {
    mqtt.publish(balasan, "{\"diterima\":false,\"alasan\":\"payload tidak valid\"}");
    return;
  }

  const char* metode = rpc["method"] | "";
  PerintahPintu perintah;
  if (strcmp(metode, "bukaPintu") == 0) perintah = PerintahPintu::Buka;
  else if (strcmp(metode, "tutupPintu") == 0) perintah = PerintahPintu::Tutup;
  else {
    mqtt.publish(balasan, "{\"diterima\":false,\"alasan\":\"metode tidak dikenal\"}");
    return;
  }

  const bool masuk = antreanPemilik != nullptr && xQueueSend(antreanPemilik, &perintah, 0) == pdPASS;
  mqtt.publish(balasan, masuk ? "{\"diterima\":true}" :
                               "{\"diterima\":false,\"alasan\":\"antrean tidak tersedia\"}");
}

// Tugas jaringan terpisah agar percobaan koneksi tidak menahan loop() servo.
void tugasJaringan(void*) {
  WiFiClientSecure tls;
  tls.setCACert(TB_ROOT_CA);
  tls.setHandshakeTimeout(6);
  PubSubClient mqtt(tls);
  mqtt.setServer(TB_HOST, 8883);
  if (!mqtt.setBufferSize(768)) {
    Serial.println("[NET] Gagal mengalokasikan buffer MQTT");
    vTaskDelete(nullptr);
    return;
  }
  mqtt.setSocketTimeout(3);
  mqtt.setKeepAlive(15);
  mqtt.setCallback([&mqtt](char* topik, uint8_t* isi, unsigned int panjang) {
    terimaRpc(mqtt, topik, isi, panjang);
  });

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  char clientId[30];
  snprintf(clientId, sizeof(clientId), "smartbox-%s", bootId);
  StatusPintu terbaru;
  StatusPintu diterima;
  bool perluKirim = false;
  bool waktuDiminta = false;
  uint32_t waktuNtp = 0;
  uint32_t percobaan = millis() - ULANG_MQTT_MS;
  uint32_t kirimTerakhir = 0;
  uint32_t jumlahPublish = 0;
  const uint32_t intervalKirim = MODE_BASELINE_MQTT ? 1000 : HEARTBEAT_MS;

  for (;;) {
    if (xQueueReceive(antreanStatus, &diterima, 0) == pdPASS) {
      perluKirim = perluKirim || statusBerubah(terbaru, diterima);
      terbaru = diterima;
    }
    uint32_t sekarang = millis();
    if (WiFi.status() != WL_CONNECTED) {
      if (tls.connected()) tls.stop();
    } else if (time(nullptr) < 1704067200) {
      if (!waktuDiminta || sekarang - waktuNtp >= 60000) {
        Serial.println("[NET] Wi-Fi siap, menunggu waktu NTP untuk TLS");
        configTime(0, 0, "pool.ntp.org", "time.google.com");
        waktuDiminta = true;
        waktuNtp = sekarang;
      }
    } else {
      if (!mqtt.connected() && sekarang - percobaan >= ULANG_MQTT_MS) {
        if (mqtt.connect(clientId, TB_TOKEN, "")) {
          Serial.printf("[NET] MQTT TLS siap di %s:8883\n", TB_HOST);
          if (antreanPemilik != nullptr &&
              !mqtt.subscribe(TOPIK_RPC)) Serial.println("[NET] Subscribe RPC gagal");
          perluKirim = true;
          kirimTerakhir = millis() - intervalKirim;
        } else {
          Serial.printf("[NET] MQTT gagal, rc=%d\n", mqtt.state());
          tls.stop();
        }
        percobaan = millis();
      }

      if (mqtt.connected() && mqtt.loop()) {
        // Gunakan kondisi terbaru jika ada perubahan selama handshake TLS.
        if (xQueueReceive(antreanStatus, &diterima, 0) == pdPASS) {
          perluKirim = perluKirim || statusBerubah(terbaru, diterima);
          terbaru = diterima;
        }
        const bool kirimSaatBerubah = !MODE_BASELINE_MQTT && perluKirim;
        if (kirimSaatBerubah || millis() - kirimTerakhir >= intervalKirim) {
          if (kirimTelemetri(mqtt, terbaru, jumlahPublish + 1)) {
            perluKirim = false;
            kirimTerakhir = millis();
            Serial.printf("[NET] mqtt_ok=%lu\n", static_cast<unsigned long>(++jumlahPublish));
          } else {
            tls.stop();
          }
        }
      }
    }
    delay(50);
  }
}

void siapkanServoPintu() {
  servo.setPeriodHertz(50);
  servo.attach(PIN_SERVO, 925, 2075);
  status.pwmSiap = servo.attached();
  if (status.pwmSiap) servo.write(SUDUT_TUTUP);
  else Serial.println("[EDGE] ERROR: PWM servo tidak bisa diaktifkan pada D25");
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_IR, INPUT);
  pinMode(PIN_REED, INPUT_PULLUP);
  pinMode(PIN_TRIG, OUTPUT);
  digitalWrite(PIN_TRIG, LOW);
  pinMode(PIN_ECHO, INPUT);

  servoSelot.setPeriodHertz(50);
  servoSelot.attach(PIN_SERVO_SELOT, 1000, 2050);
  status.pwmSelotSiap = servoSelot.attached();
  if (!status.pwmSelotSiap) {
    Serial.printf("[EDGE] ERROR: PWM selot tidak bisa diaktifkan pada GPIO%d\n", PIN_SERVO_SELOT);
  }

  const uint32_t sekarang = millis();
  // Mulai dengan IR tidak aktif. Perubahan IR perlu stabil 100 ms.
  ir.mulai(false, sekarang);
  reed.mulai(digitalRead(PIN_REED) == REED_SAAT_TUTUP, sekarang);
  status.tertutup = reed.nilai;
  memoriSiap = memori.begin("smartbox", false);
  if (memoriSiap) paketTersimpan = memori.getBool("blokir", false);
  else Serial.println("[EDGE] Memori blokir tidak tersedia");
  waktuUkurPaket = sekarang - INTERVAL_ULTRASONIK_MS;
  if (status.tertutup) {
    siapkanServoPintu();
  } else if (status.pwmSelotSiap) {
    // Jika restart saat pintu terbuka, beri selot waktu mundur sebelum pintu ditutup.
    perintahSelot(TargetSelot::Buka, sekarang);
    perluTutupSaatBoot = true;
  }
  waktuPosisiSesuai = waktuIrKosong = sekarang;
  snprintf(bootId, sizeof(bootId), "%08lx", static_cast<unsigned long>(esp_random()));

  antreanPemilik = xQueueCreate(4, sizeof(PerintahPintu));
  if (antreanPemilik == nullptr) Serial.println("[EDGE] Antrean kontrol pemilik tidak tersedia.");

  const bool jaringanDiisi = WIFI_SSID[0] != '\0' && TB_TOKEN[0] != '\0';
  const bool caDiisi = strstr(TB_ROOT_CA, "-----BEGIN CERTIFICATE-----") != nullptr &&
                       strstr(TB_ROOT_CA, "GANTI_DENGAN") == nullptr;
  if (jaringanDiisi && caDiisi) {
    antreanStatus = xQueueCreate(1, sizeof(StatusPintu));
    if (antreanStatus != nullptr) {
      xQueueOverwrite(antreanStatus, &status);
      if (xTaskCreate(tugasJaringan, "mqtt-tls", 8192, nullptr, 1, nullptr) != pdPASS) {
        vQueueDelete(antreanStatus);
        antreanStatus = nullptr;
      }
    }
    if (antreanStatus == nullptr) Serial.println("[NET] Tugas jaringan gagal. Mode lokal aktif.");
  } else {
    Serial.println("[NET] Mode lokal. Untuk MQTT, isi Wi-Fi, token, dan CA resmi.");
  }
  tampilkanStatus(status);
}

void catatPosisiPintu(bool tertutup, uint32_t sekarang) {
  if (tertutup == status.tertutup) return;
  status.tertutup = tertutup;

  if (!tertutup) {
    ++status.jumlahBuka;
    waktuMulaiBuka = sekarang;
    sedangMengukur = true;
  } else if (sedangMengukur) {
    ++status.jumlahSiklus;
    status.durasiTerakhirMs = sekarang - waktuMulaiBuka;
    status.punyaDurasi = true;
    sedangMengukur = false;
  }
}

void perintahSelot(TargetSelot target, uint32_t sekarang) {
  if (!status.pwmSelotSiap || status.targetSelot == target) return;
  if (target == TargetSelot::Kunci && (!status.tertutup || status.targetBuka)) return;
  servoSelot.write(target == TargetSelot::Kunci ? SUDUT_SELOT_KUNCI : SUDUT_SELOT_BUKA);
  status.targetSelot = target;
  waktuPerintahSelot = sekarang;
}

bool selotSudahDiberiWaktuBuka(uint32_t sekarang) {
  return status.pwmSelotSiap && status.targetSelot == TargetSelot::Buka &&
         sekarang - waktuPerintahSelot >= JEDA_SELOT_BUKA_MS;
}

void ubahTargetServo(bool buka, uint32_t sekarang) {
  if (!status.pwmSiap || status.targetBuka == buka) return;
  if (buka && !selotSudahDiberiWaktuBuka(sekarang)) return;
  status.targetBuka = buka;
  siapTerima = false;
  servo.write(buka ? SUDUT_BUKA : SUDUT_TUTUP);
  waktuPosisiSesuai = sekarang;
}

void aturServoDanAlarm(uint32_t sekarang) {
  if (status.tangan) waktuTanganTerakhir = sekarang;
  else waktuIrKosong = sekarang;
  status.irLuarTerlaluLama = status.tangan && sekarang - waktuIrKosong >= 20000;
  if (perluTutupSaatBoot) {
    if (status.tangan || !selotSudahDiberiWaktuBuka(sekarang)) return;
    perluTutupSaatBoot = false;
    siapkanServoPintu();
    waktuPosisiSesuai = sekarang;
  }
  if (!status.pwmSiap || !status.pwmSelotSiap) return;

  PerintahPintu perintah;
  while (antreanPemilik != nullptr && xQueueReceive(antreanPemilik, &perintah, 0) == pdPASS) {
    if (perintah == PerintahPintu::Buka) {
      if (!status.sesiPemilik) pernahBukaSaatAmbil = false;
      status.sesiPemilik = true;
      pemilikMintaTutup = false;
      waktuAktifPemilik = sekarang;
      pemilikMenungguSelot = !status.targetBuka;
    } else if (pemilikMenungguSelot) {
      // Perintah tutup saat selot bergerak membatalkan pembukaan yang belum dimulai.
      pemilikMenungguSelot = false;
    } else if (status.targetBuka) {
      pemilikMintaTutup = true;
    }
  }

  if (pemilikMenungguSelot) {
    perintahSelot(TargetSelot::Buka, sekarang);
    if (selotSudahDiberiWaktuBuka(sekarang)) {
      ubahTargetServo(true, sekarang);
      waktuAktifPemilik = sekarang;
      pemilikMenungguSelot = false;
    }
  }

  const bool bolehMulai = siapTerima && !paketTersimpan && !status.sesiPemilik;
  if (!bolehMulai) irBolehPicu = false;
  else if (!status.tangan) irBolehPicu = true;

  if (status.sesiPemilik) {
    if (status.targetBuka && !status.tertutup) pernahBukaSaatAmbil = true;
    if (status.tangan) waktuAktifPemilik = sekarang;
  }

  if (status.targetBuka && !status.tangan) {
    const bool waktunyaTutup = status.sesiPemilik
        ? sekarang - waktuAktifPemilik >= JEDA_PEMILIK_MS
        : sekarang - waktuTanganTerakhir >= 8000;
    if (pemilikMintaTutup || waktunyaTutup) {
      pemilikMintaTutup = false;
      ubahTargetServo(false, sekarang);
    }
  } else if (!status.targetBuka && status.tangan && bolehMulai &&
             irBolehPicu && status.tertutup && selotSudahDiberiWaktuBuka(sekarang)) {
    irBolehPicu = false;
    ubahTargetServo(true, sekarang);
  }

  const bool posisiSesuai = status.tertutup == !status.targetBuka;
  if (posisiSesuai) waktuPosisiSesuai = sekarang;
  const bool terlambat = !posisiSesuai && sekarang - waktuPosisiSesuai >= 3000;
  status.gagalTutup = terlambat && !status.targetBuka;
  status.gagalBuka = terlambat && status.targetBuka;
}

void simpanBlokirPaket(bool aktif) {
  if (aktif == paketTersimpan) return;
  paketTersimpan = aktif;
  if (memoriSiap && memori.putBool("blokir", aktif) == 0) {
    Serial.println("[EDGE] Gagal menyimpan status blokir");
  }
}

uint16_t ukurJarakPaketMm() {
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  const unsigned long durasiUs = pulseIn(PIN_ECHO, HIGH, TIMEOUT_ECHO_US);
  const unsigned long jarakMm = (durasiUs * 343UL + 1000UL) / 2000UL;
  if (jarakMm < JARAK_MIN_MM || jarakMm > JARAK_MAKS_MM) return 0;
  return static_cast<uint16_t>(jarakMm);
}

void cekPaket(uint32_t sekarang) {
  if (pemilikMenungguSelot || status.targetBuka || !status.tertutup) {
    siapTerima = false;
    sedangPeriksaPaket = false;
    status.paketTerkonfirmasi = false;
    status.jarakPaketMm = 0;
    return;
  }
  if (sekarang - waktuUkurPaket < INTERVAL_ULTRASONIK_MS) return;
  if (sekarang - waktuUkurPaket >= 2 * INTERVAL_ULTRASONIK_MS) {
    sedangPeriksaPaket = false;
  }
  waktuUkurPaket = sekarang;
  const uint16_t jarakMm = ukurJarakPaketMm();
  status.jarakPaketMm = jarakMm;

  if (sekarang - waktuLogJarak >= 1000) {
    waktuLogJarak = sekarang;
    if (jarakMm == 0) Serial.println("[HC-SR04] Echo tidak valid atau di luar rentang.");
    else Serial.printf("[HC-SR04] jarak=%.1f cm\n", jarakMm / 10.0f);
  }

  const bool paketDekat = jarakMm != 0 && jarakMm + SELISIH_PAKET_MM <= JARAK_KOSONG_MM;
  const bool dasarTerdeteksi = jarakMm != 0 &&
      jarakMm + TOLERANSI_KOSONG_MM >= JARAK_KOSONG_MM &&
      jarakMm <= JARAK_KOSONG_MM + TOLERANSI_KOSONG_MM;
  if (JARAK_KOSONG_MM == 0 || (!paketDekat && !dasarTerdeteksi)) {
    siapTerima = false;
    sedangPeriksaPaket = false;
    status.paketTerkonfirmasi = false;
    if (paketTersimpan) perintahSelot(TargetSelot::Kunci, sekarang);
    return;
  }

  if (!sedangPeriksaPaket || paketDekat != kandidatPaket) {
    sedangPeriksaPaket = true;
    kandidatPaket = paketDekat;
    waktuKandidatPaket = sekarang;
    siapTerima = false;
    status.paketTerkonfirmasi = false;
  }
  if (sekarang - waktuKandidatPaket < KONFIRMASI_PAKET_MS) return;

  status.adaPaket = kandidatPaket;
  status.paketTerkonfirmasi = true;
  if (status.adaPaket) simpanBlokirPaket(true);
  if (!status.adaPaket && status.sesiPemilik && pernahBukaSaatAmbil) {
    simpanBlokirPaket(false);
  }
  status.sesiPemilik = false;
  siapTerima = !status.adaPaket && !paketTersimpan;
  perintahSelot(paketTersimpan ? TargetSelot::Kunci : TargetSelot::Buka, sekarang);
}

// Protokol USB lokal. Baris log [EDGE] dan [NET] tetap tersedia untuk Arduino IDE.
void kirimStatusUsb() {
  JsonDocument data;
  data["jenis"] = "status";
  data["versi"] = 1;
  data["boot_id"] = bootId;
  data["status_paket"] = statusPaket(status);
  data["pintu_tertutup"] = status.tertutup;
  data["target_buka"] = status.targetBuka;
  data["target_selot"] = teksTargetSelot(status);
  data["jarak_paket_valid"] = status.jarakPaketMm != 0;
  if (status.jarakPaketMm != 0) data["jarak_paket_cm"] = status.jarakPaketMm / 10.0f;
  data["blokir_ir_luar"] = status.blokirIrLuar;
  data["gagal_tutup"] = status.gagalTutup;
  data["gagal_buka"] = status.gagalBuka;
  data["sesi_pemilik"] = status.sesiPemilik;
  data["jumlah_siklus"] = status.jumlahSiklus;
  data["siap_kontrol"] = antreanPemilik != nullptr && status.pwmSiap && status.pwmSelotSiap;
  // Tulis satu frame sekaligus agar awalan, JSON, dan newline tetap bersama.
  char frame[640] = "SMARTBOX ";
  const size_t awalan = strlen(frame);
  if (data.overflowed() || measureJson(data) + awalan + 2 > sizeof(frame)) return;
  const size_t len = serializeJson(data, frame + awalan, sizeof(frame) - awalan);
  frame[awalan + len] = '\n';
  Serial.write(reinterpret_cast<const uint8_t*>(frame), awalan + len + 1);
}

bool bacaPerintahUsb() {
  static char baris[12];
  static size_t panjang = 0;
  static bool buangBaris = false;
  bool perluStatus = false;
  for (uint8_t i = 0; i < 48 && Serial.available(); ++i) {
    const int c = Serial.read();
    if (c == '\r') continue;
    if (c != '\n') {
      if (c < 32 || c > 126 || panjang >= sizeof(baris) - 1) buangBaris = true;
      else if (!buangBaris) baris[panjang++] = static_cast<char>(c);
      continue;
    }
    baris[panjang] = '\0';
    if (!buangBaris) {
      const bool buka = strcmp(baris, "BUKA") == 0;
      const bool tutup = strcmp(baris, "TUTUP") == 0;
      if (buka || tutup) {
        const PerintahPintu perintah = buka ? PerintahPintu::Buka : PerintahPintu::Tutup;
        const bool diterima = antreanPemilik != nullptr && status.pwmSiap && status.pwmSelotSiap &&
                             xQueueSend(antreanPemilik, &perintah, 0) == pdPASS;
        Serial.printf("SMARTBOX {\"jenis\":\"balasan\",\"versi\":1,\"perintah\":\"%s\",\"diterima\":%s}\n",
                      buka ? "BUKA" : "TUTUP", diterima ? "true" : "false");
        perluStatus = true;
      } else if (strcmp(baris, "STATUS") == 0) {
        perluStatus = true;
      }
    }
    panjang = 0;
    buangBaris = false;
  }
  return perluStatus;
}

void loop() {
  const uint32_t sekarang = millis();
  const StatusPintu sebelumnya = status;

  status.tangan = ir.baca(digitalRead(PIN_IR) == IR_AKTIF, sekarang, 100);
  const bool rapat = reed.baca(digitalRead(PIN_REED) == REED_SAAT_TUTUP, sekarang, 40);
  catatPosisiPintu(rapat, sekarang);
  const bool statusDimintaUsb = bacaPerintahUsb();
  aturServoDanAlarm(sekarang);
  cekPaket(sekarang);
  status.blokirIrLuar = !siapTerima || paketTersimpan || status.sesiPemilik ||
                         !status.pwmSiap || !selotSudahDiberiWaktuBuka(sekarang);
  const bool berubah = statusBerubah(sebelumnya, status);
  if (berubah) {
    tampilkanStatus(status);
  } else if (antreanStatus != nullptr && sebelumnya.jarakPaketMm != status.jarakPaketMm) {
    // Perbarui nilai untuk heartbeat tanpa mengirim MQTT pada setiap pengukuran.
    xQueueOverwrite(antreanStatus, &status);
  }
  static uint32_t kirimUsbTerakhir = 0;
  if (berubah || statusDimintaUsb || sekarang - kirimUsbTerakhir >= 1000) {
    kirimStatusUsb();
    kirimUsbTerakhir = sekarang;
  }
  delay(10);
}
