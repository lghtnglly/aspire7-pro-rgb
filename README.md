<p align="center">
  <img src="assets/logo.png" alt="Aspire 7 Pro Hub" width="88" />
</p>

# Aspire 7 Pro Hub

Atur lampu keyboard, peredup layar, kecepatan layar, dan indikator baterai **Acer Aspire 7 Pro A715-59G** dari satu aplikasi Windows. Aplikasi ini ditulis dalam C dan memakai Win32. Bisa dijalankan tanpa hak administrator.

[![Jumlah unduhan berkas di GitHub Releases](https://img.shields.io/github/downloads/lghtnglly/aspire7-pro-rgb/total?label=unduhan)](UNDUHAN.md)

**[Unduh versi terbaru](https://github.com/lghtnglly/aspire7-pro-rgb/releases/latest)** · [Riwayat perubahan](CHANGELOG.md) · [Laporkan masalah](https://github.com/lghtnglly/aspire7-pro-rgb/issues)

**Baru di v2.3.0** · Pilih Hz saat memakai baterai dan charger, ganti warna setiap denyut, serta simpan profil Kerja dan Gim. Buka [panduan pembaruan](#pembaruan) jika Hub tidak bisa terhubung ke GitHub.

<p>
  <img src="assets/rgb-id.png" alt="Tab RGB dengan pratinjau keyboard, pilihan warna, durasi siklus dan kecerahan" width="46%" />
  <img src="assets/baterai-id.png" alt="Tab Baterai dengan contoh batas kecerahan 50 persen dan tiga kedipan" width="46%" />
</p>

## Mulai di sini

1. Pastikan laptop memakai Windows 64-bit, keyboard **RGB satu zona**, dan Control Center 3.0 bawaan Acer. Satu zona berarti semua tombol menyala dengan warna yang sama.
2. Pilih **installer** `Aspire7ProHub_Setup_v*.exe` untuk memasang aplikasi, atau simpan **versi portabel** `rgb_key.exe` di folder yang bisa Anda gunakan untuk menyimpan pengaturan.
3. Jalankan aplikasi. Buka **RGB → Statis**, pilih warna, lalu geser **Kecerahan**. Perubahan tersimpan otomatis di `rgb_key.ini` di samping aplikasi.
4. Secara bawaan, tombol **×** menyembunyikan jendela. Klik ikon di dekat jam Windows untuk membukanya kembali. Pilih **Keluar** untuk mematikan lampu, memulihkan peredup layar, dan menghentikan aplikasi.

Instalasi baru memakai bahasa Indonesia. Anda bisa memilih English di **Pengaturan → Bahasa**. Jika memperbarui versi lama, pengaturan bahasa, warna, dan pintasan sebelumnya tetap digunakan. Untuk membuat cadangan, tutup aplikasi lewat **Keluar** lalu salin `rgb_key.ini`.

## Pilih sesuai kegiatan Anda

| Kegiatan | Pengaturan yang bisa dicoba | Hasilnya |
| --- | --- | --- |
| Mengetik di malam hari | Statis, 30%, Redup setelah 30 detik | Warna stabil dan lampu meredup saat Anda membaca. |
| Kuliah atau bekerja tanpa charger | Statis, daya LED Hemat, batas kecerahan 40%, Mati setelah 15 detik | Lampu mati saat Anda berhenti mengetik. Kecerahan semula kembali saat charger dipasang. |
| Bermain gim | Layar → Baterai 60 Hz, Charger Aplikasi, lalu tambahkan gim | Saat memakai charger, layar naik ke Hz tinggi selama gim terlihat. Pilih Kembali agar Hz turun lagi saat gim ditutup. |
| Mengisi daya sampai batas FlexiCharger | Baterai → aktifkan indikator pengisian selesai, pilih 3 kali | Lampu berkedip hijau saat Windows melaporkan pengisian berhenti. |

Angka pada tabel adalah saran awal. Sesuaikan dengan ruangan dan kebiasaan Anda.

## RGB

| Mode | Cara kerja |
| --- | --- |
| **Statis** | Satu warna dengan kecerahan tetap. Pilihan paling ringan saat lampu perlu menyala. |
| **Denyut** | Pilih **Statis** untuk satu warna atau **Dinamis** untuk menggilir enam warna tersimpan. Setiap denyut berlangsung 4–15 detik. Warna berganti ketika lampu paling redup. |
| **Pelangi** | Warna berganti otomatis. Semakin panjang durasinya, semakin lambat perubahannya. |
| **Musik** | Kecerahan mengikuti audio yang diputar Windows. Pilih warna tetap atau dinamis. Naikkan kepekaan jika irama kurang terasa. |
| **Ikuti layar** | Lampu mengikuti rata-rata warna layar. Atur kehalusan transisi untuk mengurangi perubahan yang mendadak. |
| **Mati** | Lampu utama mati. Indikator baterai yang Anda aktifkan tetap dapat menyalakannya sebentar. |

- **Ubah warna** dengan memilih salah satu dari enam kotak, lalu pilih **Ubah**. Geser rona dan saturasi. Saturasi 0% menghasilkan putih. Tombol **Reset** mengembalikan keenam warna setelah konfirmasi.
- **Kecerahan** tersimpan per mode. Saat pertama kali memperbarui, Musik menggunakan kecerahan Denyut yang lama. Setelah itu keduanya bisa diatur sendiri.
- Di **Pengaturan → Saat tidak mengetik**, pilih **Tetap menyala**, **Redup**, atau **Mati**. Hanya penekanan tombol keyboard yang membangunkan lampu. Mouse dan touchpad tidak mengatur ulang waktu tunggu. Musik dan Ikuti layar tetap aktif selama dipilih.
- **Profil Kerja dan Gim** menyimpan mode, warna, kecerahan, jenis warna dan waktu jeda. Klik kanan ikon di dekat jam, pilih profil, lalu pilih **Simpan RGB saat ini**. Pilih **Gunakan profil** untuk memanggilnya. Denyut dinamis mengikuti enam warna yang sedang tersimpan, mulai dari posisi yang dipilih di profil.

### Memilih daya LED

Coba **RGB → Statis** dengan warna merah dan kecerahan yang sama. Buka **Pengaturan → Daya LED** untuk membandingkan ketiga pilihan.

| Pilihan | Skala intensitas maksimum | Batas jumlah kanal RGB sebelum pembulatan |
| --- | ---: | ---: |
| Hemat | 50% | 220 |
| Seimbang (bawaan) | 75% | 340 |
| Penuh | 100% | 510 |

Skala berlaku setelah pengaturan kecerahan dan juga berlaku pada indikator baterai. Saat warna campuran seperti putih melewati batas, ketiga kanal diturunkan bersama agar rona tetap serupa. Setelah 10 menit dengan jumlah kanal di atas 320, aplikasi mengurangi intensitas secara bertahap hingga 15%. Angka ini menggambarkan perintah RGB. Aplikasi tidak mengukur suhu, arus, atau usia LED.

Untuk penggunaan lama, coba **Statis**, **Hemat**, dan **Mati setelah 30 detik**. Mode Statis melewati pengiriman warna yang sama. Saat lampu mati karena jeda, animasi berhenti sampai ada penekanan tombol atau indikator baterai.

## Baterai

**Batas kecerahan** hanya berlaku pada lampu utama saat memakai baterai. Misalnya, jika kecerahan Pelangi 80% dan batasnya 40%, lampu memakai 40% hingga Anda memasang charger. Pilih 100% untuk melepas batas. Indikator baterai memakai kecerahan tersendiri.

**Baterai lemah** memicu tiga kedipan merah, lalu lampu padam. Aktifkan **Matikan lampu saat baterai lemah** agar aturan ini berlaku. Pilih **Windows** untuk mengikuti batas sistem atau **Manual** untuk menetapkan 5–40%. Menekan **−** atau **+** langsung beralih ke Manual dan mengubah angka yang terlihat. Batas ini hanya mengatur lampu.

Jika baterai masih 15% dan Anda menurunkan batas dari 15% ke 14%, lampu langsung kembali ke mode sebelumnya. Saat batas tidak berubah, aplikasi menunggu sampai baterai melewati batas lebih dari dua poin persentase atau charger terpasang. Ini mencegah lampu berkali-kali menyala dan mati saat pembacaan baterai naik turun.

**Jadwal tanpa kedip hijau** menghentikan indikator charger dan pengisian selesai dalam rentang jam setempat. Misalnya, pukul 22.00–07.00 mencakup tengah malam. Peringatan merah mengikuti sakelarnya sendiri. **Coba kedip** tetap bisa digunakan di luar kondisi baterai lemah.

**Charger terpasang** memicu dua kedipan hijau. Sakelarnya terpisah dari **Pengisian berhenti atau baterai penuh**. Anda bisa menonaktifkan salah satu atau keduanya.

**Pengisian selesai** terdeteksi ketika status Windows berubah dari mengisi menjadi berhenti, charger masih terpasang, dan baterai minimal 40%. Perubahan ini bisa terjadi pada 100% atau pada batas FlexiCharger. Aplikasi tidak mengubah BIOS, tidak menetapkan batas pengisian, dan tidak bisa memastikan alasan pengisian berhenti.

Pilih **Coba kedip** untuk mencoba 1–5 kedipan hijau tanpa menunggu baterai penuh. Setiap kedipan berlangsung sekitar 1,6 detik termasuk jeda gelap. Jika lampu sebelumnya mati karena tidak mengetik, lampu kembali mati setelah kedipan terakhir. Jika Anda mengetik saat indikator menyala, lampu mengikuti aktivitas terbaru. Peringatan baterai lemah mendapat prioritas.

## Layar

- **Peredup ekstra** mengurangi terang tampilan lewat pengaturan gamma. Nilai lebih tinggi membuat layar lebih gelap. Efeknya bergantung pada driver. Klik tengah ikon di dekat jam untuk mengaktifkan atau mematikan peredup.
- **Kecepatan layar** punya dua baris terpisah untuk **Baterai** dan **Charger**. Pilih sesuai kebiasaan Anda. Angka mengikuti kemampuan monitor pada resolusi saat ini. Panel yang hanya memiliki satu kecepatan tidak akan dipaksa berpindah.

<img src="assets/layar-id.png" alt="Pilihan 60 Hz di baterai dan mode Aplikasi saat memakai charger" width="410" />

| Kebutuhan pada layar 60/144 Hz | Baterai | Charger |
| --- | --- | --- |
| Biarkan kecepatan saat ini | Windows | Windows |
| Selalu hemat | 60 Hz | 60 Hz |
| Selalu cepat | 144 Hz | 144 Hz |
| Naik saat charger dipasang | 60 Hz | 144 Hz |
| Naik saat bermain di kedua sumber daya | Aplikasi | Aplikasi |
| Naik saat bermain dengan charger | 60 Hz | Aplikasi |
| Naik saat bermain di baterai, selalu cepat saat dicas | Aplikasi | 144 Hz |

**Windows** membiarkan Hz aktif tanpa mengubahnya. **Aplikasi** memakai Hz rendah sampai jendela aplikasi pilihan muncul. Klik **Tambah aplikasi** dan pilih berkas gim yang sebenarnya. Jendela yang diminimalkan tidak dihitung. Hub memeriksa daftar tiap kira-kira 3 detik hanya saat aturan ini membutuhkannya.

- **Kembali** menurunkan Hz begitu tidak ada lagi jendela pilihan yang terlihat. **Tetap tinggi** mempertahankan Hz tinggi sampai sumber daya atau aturan berganti, atau Hub dimulai ulang.
- Setelah charger dipasang atau dilepas, tunggu sekitar dua detik. Layar bisa gelap sebentar saat berganti kecepatan. Pintasan manual menjeda aturan sampai Anda memilih **Kembali otomatis** atau mengubah aturan.
- Klik nama layar untuk memilih monitor lain. Jika monitor terputus, Hub tidak mengalihkan pengaturan ke monitor lain. Perubahan Hz berlaku untuk sesi Windows saat ini. Hub tidak menulis ke pengaturan Hz permanen Windows.
- Instalasi baru memakai **Windows** pada kedua baris. Saat bermigrasi, Hub membaca pilihan lama dan daftar aplikasi. Jika Anda dulu menonaktifkan Hz rendah tetapi menyimpan daftar gim, tinjau kembali baris **Aplikasi** karena kini Hz rendah dipakai sebelum gim dibuka.

## Pintasan bawaan

| Tombol | Tindakan |
| --- | --- |
| `Alt + Shift + ↑ / ↓` | Naikkan atau turunkan kecerahan lampu |
| `Alt + Shift + → / ←` | Pilih warna berikutnya atau sebelumnya |
| `Ctrl + Alt + → / ←` | Ganti mode |
| `Ctrl + Alt + ↓` | Matikan lampu atau kembali ke mode terakhir |
| `Ctrl + Alt + [` atau `Ctrl + Alt + ]` | Buat layar lebih gelap atau lebih terang |
| `Ctrl + Alt + \` | Nyalakan atau matikan peredup |
| `Ctrl + Alt + R` | Ganti kecepatan layar secara manual |

Buka **Pengaturan → Pintasan keyboard**, pilih pintasan, lalu tekan kombinasi baru. Tekan **Esc** untuk membatalkan. Jika kombinasi sudah dipakai oleh fungsi lain di Hub, kedua pintasan bertukar. Jika gagal terdaftar di Windows, pilih kombinasi lain.

Di jendela utama, gunakan **Tab** atau **Shift + Tab** untuk berpindah, **Enter** atau **Spasi** untuk memilih, tombol panah untuk menggeser nilai, dan **Page Up / Page Down** untuk menggulir.

## Kinerja dan kompatibilitas

- Mode Statis yang sudah stabil memeriksa perubahan setiap 500 ms. Animasi memakai timer 60 ms. Hub membatasi kiriman warna biasa dengan jeda sedikitnya 50 ms, termasuk saat menggeser warna. Perintah khusus untuk menyalakan, membangunkan, dan mematikan lampu mengikuti urutan perangkat. Setelah dimatikan, lampu menunggu sedikitnya 250 ms sebelum dinyalakan kembali lewat kontrol biasa. Saat lampu mati karena jeda, timer animasi berhenti. Pemantauan daya dan pintasan tetap berjalan.
- Jendela memakai Segoe UI bawaan Windows, tanpa efek blur terus-menerus. Hanya pratinjau keyboard yang perlu digambar ulang saat warna berubah. Menyembunyikan jendela ke baki sistem melepaskan buffer gambar.
- Mode Musik memakai WASAPI loopback. Ikuti layar memakai DXGI dengan cadangan GDI. Pemrosesan audio dan gambar dilakukan secara lokal selama mode terkait aktif. Mode ini memerlukan lebih banyak sumber daya daripada Statis.
- Kontrol lampu menggunakan perintah sementara melalui `C:\Program Files (x86)\ControlCenter\InsydeDCHU.dll`. Jika muncul **RGB tidak tersedia**, periksa model laptop dan instalasi Control Center. Jika pembacaan tipe keyboard gagal atau hasilnya di luar tipe yang dikenali (0x06 dan 0x16), Hub tidak mengirim perintah RGB. Pemeriksaan awal ini tidak menjamin kecocokan atau umur perangkat.
- **Varian lain belum teruji.** [Acer Indonesia menyebut A715-59G-593X dengan Core 5 210H dan RTX 3050 4 GB](https://www.acerid.com/predator/rekomendasi-laptop-gaming-rtx-3050-di-bawah-15-juta). [Spesifikasi keyboard Acer](https://www.acer.com/id-id/laptops/aspire/aspire-7-intel/pdp/NH.DXUSN.001) mencantumkan tiga zona. Hub ini dirancang untuk satu zona. Kesamaan nama seri belum memastikan kecocokan pengendali keyboard.
- Tombol `Fn + *` dikendalikan perangkat. Saat aplikasi mendeteksi perubahan kecerahan dari Control Center, aplikasi menyerahkan kembali kendali lampu. Pilih mode RGB untuk mengambil alih lagi.
- Navigasi keyboard mengirim nama kontrol dan nilai penggeser sebagai pemberitahuan Windows UI Automation bila ada klien yang mendengarkan. Dukungan pembaca layar masih perlu diuji langsung.

## Pembaruan

Di **Pengaturan**, gulir ke **Cek pembaruan harian**. Hub memeriksa rilis beberapa detik setelah dibuka dan setiap 24 jam selama berjalan. Jika koneksi gagal saat pemeriksaan otomatis, Hub mencoba sekali lagi setelah 15 menit. Jika GitHub membatasi akses, Hub menunggu jadwal berikutnya.

- **Periksa** memeriksa versi sekarang, termasuk jika Anda pernah memilih **Nanti**. Pemberitahuan otomatis muncul satu kali per versi. Unduhan baru berjalan setelah Anda memilih **Perbarui**.
- **Buka GitHub** membuka [halaman rilis resmi](https://github.com/lghtnglly/aspire7-pro-rgb/releases/latest) di browser. Tombol ini juga tersedia di jendela pembaruan kalau unduhan gagal.
- **Pembaruan manual**. Di bagian *Assets*, unduh installer jika Anda memakai versi terpasang. Untuk versi portabel, unduh [rgb_key.exe](https://github.com/lghtnglly/aspire7-pro-rgb/releases/latest/download/rgb_key.exe). Pilih **Keluar** pada ikon Hub di dekat jam. Jalankan installer atau ganti berkas portabel lama di folder yang sama. Pertahankan `rgb_key.ini` agar pengaturan tetap tersimpan.

**Jika Anda memakai v2.1.3**, buka ulang Hub dengan pemeriksaan otomatis aktif agar versi baru terdeteksi. Bila versi Anda belum punya fitur ini, gunakan tautan rilis di atas. Hub memeriksa alamat `releases/latest` dan hanya membaca catatan perubahan jika ada versi yang lebih baru. Pemeriksaan ini tidak memakai kuota REST API GitHub.

[Statistik unduhan dan cara memasangnya di situs](UNDUHAN.md) menggunakan data publik GitHub. Aplikasi tidak mengirim laporan penggunaan.

## Kompilasi dan pengujian

Gunakan MinGW-w64 **x64** dengan header Windows 10 yang mendukung DPI per monitor. Perintah berikut dijalankan dari folder proyek di PowerShell. Sesuaikan lokasi GCC jika perlu.

```powershell
$env:PATH = 'C:\Program Files\CodeBlocks\MinGW\bin;' + $env:PATH
gcc.exe -dumpmachine  # x86_64-w64-mingw32

$flags = '-std=c11 -O2 -Wall -Wextra -Wpedantic -Werror'.Split(' ')
$libs = '-lgdiplus -ldxgi -ld3d11 -lwtsapi32 -lpowrprof -lshlwapi -lole32 -lcomctl32 -lcomdlg32 -lwinmm -ldwmapi -lshell32 -lgdi32 -luser32 -ladvapi32 -lwinhttp -loleaut32 -lm'.Split(' ')

# Kedua simulasi ini tidak memerlukan perangkat Acer.
gcc.exe @flags test_ec.c -o test_ec.exe @libs
.\test_ec.exe
gcc.exe @flags test_alert.c rgb_engine.c -o test_alert.exe @libs
.\test_alert.exe

# Aplikasi portabel
windres.exe --preprocessor=gcc --preprocessor-arg=-E --preprocessor-arg=-xc-header --preprocessor-arg=-DRC_INVOKED rgb_key.rc -O coff -o rgb_key.res
gcc.exe @flags -mwindows -municode -s rgb_key.c rgb_engine.c display_power.c rgb_key.res -o rgb_key.exe @libs

# Installer opsional dengan Inno Setup 6
& "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" setup.iss
```

`test_ec.c` menguji batas RGB, penundaan saat pengiriman gagal, dan penyaringan perintah yang sama. `test_alert.c` menguji pengisian, timer yang terlambat, batas baterai manual, pilihan Hz, urutan enam warna, notifikasi pembaruan serta penanganan gangguan koneksi dan pembatasan akses. Untuk pemeriksaan fisik, gunakan **Baterai → Coba kedip**, lalu ulangi saat lampu mati karena jeda. `test_rgb.c` adalah uji perangkat keras terpisah yang benar-benar mengendalikan lampu.

## Lisensi

Dibuat oleh [lghtnglly](https://github.com/lghtnglly). Kode tersedia dengan [lisensi MIT](LICENSE).
