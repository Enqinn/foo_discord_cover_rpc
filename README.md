# foo_discord_cover_rpc

A native C++20 foobar2000 (v2.x x64 & x86) component that displays **album covers in Discord Rich Presence**.

## Features

- **Hybrid Album Cover Pipeline:**
  1. **Local / Embedded Cover Upload (Priority):** Reads embedded artwork via `album_art_manager_v2` (front cover, disc, back cover, artist) or falls back to scanning the track's folder (`cover.jpg`, `folder.jpg`, `front.png`, or any local image file). Uploads automatically with multi-host fallback (`uguu.se`, `ImgBB`, `Litterbox`, `Catbox`, `tmpfiles.org`).
  2. **Online Metadata Fallback:** If no local artwork is found (or local upload is disabled), searches the **iTunes Search API** (`600x600`) and **MusicBrainz + Cover Art Archive**.
  3. **Persistent Host-Scoped Cache:** Saves resolved/uploaded cover URLs with TTL in `<foobar2000-profile>\foo_discord_cover_rpc_cache.tsv` so repeated tracks never re-upload or re-query.
- **Native Discord IPC & Listening Activity:**
  - Zero external runtime dependencies — uses native Windows named pipes (`\\.\pipe\discord-ipc-0..9`) and WinHTTP.
  - Displays a `Listening` (`type: 2`) activity with live progress bar timestamps.
  - Handles track changes, pause/resume, seeking, and internet radio dynamic metadata updates.
  - Runs all networking and IPC on a background worker thread so foobar2000's UI never blocks.
  - Logs cover resolution and upload diagnostics to **View → Console** (`[Discord Cover RPC]`).

## Installation & Setup

1. Download `foo_discord_cover_rpc.fb2k-component` from the latest **Actions → Build foobar2000 Component → Artifacts** run (or build from source below).
2. In foobar2000, go to **File → Preferences → Components → Install...**, select `foo_discord_cover_rpc.fb2k-component`, and click **Apply** to restart.
3. Create an application in the [Discord Developer Portal](https://discord.com/developers/applications) (e.g., named `foobar2000`) and copy its **Application ID**.
   - *(Optional)* Upload a fallback icon asset named `foobar2000` under **Rich Presence → Art Assets**.
4. In foobar2000, open **Preferences → Advanced → Tools → Discord Cover RPC**:
   - Paste your **Discord Application ID**.
   - Choose your **Primary upload host** (`uguu`, `imgbb`, `litterbox`, `catbox`, or `tmpfiles`).
   - *(Recommended for best Discord CDN reliability)* Get a free API key from [api.imgbb.com](https://api.imgbb.com/), paste it into **ImgBB API Key**, and set **Primary upload host** to `imgbb`.
   - Customize titleformat patterns (`%title%`, `%artist%`, `%album%`) as desired and click **Apply**.

## Building from Source

### 1. Automated Build via GitHub Actions

Every push to `main` runs `.github/workflows/build.yml`, which:
- Compiles and runs the SDK-free C++20 core unit tests,
- Downloads and builds the latest official foobar2000 SDK,
- Compiles both **x64** and **x86** Release DLLs and packages them into a universal `foo_discord_cover_rpc.fb2k-component` artifact.

### 2. Local Windows Build (Visual Studio 2022+)

1. Download and extract the official [foobar2000 SDK](https://www.foobar2000.org/SDK) (e.g., `C:\fb2k_sdk`).
2. In a Visual Studio Developer PowerShell, build the SDK static libraries (example for `x64`):
   ```powershell
   $sdk = "C:\fb2k_sdk"
   msbuild "$sdk\pfc\pfc.vcxproj" /p:Configuration=Release /p:Platform=x64 /p:OutDir="$sdk\build\x64\Release\" /m
   msbuild "$sdk\foobar2000\SDK\foobar2000_SDK.vcxproj" /p:Configuration=Release /p:Platform=x64 /p:OutDir="$sdk\build\x64\Release\" /m
   msbuild "$sdk\foobar2000\foobar2000_component_client\foobar2000_component_client.vcxproj" /p:Configuration=Release /p:Platform=x64 /p:OutDir="$sdk\build\x64\Release\" /m
   ```
3. Configure, build, and package the component:
   ```powershell
   cmake -B build-x64 -A x64 -DFB2K_SDK_DIR="C:\fb2k_sdk"
   cmake --build build-x64 --config Release
   .\scripts\package_component.ps1 -X64Dll "build-x64\Release\foo_discord_cover_rpc.dll"
   ```

### 3. Running Core Unit Tests (Linux / macOS / Windows, No SDK Required)

```bash
cmake -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

## License

This project is licensed under the [Apache License 2.0](LICENSE).

