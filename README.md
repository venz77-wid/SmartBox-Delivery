# Smart Delivery Box

Kotak penerima paket berbasis **ESP32** dengan pemantauan cloud (ThingsBoard Cloud EU) dan kontrol lokal lewat **Node-RED + USB serial**. Proyek akhir mata kuliah Internet of Things, Universitas Brawijaya.

**Penulis:** Steven Satria R (245150700111010) dan Angilbert Yohanes Sirait (245150707111002)
**Dosen pengampu:** Dr. Ir. Heru Nurwarsito, M.Kom.

## Fitur

- Deteksi tangan kurir dengan sensor IR luar, lalu pintu terbuka otomatis.
- Pintu menutup sekitar 8 detik setelah tangan terakhir terdeteksi.
- Deteksi isi kotak dengan HC-SR04 (kosong / ada paket), dikonfirmasi 1 detik.
- Setelah paket terkonfirmasi, IR luar diblokir dan servo selot mengunci pintu. Flag blokir disimpan di Preferences, jadi tetap ada setelah ESP32 restart.
- Pemilik dapat membuka kotak lewat dashboard (cloud RPC atau USB). Selot mundur lebih dulu, 700 ms kemudian pintu terbuka.
- Edge computing: keputusan pintu, paket, dan selot dijalankan di ESP32, tidak bergantung pada internet.
- Telemetri MQTT/TLS ke ThingsBoard hanya dikirim saat status berubah atau tiap 60 detik (heartbeat).
- Alarm "Pintu gagal menutup" di ThingsBoard.
- Dashboard lokal Node-RED lewat Web Serial (Chrome), jalan walau internet mati.

## Perangkat keras

| Komponen | Sambungan ESP32 | Keterangan |
|---|---|---|
| IR luar | OUT → GPIO27 | Aktif LOW, filter 100 ms |
| Reed switch MC-38 | GPIO26 dan GND | Pull-up internal, LOW = pintu tertutup |
| HC-SR04 | TRIG → GPIO14, ECHO → GPIO32 | VCC 5 V. ECHO lewat pembagi tegangan |
| Servo pintu | Sinyal → GPIO25 | Tutup 0°, buka 180° |
| Servo selot | Sinyal → GPIO33 | Buka 0°, kunci 180° |

Pembagi tegangan ECHO: `ECHO ── 2,2 kΩ ──┬── 3,3 kΩ ── GND`, titik tengah ke GPIO32 (≈ 3,0 V).
Ground ESP32, sensor, dan kedua servo disatukan. Pakai suplai 5 V yang cukup untuk arus kedua servo.

## Arsitektur singkat

```
Sensor/Servo ── ESP32 ──(Wi-Fi, MQTT/TLS 8883)── ThingsBoard Cloud EU ── Dashboard + Alarm + RPC
                  │
                  └──(USB serial 115200)── Chrome (Web Serial) ── Node-RED (/smartbox-usb)
```

## Struktur folder

> Sesuaikan dengan isi repositori kamu.

```
SmartBox-Delivery/
├── SmartBoxUSB/ (atau SmartDeliveryBox/)   # sketch Arduino
│   ├── *.ino
│   ├── Pintu.h
│   ├── secrets.example.h                   # templat kredensial (aman di-commit)
│   └── secrets.h                           # kredensial asli, JANGAN di-commit
├── smartbox-usb-nodered.json               # ekspor flow Node-RED
└── README.md
```

## Persiapan firmware

**Kebutuhan:** Arduino IDE 2.x, board package **esp32 by Espressif** (papan: *ESP32 Dev Module*), library **ESP32Servo**, **PubSubClient**, dan **ArduinoJson**.

1. Clone repositori:
   ```bash
   git clone https://github.com/venz77-wid/SmartBox-Delivery.git
   ```
2. Di folder sketch, salin templat kredensial:
   ```bash
   cp secrets.example.h secrets.h
   ```
   (di Windows: copy dan rename manual)
3. Isi `secrets.h`: SSID dan password Wi-Fi, serta access token device dari ThingsBoard.
   Sketch memuat `secrets.h` jika ada, dan memakai `secrets.example.h` jika tidak (`#if __has_include("secrets.h")`).
