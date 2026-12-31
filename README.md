# KastCity — GTA VI Türkçe Trainer

**KastCity**, **GTA VI (1.0.2.1 / Xbox Series build)** ve **ViceHook** ile uyumlu, modüler C++17 (MSVC x64) mimarisiyle geliştirilmiş Türkçe oyun içi trainer ve araç paketidir.

**Desteklenen PC Portları:** **VODKA / Vodka Continued**, **Tequila**, **Darner**, **Suspect (Classic & Native)**, **Larp / LMB**, **MiniXS**, **SHADDER**.

## Öne Çıkan Özellikler

- **Türkçe Modern Arayüz & İkili Panel HUD:** Özelleştirilebilir temalar, kategori ikonları, favoriler, anlık arama (`Search All`) ve uyumlu arayüz ses paketi (`kc::sfx`).
- **2D WebView2 Telefon & CarPlay:** Kalıcı profil (`KastCity\WebView2Profile`) destekli oyun içi tarayıcı/telefon, odak (focus) koruması ve DLSS Frame Generation (2x/3x) uyumlu pencere yönetimi.
- **6 Slotlu Hızlı Aksiyon Çarkı (`K`):** Özelleştirilebilir 12 farklı hızlı aksiyon (Tamir & Yıka, Full Recovery, Aranmayı Sil, Vale Çağır, Boost/Düzelt, Ölümsüzlük, Serbest Uçuş, Serbest Kamera, Waypoint TP, Trafiği Temizle, Yakıt Doldur, Uzak Sahipsiz Temizle).
- **Tamamen Elle Açılan (Opt-In) "Sweet Spot" Performans Menüsü:**
  - İlk açılışta tüm performans özellikleri varsayılan olarak **KAPALI / Oyun Varsayılanı** durumundadır; kullanıcı elle açmadıkça arka planda hiçbir müdahale yapılmaz.
  - **EcoQoS Kapat + Yüksek I/O Önceliği:** Intel hibrit (P/E-core), AMD Ryzen X3D, Reflex ve DLSS-G ile çakışmadan `ProcessPowerThrottling` kısmasını kapatır; kapatıldığında veya DLL ayrılırken temiz şekilde eski haline döner.
  - **Canlı DXGI VRAM Koruma Profilleri:** Sabit MB yerine kartın gerçek DXGI yerel bütçe yüzdesine göre çalışan 3 profil (`Kapalı`, `Akıllı %84/%78`, `Düşük VRAM 6 GB %74/%68`) ve histerezis koruması.
  - **Trafik & Yaya Yoğunluğu:** `%25` – `%100 (Oyun Varsayılanı)` aralığında ayrı kontroller (`%100` iken sıfır native çağrısı).
  - **Ultra Güvenli Kademeli Uzak Temizlik:** Yalnızca `100m+` uzaklıktaki, görüş açısı dışındaki boş ortam araç/yayalarını kare başına en fazla 2 varlıkla ve 18 sn soğuma süresiyle temizler; oyuncunun aracına, son aracına, spawn edilenlere, görev varlıklarına ve dolu araçlara dokunmaz.
  - **Sağ Üst FPS / VRAM Sayacı & Hazır Ön Ayarlar:** Clean Mode açıkken otomatik gizlenen pasif sayaç, tek tık Hafif Mod ve Tam Sıfırlama butonları.
- **Geniş Trainer Modülleri:** Oyuncu, Silahlar, Araç Spawner & Modifikasyon (TTPF oyun içi araç görselleri), Işınlanma & Yer İmleri, Dünya/Hava Durumu, NPC Yönetmeni, Görseller/ESP, Spooner ve Sandbox.

## Kısayollar

