
<p align="center">
  <img src="assets/icon.png" width="128" height="128" alt="ReplayByte icon">
</p>

<h1 align="center">ReplayByte</h1>

<p align="center">
  Lightweight gameplay recording and instant replay, without GPU vendor lock-in.
</p>

<p align="center">
  <a href="https://github.com/byte-foss/ReplayByte/releases">
    <img src="https://img.shields.io/github/v/release/byte-foss/ReplayByte?style=flat-square&label=stable&color=22C55E" alt="Stable Release">
  </a>
  <a href="https://github.com/byte-foss/ReplayByte/releases">
    <img src="https://img.shields.io/github/v/release/byte-foss/ReplayByte?include_prereleases&style=flat-square&label=latest&color=DC2626" alt="Latest Release">
  </a>
  <a href="https://github.com/byte-foss/ReplayByte/blob/main/LICENSE">
    <img src="https://img.shields.io/badge/License-GPL--3.0-blue?style=flat-square" alt="GPL-3.0 License">
  </a>
  <img src="https://img.shields.io/badge/Windows-10%20%7C%2011-0078D4?style=flat-square&logo=windows" alt="Windows">
  <img src="https://img.shields.io/badge/C%2B%2B-20-00599C?style=flat-square&logo=cplusplus" alt="C++20">
  <img src="https://img.shields.io/badge/FFmpeg-Encoding-007808?style=flat-square&logo=ffmpeg" alt="FFmpeg">
  <a href="https://github.com/byte-foss/ReplayByte/releases">
    <img src="https://img.shields.io/github/downloads/byte-foss/ReplayByte/total?style=flat-square" alt="Downloads">
  </a>
  <a href="https://github.com/byte-foss/ReplayByte/stargazers">
    <img src="https://img.shields.io/github/stars/byte-foss/ReplayByte?style=flat-square" alt="GitHub Stars">
  </a>
</p>

<p align="center">
  <a href="#overview">Overview</a> ·
  <a href="#features">Features</a> ·
  <a href="#hardware-compatibility">Compatibility</a> ·
  <a href="#installation">Download</a> ·
  <a href="#build-from-source">Build</a> ·
  <a href="#contributing">Contributing</a>
</p>

---

## Overview

ReplayByte is a free and open-source Windows application for gameplay recording, desktop capture, and instant replay.

Built with C++20, DirectX, and FFmpeg, it combines hardware-accelerated video encoding, automatic game detection, background capture, and integrated media management in a single application.

ReplayByte is designed to deliver a consistent recording experience across different graphics hardware while minimizing unnecessary resource consumption.

## Why ReplayByte?

Recording a memorable moment should not depend on which graphics card you own.

NVIDIA ShadowPlay provides convenient gameplay recording and instant replay but requires compatible NVIDIA hardware. Users with Intel or AMD graphics must rely on alternative recording solutions, which may introduce their own limitations, reliability issues, or configuration complexity.

Common challenges with existing recording utilities include:

- GPU vendor-specific hardware restrictions.
- Inconsistent instant replay and recording behavior.
- Unexpected recording failures and interruptions.
- Unnecessary resource consumption during gameplay.
- Complicated recording and audio configurations.
- Dependence on proprietary software ecosystems.

ReplayByte was created to address these challenges through a lightweight, native, and vendor-independent recording architecture.

Instead of maintaining separate video encoders for recording and instant replay, ReplayByte uses a shared encoding pipeline designed to reduce redundant processing and recording overhead.

## Features

### Recording & Capture

| Feature | Description |
| :--- | :--- |
| Instant Replay | Save recent gameplay or desktop activity on demand. |
| Gameplay Recording | Record gameplay directly to local storage. |
| Desktop Recording | Capture desktop activity outside games. |
| Single-Encoder Architecture | Handle recording and instant replay through a shared video encoding pipeline. |
| Automatic Game Detection | Automatically detect running games. |
| Auto Replay | Automatically manage instant replay functionality. |
| Screenshots | Capture individual screen images. |
| Custom Bitrate | Configure video bitrate according to quality and performance requirements. |

### Audio

