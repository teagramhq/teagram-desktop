<p align="center">
  <img src="https://raw.githubusercontent.com/teagramhq/.github/main/assets/brand/png/t-primary-256.png" width="128" height="128" alt="Teagram logo">
</p>

<h1 align="center">Teagram for Mac</h1>

<p align="center">The Mac app for Teagram, based on Telegram Desktop: sign in with a username and password, no phone number.</p>

<p align="center">
  <a href="https://teagram.io">teagram.io</a> ·
  <a href="https://web.teagram.io">Open Teagram Web</a> ·
  <a href="https://github.com/teagramhq/teagram-server">Server</a> ·
  <a href="https://github.com/teagramhq/teagram-web">Web client</a> ·
  <a href="https://github.com/teagramhq/teagram-desktop">Mac app</a>
</p>

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/teagram-windows-dark.png">
    <img src="docs/assets/teagram-windows-light.png" width="830" alt="Teagram for Mac and Teagram Web side by side, both showing the group chat Tea club.">
  </picture>
</p>

## Status

Teagram is in early development. Expect breaking changes, and don't rely on it for anything important yet.

This app runs on macOS only. Windows and Linux builds are not available.

## Get started

You need a Mac with Apple silicon and macOS 13 or later, and the address of a Teagram server. Published builds are early pre-releases.

1. Download the `Teagram-macOS-arm64` zip file of the newest build from [Releases](https://github.com/teagramhq/teagram-desktop/releases).
2. Unzip it and move Teagram to Applications.
3. Open it. Teagram for Mac isn't notarized by Apple, so macOS stops it the first time you open it. Go to System Settings > Privacy & Security, choose Open Anyway next to the message about Teagram, and confirm. After that, it opens like any other app.

Your account is on a Teagram server. Teagram for Mac signs in to your own server or one you're invited to. To run your own, use [Teagram Server](https://github.com/teagramhq/teagram-server) and its [self-hosting guide](https://github.com/teagramhq/teagram-server/blob/main/docs/self-hosting.md). [Server enrollment](docs/server_enrollment.md) explains how the app checks a server.

Published builds update themselves. Teagram checks GitHub when it starts and once a day, downloads a newer build, verifies its signature and restarts when you're not using it. After you sign in, you can turn this off with Update automatically in Settings > Advanced. After an update, macOS may ask again for permissions such as microphone or camera access.

## Features

- Sign-in with a username and password. Phone and QR sign-in are not supported.
- One-to-one chats, groups and channels.
- Photos and files.
- Reactions, polls, folders and search.

## Build

You need a Mac with Apple silicon, Xcode, [Homebrew](https://brew.sh), CMake and wget.

```sh
brew install automake libtool meson nasm ninja pkg-config
sudo xcode-select -s /Applications/Xcode.app/Contents/Developer

git clone --recursive https://github.com/teagramhq/teagram-desktop.git
cd teagram-desktop
./Telegram/build/prepare/mac.sh skip-release silent

cd Telegram
./configure.sh \
  -G "Ninja Multi-Config" \
  -D CMAKE_OSX_ARCHITECTURES=arm64 \
  -D CMAKE_CONFIGURATION_TYPES=Debug \
  -D TDESKTOP_API_TEST=ON \
  -D DESKTOP_APP_DISABLE_AUTOUPDATE=ON
cmake --build ../out --config Debug --parallel
```

The library step downloads and builds the dependencies into `Libraries` and `ThirdParty` folders next to your clone, which takes a long time. The app is built at `out/Debug/Teagram.app` in the clone. A build made this way updates itself too, and it counts any published build as newer, so the newest one can replace it, even while the sign-in screen is open. To keep your own build, copy `Teagram.app` somewhere else before you first open it. After you sign in, you can turn off Update automatically in Settings > Advanced.

## Documentation

- [Server enrollment](docs/server_enrollment.md): how the app finds and checks a server.
- [Self-hosting guide](https://github.com/teagramhq/teagram-server/blob/main/docs/self-hosting.md): how to run your own Teagram server.

## License

Teagram for Mac is based on [Telegram Desktop](https://github.com/telegramdesktop/tdesktop) and licensed under GPL-3.0 with the OpenSSL exception. See [LICENSE](LICENSE) and [LEGAL](LEGAL).

## Not affiliated with Telegram

Teagram is an independent project. It is not affiliated with, endorsed by or connected to Telegram. "Telegram" is a trademark of its owner, used here only to describe protocol compatibility.
