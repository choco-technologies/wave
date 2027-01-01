# Wave for dmodOS

[![CI](https://github.com/choco-technologies/wave/actions/workflows/ci.yml/badge.svg)](https://github.com/choco-technologies/wave/actions/workflows/ci.yml)

A PhoneUI client for a Simplinion Wave server. Browse and search your library,
choose a configured Wave output, and control playback from the Now playing tab.

## Build and install

Use the dmod SDK with the `todmvs`, `todmv` and `mkdmrpkg` tools that support GUI
assets. Build for the target architecture. The build packages the application,
icon and view together.

```sh
cmake -S . -B build -DDMOD_TOOLS_NAME=arch/xtensa/esp32s3 -DDMOD_USE_RELDYN=ON -DWAVE_TLS=OFF
cmake --build build --target wave
```

Include the package in the dmod-boot module list as `wave @screen 480x800` (the Elecrow) or `wave @screen 800x1280` (an
800x1280 portrait screen, e.g. the 8" ESP32-P4 board).
External installation uses `/ext/bin/wave.dmfc`, `/ext/icons/wave.dmvi` and
`/ext/views/wave/wave.dmv`. PhoneUI launches it with `--display <rent>`.

The connected build gets `dmhttp` and the other network modules from the dmod
registry. Set `DMOD_DMM_URL` to use a custom module manifest.

On platforms with a supported `dmtls`, the default Wave build allows HTTPS.
TLS needs the system UTC clock and the board's `dmcrypto` entropy source.
Use `-DWAVE_NETWORK=OFF` for a PhoneUI and input build without a network stack.

## Connect

For HTTPS, place a PEM or DER CA for the server at `/ext/cfg/wave/ca.pem`.
Optionally put the base URL in `/ext/cfg/wave/server` as one line. An explicit
`http://` URL uses unencrypted HTTP, intended for a trusted test network.
Open **Connection** and sign in. After a successful login, Wave saves one account
in a device-key-protected `dmsecrets` vault at `/ext/wave.vault`. Set
`DMSECRETS_WAVE_PATH` to choose another file. Wave restores the account details
when it starts and uses the saved password when you select **Sign in** with that
server and username. **Forget saved password** removes the saved account. The
server session token stays in memory. If the vault is unavailable, you can still
sign in with a typed password.

Server-side playback requires an account with permission to control Wave outputs
and at least one configured receiver.

See [the GUI contract](docs/gui.md) for screen variants and text input.
