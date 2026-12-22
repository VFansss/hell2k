# Media

Original visual material for **hell2k** (`README.md` header banner, master logo, and GitHub social preview). Every asset in this directory is 100% original clean-room vector artwork inspired by the *Work Time Fun* paycheck motif and LED dot-matrix display — never ripped or extracted game assets.

| File | Purpose |
| :--- | :--- |
| [`banner.svg`](banner.svg) | `1280×500` `README.md` header banner styled as a teal-framed paycheck with an original `H2` security watermark and a recessed green LED dot-matrix strip displaying `hell2k`. Uses system UI/monospace fonts (`Segoe UI`, `Georgia`, `Consolas`, `Courier New`). |
| [`logo.svg`](logo.svg) | `256×256` master logo: three 5×6 square-dot LED matrix modules spelling lowercase `h2k` (`#00FF00` lit / `#064400` unlit on `#001800` panel) framed symmetrically by metallic silver-grey rails. |
| [`social-preview.svg`](social-preview.svg) → [`social-preview.png`](social-preview.png) | GitHub social preview (`1280×640`, exact 2:1 ratio; upload `social-preview.png` in **Settings → Social preview**). Same paycheck and LED dot-matrix design composed for GitHub's social card dimensions. |
| [`screenshots/`](screenshots) | Native `480×272` lossless PNG captures (`screenshot-1.png` … `screenshot-6.png`) of `hell2k` running with a user-supplied copy of *WTF: Work Time Fun* (`ULUS-10172` v1.01): Title screen, Main menu (HOME), Pendemonium, Lumberjack, Baseball Superstar, and Chick Sorting. |

## Generated Platform Icons

Derived from [`logo.svg`](logo.svg) (committed so builds work without extra image tools):

| Platform | Files |
| :--- | :--- |
| **Windows** | `packaging/windows/hell2k.ico` (embedded in `hell2k.exe` via `packaging/windows/hell2k.rc`) |
| **Web** | `web/favicon.ico`, `web/favicon.svg`, `web/apple-touch-icon.png`, `web/icon-192.png`, `web/icon-512.png` |
| **Android** | `android/app/src/main/res/mipmap-*/ic_launcher.png` (`mdpi` through `xxxhdpi`) |

## Regenerating `social-preview.png`

After editing `social-preview.svg`, re-render `social-preview.png` at an exact **`1280×640`** viewport with `1:1` device scale using a headless Chromium-based browser (Microsoft Edge or Chromium):

```powershell
# Windows (PowerShell + Microsoft Edge)
$edge = "C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"
Start-Process -FilePath $edge -ArgumentList `
  "--headless=new","--disable-gpu","--no-first-run",`
  "--force-device-scale-factor=1","--hide-scrollbars",`
  "--window-size=1280,640",`
  "--screenshot=social-preview.png","social-preview.svg" -Wait
```

```sh
# Linux / macOS (Chromium)
chromium --headless=new --force-device-scale-factor=1 --hide-scrollbars --window-size=1280,640 --screenshot=social-preview.png social-preview.svg
```