4. Pilih board **ESP32 Dev Module** dan port COM yang benar, lalu **Upload**.
5. Buka Serial Monitor di **115200** untuk melihat log `[EDGE]`, `[HC-SR04]`, `[NET]`, dan baris `SMARTBOX {json}`.

> **Keamanan:** jangan menulis kredensial asli di berkas yang di-commit. Pastikan `.gitignore` memuat `secrets.h`. Jika token pernah ter-push, ganti token device di ThingsBoard.

## Konfigurasi ThingsBoard

1. Buat device **SmartBox-K01** di ThingsBoard Cloud EU dan salin *access token*-nya ke `secrets.h`.
2. Broker: `mqtt.eu.thingsboard.cloud`, port **8883** (TLS). Firmware memverifikasi server dengan `setCACert`.
3. Telemetri dikirim ke topik `v1/devices/me/telemetry`. Key utama:
   `pintu_tertutup`, `status_paket`, `durasi_buka_ms`, `jumlah_siklus`, `target_selot`, `jarak_paket_cm`, `blokir_ir_luar`.
4. RPC dari dashboard: `bukaPintu` dan `tutupPintu`.
5. Buat alarm **"Pintu gagal menutup"** (severity Major) berdasarkan flag gagal tutup pada telemetri.
6. Untuk akun pemantau, buat peran **SmartBox Monitoring Only** (Read, Read Attributes, Read Telemetry). Peran ini tidak memuat RPC Call dan Read Credentials.
7. Retensi telemetri: node *Save Timeseries* pada Root Rule Chain memakai Default TTL 7 hari.

## Dashboard USB di Node-RED

1. Jalankan Node-RED, lalu **Import** `smartbox-usb-nodered.json` dan **Deploy**.
2. Buka `http://localhost:1880/smartbox-usb` di **Chrome**.
3. Klik tombol hubungkan, pilih port ESP32 (115200 baud).
4. Tombol **Buka pintu** dan **Tutup pintu** mengirim perintah langsung dari Chrome ke ESP32 lewat USB. Dashboard menampilkan status, jarak, target selot, dan hingga 12 perubahan terbaru.

Tutup Serial Monitor Arduino sebelum menghubungkan dari Chrome, karena port serial hanya bisa dipakai satu aplikasi.

## Perintah serial

| Perintah | Fungsi |
|---|---|
| `BUKA` | Pemilik membuka pintu (selot mundur dulu, lalu pintu) |
| `TUTUP` | Menutup pintu |
| `STATUS` | Meminta status terkini dalam format `SMARTBOX {json}` |

## Mode perbandingan MQTT (edge vs baseline)

Konstanta `MODE_BASELINE_MQTT` pada sketch:

- `true`: kirim telemetri sekitar 1 detik sekali (baseline).
- `false`: kirim hanya saat status berubah atau tiap 60 detik (edge).

Hasil satu pengukuran 120 detik pada 18 November 2026: baseline 120 publish, edge 49 publish (turun 59,2%). Angka ini dari satu pengukuran per mode, bukan rata-rata pengulangan.

## Ringkasan pengujian

- Klasifikasi isi: paket pada jarak 2,0–11,2 cm, kotak kosong pada 13,2–15,2 cm.
- Alur penerimaan dan pengambilan paket diverifikasi lewat Serial Monitor (log `[EDGE]`).
- Dashboard USB tetap berfungsi tanpa internet.
- Handshake TLS 1.2 ke port 8883 terekam di Wireshark.
- Dashboard bersama untuk Customer: telemetri terbaca, halaman admin (Rule Chains) ditolak.

Detail lengkap, tangkapan layar, dan analisis ada di laporan akhir.

## Batasan

- Selot adalah penahan mekanis tambahan pada prototipe kotak karton, bukan pengaman terhadap pembukaan paksa.
- Kejadian saat koneksi putus tidak dikirim ulang ke cloud setelah koneksi pulih (hanya status terkini).
- Kontrol USB bergantung pada akses fisik ke laptop dan port USB.

## Lisensi

Proyek akademik. Tentukan lisensi sendiri jika repositori akan dibuka untuk umum.
