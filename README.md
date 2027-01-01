<p align="center">
  <img src="assets/logo.png" alt="Aspire 7 Pro Hub" width="88" />
</p>

# Aspire 7 Pro Hub

Atur lampu keyboard, peredup layar, kecepatan layar, dan indikator baterai **Acer Aspire 7 Pro A715-59G** dari satu aplikasi Windows. Aplikasi ini ditulis dalam C dan memakai Win32. Bisa dijalankan tanpa hak administrator.

**[Unduh versi yang sudah dirilis](https://github.com/lghtnglly/aspire7-pro-rgb/releases/latest)** · [Riwayat perubahan](CHANGELOG.md) · [Laporkan masalah](https://github.com/lghtnglly/aspire7-pro-rgb/issues)

Panduan ini mengikuti kode **v2.2.0** di cabang `main`. Cek nomor versi di halaman unduhan. Fitur baru tersedia di berkas unduhan setelah rilis v2.2.0 diterbitkan.

<p>
  <img src="assets/rgb-id.png" alt="Tab RGB dengan pratinjau keyboard, pilihan warna, durasi siklus dan kecerahan" width="46%" />
  <img src="assets/baterai-id.png" alt="Tab Baterai dengan contoh batas kecerahan 50 persen dan tiga kedipan" width="46%" />
</p>

## Mulai di sini

1. Pastikan laptop memakai Windows 64-bit, keyboard **RGB satu zona**, dan Control Center 3.0 bawaan Acer. Satu zona berarti semua tombol menyala dengan warna yang sama.
2. Pilih **installer** `Aspire7ProHub_Setup_v*.exe` untuk memasang aplikasi, atau simpan **versi portabel** `rgb_key.exe` di folder yang bisa Anda gunakan untuk menyimpan pengaturan.
3. Jalankan aplikasi. Buka **RGB → Tetap**, pilih warna, lalu geser **Kecerahan**. Perubahan tersimpan otomatis di `rgb_key.ini` di samping aplikasi.
4. Secara bawaan, tombol **×** menyembunyikan jendela. Klik ikon di dekat jam Windows untuk membukanya kembali. Pilih **Keluar** untuk mematikan lampu, memulihkan peredup layar, dan menghentikan aplikasi.

Instalasi baru memakai bahasa Indonesia. Anda bisa memilih English di **Pengaturan → Bahasa**. Jika memperbarui versi lama, pengaturan bahasa, warna, dan pintasan sebelumnya tetap digunakan. Untuk membuat cadangan, tutup aplikasi lewat **Keluar** lalu salin `rgb_key.ini`.

## Pilih sesuai kegiatan Anda

| Kegiatan | Pengaturan yang bisa dicoba | Hasilnya |
| --- | --- | --- |
| Mengetik di malam hari | Tetap, 30%, Redup setelah 30 detik | Warna stabil dan lampu meredup saat Anda membaca. |
| Kuliah atau bekerja tanpa charger | Tetap, daya LED Hemat, batas kecerahan 40%, Mati setelah 15 detik | Lampu mati saat Anda berhenti mengetik. Kecerahan semula kembali saat charger dipasang. |
| Bermain gim | Tambahkan gim di Layar dan aktifkan Hz tinggi hanya saat charger terpasang | Layar beralih ke kecepatan tinggi ketika gim terdeteksi. Kecepatan itu bertahan setelah gim ditutup. |
| Mengisi daya sampai batas FlexiCharger | Baterai → aktifkan indikator pengisian selesai, pilih 3 kali | Lampu berkedip hijau saat Windows melaporkan pengisian berhenti. |

Angka pada tabel adalah saran awal. Sesuaikan dengan ruangan dan kebiasaan Anda.

## RGB

| Mode | Cara kerja |
| --- | --- |
| **Tetap** | Satu warna dengan kecerahan tetap. Pilihan paling ringan saat lampu perlu menyala. |
| **Denyut** | Satu warna meredup dan terang kembali. Atur durasi satu siklus dari 4 hingga 15 detik. |
| **Pelangi** | Warna berganti otomatis. Semakin panjang durasinya, semakin lambat perubahannya. |
| **Musik** | Kecerahan mengikuti audio yang diputar Windows. Pilih warna tetap atau dinamis. Naikkan kepekaan jika irama kurang terasa. |
| **Ikuti layar** | Lampu mengikuti rata-rata warna layar. Atur kehalusan transisi untuk mengurangi perubahan yang mendadak. |
| **Mati** | Lampu utama mati. Indikator baterai yang Anda aktifkan tetap dapat menyalakannya sebentar. |

- **Ubah warna** dengan memilih salah satu dari enam kotak, lalu pilih **Ubah**. Geser rona dan saturasi. Saturasi 0% menghasilkan putih. Tombol **Reset** mengembalikan keenam warna setelah konfirmasi.
- **Kecerahan** tersimpan per mode. Saat pertama kali memperbarui, Musik menggunakan kecerahan Denyut yang lama. Setelah itu keduanya bisa diatur sendiri.
- Di **Pengaturan → Saat tidak mengetik**, pilih **Tetap menyala**, **Redup**, atau **Mati**. Hanya penekanan tombol keyboard yang membangunkan lampu. Mouse dan touchpad tidak mengatur ulang waktu tunggu. Musik dan Ikuti layar tetap aktif selama dipilih.
- **Daya LED** membatasi daya gabungan warna merah, hijau, dan biru. Hemat cocok untuk penggunaan lama. Seimbang merupakan pilihan awal. Penuh mengizinkan keluaran lebih tinggi, terutama untuk putih.

## Baterai

**Batas kecerahan** hanya berlaku pada lampu utama saat memakai baterai. Misalnya, jika kecerahan Pelangi 80% dan batasnya 40%, lampu memakai 40% hingga Anda memasang charger. Pilih 100% untuk melepas batas. Indikator baterai memakai kecerahan tersendiri.

**Baterai lemah** memicu tiga kedipan merah, lalu lampu padam. Pasang charger untuk melanjutkan. Secara bawaan, ambang mengikuti Windows. Nonaktifkan **Ikuti batas dari Windows** untuk memilih 5–40% dengan tombol − dan +. Pengaturan ini hanya mengubah perilaku aplikasi.

**Charger terpasang** memicu dua kedipan hijau. Sakelarnya terpisah dari **Pengisian berhenti atau baterai penuh**. Anda bisa menonaktifkan salah satu atau keduanya.

**Pengisian selesai** terdeteksi ketika status Windows berubah dari mengisi menjadi berhenti, charger masih terpasang, dan baterai minimal 40%. Perubahan ini bisa terjadi pada 100% atau pada batas FlexiCharger. Aplikasi tidak mengubah BIOS, tidak menetapkan batas pengisian, dan tidak bisa memastikan alasan pengisian berhenti.

Pilih **Coba kedip** untuk mencoba 1–5 kedipan hijau tanpa menunggu baterai penuh. Setiap kedipan berlangsung sekitar 1,6 detik termasuk jeda gelap. Jika lampu sebelumnya mati karena tidak mengetik, lampu kembali mati setelah kedipan terakhir. Jika Anda mengetik saat indikator menyala, lampu mengikuti aktivitas terbaru. Peringatan baterai lemah mendapat prioritas.

## Layar

- **Peredup ekstra** mengurangi terang tampilan lewat pengaturan gamma. Nilai lebih tinggi membuat layar lebih gelap. Efeknya bergantung pada driver. Klik tengah ikon di dekat jam untuk mengaktifkan atau mematikan peredup.
- **Kecepatan layar** mengikuti kemampuan monitor yang dipilih. Pada panel 60/144 Hz, gunakan 60 Hz sebagai bawaan untuk menghemat daya. Pilih **Tambah aplikasi** agar gim tertentu memicu 144 Hz. Menutup atau meminimalkan gim tidak langsung mengembalikan 60 Hz.
- Jika kedua aturan aktif, mencabut charger mengembalikan 60 Hz dalam mode otomatis. Pintasan manual menjeda aturan tersebut. Klik **Kembali otomatis** untuk menjalankannya lagi.
- Aplikasi memilih panel internal secara bawaan. Klik nama layar untuk berpindah monitor. Perubahan tidak dialihkan ke monitor lain jika layar yang dipilih terputus.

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

- Mode Tetap yang sudah stabil memeriksa perubahan setiap 500 ms. Animasi memakai interval 35 ms. Saat lampu mati karena jeda, timer animasi berhenti. Pemantauan daya dan pintasan tetap berjalan.
- Jendela memakai Segoe UI bawaan Windows, tanpa efek blur terus-menerus. Hanya pratinjau keyboard yang perlu digambar ulang saat warna berubah. Menyembunyikan jendela ke baki sistem melepaskan buffer gambar.
- Mode Musik memakai WASAPI loopback. Ikuti layar memakai DXGI dengan cadangan GDI. Pemrosesan audio dan gambar dilakukan secara lokal selama mode terkait aktif. Mode ini memerlukan lebih banyak sumber daya daripada Tetap.
- Kontrol lampu menggunakan perintah sementara melalui `C:\Program Files (x86)\ControlCenter\InsydeDCHU.dll`. Jika muncul **RGB tidak tersedia**, periksa model laptop dan instalasi Control Center. Dukungan untuk model lain belum dikonfirmasi.
- Tombol `Fn + *` dikendalikan perangkat. Saat aplikasi mendeteksi perubahan kecerahan dari Control Center, aplikasi menyerahkan kembali kendali lampu. Pilih mode RGB untuk mengambil alih lagi.
- **Cek pembaruan saat mulai** memeriksa GitHub Releases. Anda dapat membaca catatan perubahan dan memilih **Perbarui** atau **Nanti**. Commit baru di GitHub tidak otomatis menjadi rilis.

## Kompilasi dan pengujian

Gunakan MinGW-w64 **x64** dengan header Windows 10 yang mendukung DPI per monitor. Perintah berikut dijalankan dari folder proyek di PowerShell. Sesuaikan lokasi GCC jika perlu.

```powershell
$env:PATH = 'C:\Program Files\CodeBlocks\MinGW\bin;' + $env:PATH
gcc.exe -dumpmachine  # x86_64-w64-mingw32

$flags = '-std=c11 -O2 -Wall -Wextra -Wpedantic -Werror'.Split(' ')
$libs = '-lgdiplus -ldxgi -ld3d11 -lwtsapi32 -lpowrprof -lshlwapi -lole32 -lcomctl32 -lcomdlg32 -lwinmm -ldwmapi -lshell32 -lgdi32 -luser32 -ladvapi32 -lwinhttp -lm'.Split(' ')

# Simulasi indikator. Tidak memerlukan perangkat Acer.
gcc.exe @flags test_alert.c rgb_engine.c -o test_alert.exe @libs
.\test_alert.exe

# Aplikasi portabel
windres.exe --preprocessor=gcc --preprocessor-arg=-E --preprocessor-arg=-xc-header --preprocessor-arg=-DRC_INVOKED rgb_key.rc -O coff -o rgb_key.res
gcc.exe @flags -mwindows -municode -s rgb_key.c rgb_engine.c display_power.c rgb_key.res -o rgb_key.exe @libs

# Installer opsional dengan Inno Setup 6
& "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" setup.iss
```

`test_alert.c` menyimulasikan pengisian, waktu yang tertunda, dan kondisi lampu. Untuk pemeriksaan fisik, gunakan **Baterai → Coba kedip**, lalu ulangi saat lampu mati karena jeda. `test_rgb.c` adalah uji perangkat keras terpisah yang benar-benar mengendalikan lampu.

## Lisensi

Dibuat oleh [lghtnglly](https://github.com/lghtnglly). Kode tersedia dengan [lisensi MIT](LICENSE).
