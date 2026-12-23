# Upstream IDM Installer Provenance

The repository and GitHub release include the **unmodified official Internet Download Manager installer** for the exact build our patch targets.

| Field | Value |
|---|---|
| File | `dist/idman643build21.exe` |
| Size | 12,565,904 bytes |
| SHA-256 | `8be8f81888e387ab4a801e9012339e1e254295fd6377197ce56afa1ef374131c` |
| Official download page | https://www.internetdownloadmanager.com/download.html |
| Resolved official URL | https://download.internetdownloadmanager.com/idman643build21.exe |
| Retrieved | 2026-12-23 (Asia/Shanghai) |
| HTTP metadata | `200 OK`, `Content-Length: 12565904`, `Last-Modified: Sun, 20 Dec 2026 11:50:44 GMT` |
| File description | Internet Download Manager installer |
| Company / signer | Tonec Inc. / Tonec Inc. |
| File version | 6.43.21.1 |
| Original filename | installer.exe |
| Authenticode | `Valid` (DigiCert Trusted G4 Code Signing RSA4096 SHA384 2021 CA1; cert valid 2025-10-23 to 2028-11-10) |
| PE checksum | valid |

## What this package is

This is Tonec's official 30-day trial installer for IDM 6.43 Build 21, the same `6.43.21.x` build line as the installed `IDMan.exe` version 6.43.21.8 that the patch was developed and verified against. It is **not modified, cracked, or repacked**. Running it installs the vendor's trial build. The patch workflow (`dist\idm_patcher.exe start`, or `dist\idm_patcher.exe install` as Administrator) then creates the patched runtime for that installed copy. The native C++ tool needs no Python.

## Why it is attached

It makes the release self-contained: a user with a lawfully obtained IDM copy can reinstall the exact matched build if needed before applying the patch. It was fetched directly from the vendor's official HTTPS download URL above after confirming the link on the official download page. The authenticode signature was verified locally after download (`Get-AuthenticodeSignature` → `Valid`).

## Licensing

The installer is unmodified proprietary software by Tonec FZE / Tonec Inc. It is **not** covered by this project's MIT License. It is redistributed here as the unmodified upstream package for interoperability/research with the patched runtime; all rights in the installer remain with its owner. Download/use only if you are entitled to do so; remove it if not.
