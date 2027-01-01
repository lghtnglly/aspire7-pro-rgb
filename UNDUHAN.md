# Statistik unduhan Aspire 7 Pro Hub

[![Jumlah unduhan semua rilis](https://img.shields.io/github/downloads/lghtnglly/aspire7-pro-rgb/total?label=unduhan)](https://github.com/lghtnglly/aspire7-pro-rgb/releases)

[Semua versi](https://img.shields.io/github/downloads/lghtnglly/aspire7-pro-rgb/total?label=unduhan) · [Rilis terbaru](https://img.shields.io/github/downloads/lghtnglly/aspire7-pro-rgb/latest/total?label=unduhan%20rilis%20terbaru) · [Data JSON](https://img.shields.io/github/downloads/lghtnglly/aspire7-pro-rgb/total.json?label=unduhan)

GitHub menghitung unduhan setiap berkas di bagian *Assets*. Total di atas mencakup installer dan aplikasi portabel, termasuk pembaruan otomatis, unduhan berulang, serta pengujian. Satu orang dapat menghasilkan beberapa unduhan. Angka ini tidak menunjukkan jumlah pengguna unik atau instalasi aktif.

[Shields.io](https://shields.io/badges/git-hub-downloads-all-assets-all-releases) menyimpan hasil sementara dan bisa membulatkan angka besar. Untuk angka terbaru yang dilaporkan GitHub, lihat data langsung di bawah. Tidak ada pelacak yang dipasang di aplikasi.

## Lihat angka dari GitHub tanpa membuat situs

[Buka data rilis GitHub](https://api.github.com/repos/lghtnglly/aspire7-pro-rgb/releases?per_page=100) dan cari `download_count` untuk tiap berkas. Untuk menghitung semua halaman sekaligus, salin perintah berikut ke PowerShell. Tidak perlu masuk ke akun GitHub.

```powershell
$halaman = 1
$hasil = do {
    $rilis = Invoke-RestMethod -Uri "https://api.github.com/repos/lghtnglly/aspire7-pro-rgb/releases?per_page=100&page=$halaman" -ErrorAction Stop
    foreach ($versi in $rilis) {
        foreach ($berkas in $versi.assets) {
            [pscustomobject]@{
                Versi = $versi.tag_name
                Berkas = $berkas.name
                Unduhan = $berkas.download_count
            }
        }
    }
    $halaman++
} while ($rilis.Count -eq 100)
$hasil | Format-Table -AutoSize
"Total unduhan berkas: $(($hasil | Measure-Object -Property Unduhan -Sum).Sum)"
```

Perintah ini mengambil data ketika Anda menjalankannya. Jika Anda memakai GitHub CLI, ada versi singkat yang menghitung total semua halaman rilis publik.

```powershell
(gh api --paginate 'repos/lghtnglly/aspire7-pro-rgb/releases?per_page=100' --jq '.[] | select(.draft == false) | .assets[].download_count' | Measure-Object -Sum).Sum
```

GitHub menerapkan [batas permintaan REST API](https://docs.github.com/en/rest/using-the-rest-api/rate-limits-for-the-rest-api). Hindari memanggil API setiap detik. Nilai unduhan berasal dari [data aset rilis GitHub](https://docs.github.com/en/rest/releases/assets).

## Pasang di situs

Tempel kode ini untuk menampilkan angka yang diperbarui berkala. Pengunjung yang mengekliknya akan membuka [tautan unduhan lama](https://github.com/lghtnglly/aspire7-pro-rgb/releases/latest).

```html
<a href="https://github.com/lghtnglly/aspire7-pro-rgb/releases/latest">
  <img src="https://img.shields.io/github/downloads/lghtnglly/aspire7-pro-rgb/total?label=unduhan"
       alt="Jumlah unduhan Aspire 7 Pro Hub di GitHub">
</a>
```

Untuk menyesuaikan tampilan sendiri, gunakan [data JSON Shields.io](https://img.shields.io/github/downloads/lghtnglly/aspire7-pro-rgb/total.json?label=unduhan) dan ambil nilai `message` sebagai teks. Untuk angka persis, jumlahkan `download_count` di server dan simpan sementara hasilnya. Jangan menaruh token GitHub di kode browser.
