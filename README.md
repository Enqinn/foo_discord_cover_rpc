# foo_discord_cover_rpc

foobar2000 (v2.x x64 & x86) için **albüm kapaklarını Discord Rich Presence'ta gösteren** native C++20 eklentisi.

## Özellikler

- **Hibrit Albüm Kapağı Hattı:**
  1. Önce foobar2000'daki gömülü veya klasör içi ön kapağı (`album_art_manager_v2`) okur ve **Litterbox** (varsayılan, otomatik silinen 1h/12h/24h/72h) veya **Catbox** üzerine yükler.
  2. Gömülü kapak yoksa (veya yükleme kapalıysa) **iTunes Search API** (`600x600`) ve ardından **MusicBrainz + Cover Art Archive** üzerinden çevrimiçi arama yapar.
  3. Bulunan/yüklenen URL'leri foobar2000 profil klasöründe (`foo_discord_cover_rpc_cache.tsv`) kalıcı olarak önbellekler; aynı albüm tekrar çaldığında yeniden yükleme/arama yapmaz.
- **Native Discord IPC & "Dinliyor" (Listening) Durumu:**
  - Harici kütüphane gerektirmez; doğrudan Windows named pipe (`\\.\pipe\discord-ipc-0..9`) ve WinHTTP kullanır.
  - Discord'da ilerleme çubuklu `Listening` (`type: 2`) aktivitesi gösterir.
  - Şarkı atlama, duraklatma, ileri/geri sarma (seek) ve internet radyosu metadata güncellemelerini destekler.
  - Tüm ağ ve kapak işlemleri arka plan thread'inde çalışır; foobar2000 arayüzünü asla dondurmaz.

## Kurulum ve Ayarlar

1. Derlenmiş `foo_discord_cover_rpc.fb2k-component` dosyasını foobar2000'da **Preferences → Components → Install...** ile yükleyin ve foobar2000'ı yeniden başlatın.
2. [Discord Developer Portal](https://discord.com/developers/applications) üzerinden yeni bir uygulama oluşturun (ör. adını `foobar2000` yapabilirsiniz) ve **Application ID** değerini kopyalayın.
   - *(İsteğe bağlı)* Rich Presence → Art Assets bölümüne `foobar2000` adında bir yedek ikon yükleyebilirsiniz.
3. foobar2000 içinde **Preferences → Advanced → Tools → Discord Cover RPC** bölümünü açın:
   - **Discord Application ID** alanına kopyaladığınız ID'yi yapıştırın.
   - Diğer ayarları (Litterbox/Catbox seçimi, saklama süresi, titleformat biçimleri vb.) isteğinize göre düzenleyin.

## Derleme

### 1. En Kolay Yol: GitHub Actions (Otomatik `.fb2k-component`)

Bu projeyi GitHub'a yüklediğinizde `.github/workflows/build.yml` iş akışı:
- C++ birim testlerini çalıştırır,
- Güncel foobar2000 SDK'sını otomatik indirip derler,
- Hem **x64** hem **x86** DLL'lerini oluşturup tek bir `foo_discord_cover_rpc.fb2k-component` dosyası olarak **Artifacts** sekmesine yükler.

### 2. Windows'ta Visual Studio 2022 ile Yerel Derleme

1. [foobar2000.org/SDK](https://www.foobar2000.org/SDK) adresinden güncel SDK'yı indirip çıkarın (ör. `C:\fb2k_sdk`).
2. Developer PowerShell for VS 2022 içinde SDK kütüphanelerini derleyin (x64 için):
   ```powershell
   $sdk = "C:\fb2k_sdk"
   msbuild "$sdk\pfc\pfc.vcxproj" /p:Configuration=Release /p:Platform=x64 /p:OutDir="$sdk\build\x64\Release\" /m
   msbuild "$sdk\foobar2000\SDK\foobar2000_SDK.vcxproj" /p:Configuration=Release /p:Platform=x64 /p:OutDir="$sdk\build\x64\Release\" /m
   msbuild "$sdk\foobar2000\foobar2000_component_client\foobar2000_component_client.vcxproj" /p:Configuration=Release /p:Platform=x64 /p:OutDir="$sdk\build\x64\Release\" /m
   ```
3. Eklentiyi derleyin ve paketleyin:
   ```powershell
   cmake -B build-x64 -G "Visual Studio 17 2022" -A x64 -DFB2K_SDK_DIR="C:\fb2k_sdk"
   cmake --build build-x64 --config Release
   .\scripts\package_component.ps1 -X64Dll "build-x64\Release\foo_discord_cover_rpc.dll"
   ```

### 3. SDK Gerektirmeyen Birim Testlerini Çalıştırma (Linux / macOS / Windows)

```bash
cmake -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```