| Kısayol | İşlev |
| :--- | :--- |
| **`F4`** / **`RB + Sol`** | KastCity Menüsünü Aç / Kapat *(Darner: `F6` — Ayarlar > Kısayollar'dan değiştirilebilir)* |
| **`HOME`** | 2D Telefon / CarPlay (WebView2) Aç / Kapat |
| **`F2`** *(VODKA/SHADDER)* · **`End`** *(Genel/Darner)* · **`F1`** *(Larp/Suspect Classic)* | Ghost Observer (Serbest Kamera) |
| **`F3`** *(VODKA/Larp/SHADDER)* · **`F8`** *(Genel)* · **`F2`** *(MiniXS/Suspect Classic)* | Temiz Kayıt Modu (Clean Mode) |
| **`F11`** *(SHADDER: `HOME`)* | Serbest Uçuş (Noclip) |
| **`F1`** *(VODKA/SHADDER)* · **`F6`** *(Genel)* · **`HOME`** *(Larp/Suspect Classic)* | Spooner Modu |
| **`K`** *(Basılı Tut)* | 6 Slotlu Hızlı Aksiyon Çarkı |
| **`/`** | Tüm Menüde ve Katalogda Hızlı Arama |
| **`=`** *(Menü açıkken)* | Seçili Satırı Favorilere Ekle / Çıkar |

> **Not:** Tuşlar kullanılan PC portuna göre çakışmasız olacak şekilde otomatik atanır; tamamı **Ayarlar > Kısayollar** bölümünden değiştirilebilir. First Person Mode (`F12`) bu sürümde bilerek kaldırılmıştır.

## Kurulum (Son Kullanıcı)

1. [GitHub Releases](https://github.com/Raiyzen-code/KastCity/releases) sayfasından en güncel **`KastCity-v1.1.0-Release.zip`** paketini indirin ve bir klasöre çıkartın.
2. **Microsoft Edge WebView2 Runtime**'ın bilgisayarınızda kurulu olduğundan emin olun (Windows 11'de yerleşik gelir; 2D Telefon ve CarPlay için gereklidir).
3. Paket içindeki **`install.bat`** dosyasını çalıştırıp oyun / launcher `mods` klasörünü seçin — veya `KastCity.asi` ile `KastCity\` klasörünü doğrudan `mods\` dizinine kopyalayın.
4. `ViceHook.dll` kurulu değilse ViceHook kurulumunuzun `mods\` dizininde bulunduğundan emin olun.

### Porta Özel Kurulum Notları
- **Vodka Continued (v1.1.4+):** Native renderer modları devre dışı bırakır; KastCity'nin yüklenmesi için launcher'dan **Normal renderer** seçilmelidir.
- **Suspect (Classic & Native):** Her iki motor için ortak mod klasörü `%LOCALAPPDATA%\Suspect\mods` yoludur (veya dosyaları doğrudan Suspect launcher penceresine sürükleyip bırakabilirsiniz).
- **Tequila:** Kurulumu `tequila.exe` yanındaki `mods\` klasörüne yapın (`native\` alt klasörüne değil).

## Kaynaktan Derleme

### Gereksinimler
- **Windows 10 / 11 (x64)**
- **Visual Studio 2022** veya **Visual Studio 2022 Build Tools** (*"Desktop development with C++"* — MSVC x64 C++17 araç takımı ve Windows SDK)

### Derleme Adımları
```bat
git clone https://github.com/Raiyzen-code/KastCity.git
cd KastCity
build.bat
```
- `build.bat` otomatik olarak Visual Studio x64 ortamını yükler, `ViceHook.lib` oluşturur ve `KastCity.asi` dosyasını (`x64 Release`, `/std:c++17`) derler.
- GitHub Releases için temiz dağıtım arşivi (`KastCity-v1.1.0-Release.zip`) oluşturmak için **`release.bat`** betiğini çalıştırabilirsiniz.

## Lisans ve Atıflar (Credits)

Bu proje **MIT Lisansı** altında açık kaynak olarak sunulmaktadır. Tüm üçüncü parti lisans ve telif metinleri için [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) dosyasına bakabilirsiniz.

- **Kerosene** ([github.com/ACDevkit/Kerosene](https://github.com/ACDevkit/Kerosene) | [kerosene.gg](https://kerosene.gg)) — *Copyright (c) 2026 ACDevkit and the Kerosene contributors (MIT License)*. KastCity, bu açık kaynak taban üzerine geliştirilmiş Türkçe bir çatal/türevdir.
- **ViceHook SDK** ([github.com/0x000NULL/vicehook](https://github.com/0x000NULL/vicehook)) — *MIT License* (`sdk/vicehook/LICENSE`, `sdk/vicehook/NOTICE.md`). GTA VI 1.0.2.1 eklenti ve native kanca altyapısı.
- **bcpack-rs** ([github.com/Ahmet-Dedeler/bcpack-rs](https://github.com/Ahmet-Dedeler/bcpack-rs)) — *MIT OR Apache-2.0*. `src/kc_ttpf.cpp` içindeki BCPack BC7, Gfx10 ve BC1/BC7 C++ portu.
- **Microsoft silicon-rans** — *MIT License, Copyright (c) Microsoft Corporation*. `mdu_minirans.v` rANS model tabloları ve çözücü referansı.
- **paryzius (`ttpf-viewer`) ve SixNG format notları** — Gfx10 detiling, mip-tail yerleşimi ve RDS5/ETPF doku formatı referansları.
- **Microsoft Edge WebView2** — Oyun içi 2D Telefon ve CarPlay tarayıcı arayüzü.

> **Yasal Uyarı:** KastCity, Rockstar Games veya Take-Two Interactive ile bağlantılı değildir; hiçbir oyun dosyası veya telifli varlık içermez.
