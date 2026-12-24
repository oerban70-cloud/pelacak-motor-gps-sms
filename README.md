# Pelacak Motor GPS + SMS — ESP32 + NEO-6M + SIM800L (Tanpa Layar)

Alat pelacak motor yang benar-benar bisa dipakai: tersembunyi di bodi motor
**tanpa layar**, membaca posisi dari satelit GPS, lalu **mengirimnya ke HP
pemilik lewat SMS** berisi tautan Google Maps. Ini perbaikan konsep lama
yang hanya menampilkan koordinat di OLED di motor — pemilik tidak menerima
apa-apa saat motor hilang.

Video YouTube (Short): https://youtube.com/shorts/Ved8D3_1kGM
Video tutorial lengkap: https://www.youtube.com/watch?v=B8pgPYBFQBg
(channel [Sagalana](https://www.youtube.com/@sagalana8347)).

## Fitur
- SMS `LOKASI` → dibalas tautan peta + kecepatan.
- SMS `PARKIR` → titik parkir disimpan, mode jaga aktif. Motor bergerak
  lebih dari 100 meter dari titik itu → SMS peringatan + tautan peta,
  diulang tiap 5 menit selama masih di luar radius.
- SMS `JAGA OFF` → mode jaga mati.
- SMS `MATI 1234` → relay memutus pengapian. **Firmware menolak bila
  kecepatan GPS 5 km/jam atau lebih** agar motor tidak mati mendadak
  saat melaju. `HIDUP 1234` menyambung lagi. Ganti PIN-nya!
- Hanya nomor pemilik yang dilayani; status jaga/relay tersimpan di NVS.
- Bangun dari deep sleep oleh getaran SW-420 atau timer 15 menit.

## Wiring
Lihat `schematic.png`. Ringkasnya:

| Modul | Sambungan |
|---|---|
| NEO-6M TX / RX | GPIO16 / GPIO17, VCC 3V3 |
| SIM800L TX / RX | GPIO27 / GPIO26 lewat pembagi 1kΩ + 5,6kΩ |
| SIM800L VCC | **4,0V dari buck khusus + kapasitor 1000µF. JANGAN 5V, JANGAN pin 3V3 ESP32** (arus puncak 2A saat kirim SMS) |
| SW-420 DO | GPIO33, VCC 3V3 |
| Relay IN | GPIO25 (aktif LOW), VCC 5V; COM–NC seri di jalur pengapian |
| LED | GPIO2 seri 220Ω |
| Daya | Aki 12V → buck 5V; cadangan 18650 + TP4056 + boost 5V lewat dioda OR-ing; rel 5V → buck 4,0V khusus SIM800L |

## Cara pasang
1. Ganti `NOMOR_PEMILIK` dan `PIN_SMS` di sketch, upload ke ESP32.
2. Pasang kartu SIM aktif berpulsan SMS (SIM800L hanya jaringan **2G**).
3. Sembunyikan alat di bawah jok/bodi **plastik**, antena GPS menghadap
   langit. Di dalam rangka logam atau parkiran basement GPS tidak dapat fix.
4. Sambung daya ke aki lewat sekring; relay COM–NC seri di kabel pengapian
   (normal tersambung; relay aktif = pengapian putus).
5. Tes di tempat terbuka: kirim SMS `LOKASI`, lalu `PARKIR`, geser motor
   lebih dari 100 meter dan tunggu SMS peringatan.

## Peringatan keamanan
- Memutus pengapian hanya untuk motor sendiri, dan hanya saat motor
  berhenti. Jangan dipakai mengganggu kendaraan orang lain.
- Alat ini membantu menemukan, bukan jaminan motor kembali. Laporkan
  koordinatnya ke polisi; jangan hadapi pencuri sendiri.
- Sketch terverifikasi compile (332.728 byte, 25% flash ESP32), tetapi
  **belum dites fisik di motor sungguhan**. Angka arus/akurasinya dari
  datasheet, bukan pengukuran kami.

Lisensi MIT.