| Feature | Description |
| :--- | :--- |
| System Audio | Capture desktop and gameplay audio through WASAPI. |
| Microphone Audio | Record microphone input alongside video. |
| Independent Audio Controls | Manage microphone and system audio separately. |
| Multi-track Audio | Preserve separate audio tracks for post-processing. |
| Real-time Audio Meters | Monitor microphone and system audio levels during capture. |

### Gallery & Media

| Feature | Description |
| :--- | :--- |
| Built-in Gallery | Browse recordings, replay clips, and screenshots. |
| Integrated Video Player | Preview recordings directly within the application. |
| Frame Extraction | Extract individual frames from recorded videos. |

### Desktop Experience

| Feature | Description |
| :--- | :--- |
| Global Hotkeys | Access recording and capture actions without switching windows. |
| Animated Overlays | Display visual feedback for recording and capture actions. |
| Recording Indicator | Monitor active recording status. |
| System Tray Controls | Manage recording functionality from the Windows system tray. |
| Background Startup | Launch ReplayByte in the background. |

## Hardware Compatibility

ReplayByte implements hardware-accelerated video encoding across multiple GPU vendors.

| GPU Vendor | Encoding Technology | Status |
| :--- | :--- | :--- |
| Intel | Quick Sync Video (QSV) | Tested on Intel UHD Graphics |
| NVIDIA | NVENC | Implemented — hardware testing pending |
| AMD | Advanced Media Framework (AMF) | Implemented — hardware testing pending |

> [!NOTE]
> Hardware encoding availability depends on the GPU model, installed drivers, and supported encoding capabilities. NVIDIA and AMD implementations are present in the codebase but have not yet been validated on physical hardware.

### Supported Operating Systems

- Windows 10 (64-bit)
- Windows 11 (64-bit)

## Architecture

ReplayByte uses native Windows technologies for screen capture, audio capture, and video encoding, with a WebView2-based application interface.

The following diagram illustrates the high-level recording architecture.

```mermaid
flowchart TD
    A[Gameplay / Desktop] --> B[DirectX / DXGI Capture]
    B --> E[FFmpeg Encoding Pipeline]

    C[System Audio] --> D[WASAPI Audio Capture]
    M[Microphone] --> D
    D --> E

    E --> F[Shared Video Encoder]

    F --> G[Direct Recording]
    F --> H[Instant Replay Buffer]

    H --> I[Saved Replay Clip]

    G --> J[Built-in Gallery]
    I --> J

    J --> K[Video Player]
    J --> L[Frame Extraction]
```

The single-encoder architecture is designed to support simultaneous recording and instant replay without maintaining two independent video encoders.

## Tech Stack

| Component | Technology |
| :--- | :--- |
| Core Language | C++20 |
| Native Windows Integration | Win32 API |
| Screen Capture | DirectX / DXGI |
| Video Processing | FFmpeg |
| Audio Capture | WASAPI |
| NVIDIA Hardware Encoding | NVENC |
| Intel Hardware Encoding | Quick Sync Video |
| AMD Hardware Encoding | AMF |
| Desktop Interface | Microsoft WebView2 |
| Frontend | HTML, CSS, JavaScript |
| Build System | CMake |
| Build Tool | Ninja |
| Build Automation | Python |

## Installation

