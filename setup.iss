#define MyAppName "Aspire 7 Pro Hub"
#define MyAppVersion "2.1.3"
#define MyAppPublisher "lghtnglly"
#define MyAppURL "https://github.com/lghtnglly/aspire7-pro-rgb"
#define MyAppExeName "rgb_key.exe"

[Setup]
AppId={{8F54A3E2-4B79-4E31-9C2F-7A1E08D5B204}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}/issues
AppUpdatesURL={#MyAppURL}/releases
DefaultDirName={localappdata}\Programs\Aspire 7 Pro RGB
DisableDirPage=no
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
LicenseFile=LICENSE
OutputDir=.
OutputBaseFilename=Aspire7ProHub_Setup_v{#MyAppVersion}
SetupIconFile=assets\app.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName}
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
AppMutex=Local\AcerAspire7Pro_RGBKey_Mutex
CloseApplications=yes
RestartApplications=no
WizardStyle=modern
Compression=lzma2
SolidCompression=yes
VersionInfoVersion={#MyAppVersion}.0
VersionInfoCompany={#MyAppPublisher}
VersionInfoDescription={#MyAppName} Setup
VersionInfoProductName={#MyAppName}
VersionInfoProductVersion={#MyAppVersion}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "indonesian"; MessagesFile: "compiler:Default.isl"

[Messages]
indonesian.SetupWindowTitle=Instalasi %1
indonesian.WelcomeLabel1=Selamat datang di Instalasi [name]
indonesian.WelcomeLabel2=Panduan ini akan memasang [name/ver] di komputer Anda.%n%nDisarankan menutup aplikasi lain sebelum melanjutkan.
indonesian.LicenseLabel=Harap baca informasi penting berikut sebelum melanjutkan.
indonesian.LicenseLabel3=Harap baca Perjanjian Lisensi berikut. Anda harus menyetujui ketentuan ini sebelum melanjutkan instalasi.
indonesian.LicenseAccepted=Saya menyetujui perjanjian lisensi ini
indonesian.LicenseNotAccepted=Saya tidak menyetujui perjanjian lisensi ini
indonesian.WizardSelectDir=Pilih Lokasi Pemasangan
indonesian.SelectDirDesc=Di mana [name] akan dipasang?
indonesian.WizardSelectTasks=Pilih Tugas Tambahan
indonesian.SelectTasksDesc=Tugas tambahan apa yang ingin dilakukan?
indonesian.WizardReady=Siap Memasang
indonesian.ReadyLabel1=Pemasangan [name] siap dijalankan di komputer Anda.
indonesian.WizardInstalling=Memasang...
indonesian.InstallingLabel=Harap tunggu sementara [name] dipasang di komputer Anda.
indonesian.FinishedHeadingLabel=Instalasi [name] Selesai
indonesian.FinishedLabelNoIcons=Pemasangan [name] telah selesai di komputer Anda.
indonesian.FinishedLabel=Pemasangan [name] telah selesai di komputer Anda. Aplikasi dapat dijalankan melalui pintasan yang tersedia.
indonesian.ButtonBack=< &Kembali
indonesian.ButtonNext=&Lanjut >
indonesian.ButtonInstall=&Pasang
indonesian.ButtonFinish=&Selesai
indonesian.ButtonCancel=Batal

[CustomMessages]
english.TaskDesktop=Create a &desktop shortcut
indonesian.TaskDesktop=Buat pintasan di &desktop
english.TaskStartup=Start with &Windows (recommended so shortcuts work immediately)
indonesian.TaskStartup=Jalankan bersama &Windows (disarankan agar pintasan langsung aktif)
english.GroupShortcuts=Shortcuts:
indonesian.GroupShortcuts=Pintasan:
english.GroupStartup=Startup:
indonesian.GroupStartup=Mulai otomatis:
english.LaunchApp=Launch %1
indonesian.LaunchApp=Jalankan %1

[Tasks]
Name: "desktopicon"; Description: "{cm:TaskDesktop}"; GroupDescription: "{cm:GroupShortcuts}"
Name: "startupicon"; Description: "{cm:TaskStartup}"; GroupDescription: "{cm:GroupStartup}"

[InstallDelete]
Type: files; Name: "{app}\uninstall.exe"

[Files]
Source: "rgb_key.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "Aspire7ProRGB"; ValueData: """{app}\{#MyAppExeName}"" --tray"; Flags: uninsdeletevalue; Tasks: startupicon
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run"; ValueType: binary; ValueName: "Aspire7ProRGB"; ValueData: 02 00 00 00 00 00 00 00 00 00 00 00; Tasks: startupicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchApp,{#MyAppName}}"; Flags: nowait postinstall skipifsilent