Download ReplayByte from the official [GitHub Releases](https://github.com/byte-foss/ReplayByte/releases) page.

<p align="center">
  <a href="https://github.com/byte-foss/ReplayByte/releases">
    <img src="https://img.shields.io/badge/Download-ReplayByte-DC2626?style=for-the-badge&logo=github&logoColor=white" alt="Download ReplayByte">
  </a>
</p>

Use the latest stable release when available. If no stable release has been published, download the latest pre-release.

### Distribution Options

| Package | Description |
| :--- | :--- |
| Windows Installer (.exe) | Standard installation for Windows. |
| Portable Archive (.zip) | Extract and run without a traditional installation. |

### System Requirements

- Windows 10 or Windows 11 (64-bit).
- Compatible graphics hardware.
- Up-to-date graphics drivers.
- Microsoft Edge WebView2 Runtime.
- Sufficient storage space for recordings and replay clips.

## Build from Source

### Prerequisites

Ensure the following tools are available in your development environment:

- [Git](https://git-scm.com/)
- [Python 3](https://www.python.org/)
- A C++20-compatible Windows compiler
- Windows SDK
- [CMake](https://cmake.org/)
- [Ninja](https://ninja-build.org/)

### Clone the Repository

```powershell
git clone https://github.com/byte-foss/ReplayByte.git
cd ReplayByte
```

### Build

Run the provided Python build script:

```powershell
python build.py
```

### Run

Launch the compiled application:

```powershell
.\build\bin\ReplayByte.exe
```

## Usage

### Instant Replay

1. Launch ReplayByte.
2. Configure your replay and recording preferences.
3. Enable instant replay.
4. Continue playing a game or using your desktop.
5. Use the configured replay hotkey to save recent activity.
6. View the saved clip in the built-in gallery.

### Gameplay & Desktop Recording

1. Launch ReplayByte.
2. Configure recording and audio settings.
3. Start recording through the application or a global hotkey.
4. Stop recording when finished.
5. Access the recording through the built-in gallery.

### Audio Configuration

ReplayByte provides independent controls for microphone and system audio.

Use the audio settings and real-time audio meters to configure input levels and monitor audio activity. Multi-track audio allows microphone and system audio to be handled separately during post-processing.

### Gallery

The integrated gallery provides access to recorded videos, instant replay clips, and screenshots.

Recordings can be previewed using the built-in video player, and individual video frames can be extracted directly from recorded media.

### Background Operation

ReplayByte can run in the background and be controlled through the Windows system tray and global hotkeys, allowing recording and replay actions without interrupting gameplay.

## Design Principles

- **Performance** — Use native Windows APIs and hardware-accelerated encoding to minimize unnecessary processing overhead.
- **Reliability** — Prioritize consistent capture, recording stability, and dependable replay saving.
- **Vendor Independence** — Avoid dependence on a single graphics hardware ecosystem.
- **Simplicity** — Provide essential recording and media management features without unnecessary application complexity.
- **Transparency** — Maintain an open-source codebase that can be inspected, modified, and improved by the community.

## Roadmap

The following areas are proposed for further development and validation:

- [ ] Validate NVIDIA NVENC on physical hardware.
- [ ] Validate AMD AMF on physical hardware.
- [ ] Expand GPU and driver compatibility testing.
- [ ] Benchmark CPU, GPU, and memory utilization.
- [ ] Measure recording impact on gameplay performance.
- [ ] Improve recording stability across different games.
- [ ] Improve technical documentation.

## Contributing

Contributions are welcome, particularly in the areas of hardware compatibility, recording stability, performance optimization, and documentation.

### Getting Started

1. Fork the repository.
2. Clone your fork.
3. Create a feature or bug-fix branch.
4. Implement and test your changes.
5. Commit your changes.
6. Open a pull request.

```bash
git checkout -b feature/your-feature
git add .
git commit -m "feat: describe your changes"
git push origin feature/your-feature
```

For significant architectural changes, open an issue before beginning implementation.

### Contribution Guidelines

- Follow the existing code style and architecture.
- Avoid introducing unnecessary dependencies.
- Test changes before submitting a pull request.
- Document hardware-specific behavior where applicable.
- Keep pull requests focused on a single change.

## Reporting Issues

Report bugs, compatibility problems, and feature requests through [GitHub Issues](https://github.com/byte-foss/ReplayByte/issues).

When reporting recording or performance issues, include:

- ReplayByte version.
- Windows version and build.
- CPU and GPU model.
- Graphics driver version.
- Selected video encoder.
- Recording configuration.
- Steps to reproduce the issue.
- Relevant logs, if available.

Hardware-specific reports are particularly useful for improving compatibility across Intel, NVIDIA, and AMD GPUs.

## License

ReplayByte is licensed under the **GNU General Public License v3.0 (GPL-3.0)**.

You are free to use, study, modify, and redistribute this software under the terms of the license.

See the [LICENSE](LICENSE) file for details.

Third-party dependencies remain subject to their respective licenses and distribution requirements.

---

<p align="center">
  <a href="https://github.com/byte-foss">
    <strong>Byte</strong>
  </a>
</p>

<p align="center">
  ReplayByte is part of the Byte application ecosystem.
</p>

<p align="center">
  <sub>Built for performance. Designed for simplicity.</sub>
</p>
