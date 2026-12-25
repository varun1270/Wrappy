# Wrappy Connect (macOS development build)

This standalone connection window discovers ADB devices and provides QR pairing
before a phone is connected. It is not yet the default launcher in Wrappy.app.

Build it with `./connect-macos/build.sh`. The app is written to
`build/Wrappy Connect.app`. It needs Android platform-tools (`adb`) and opens an
installed `/Applications/Wrappy.app`; set `ADB` or `WRAPPY_APP_PATH` in the
launch environment to use alternate paths.

To pair, put the phone and Mac on the same Wi-Fi network, enable Wireless
debugging on Android, and choose **Pair device with QR code** on the phone.
The code is generated for this pairing attempt; **Create a new code** starts a
new attempt. Existing USB and paired Wi-Fi devices appear in the phone list.
The app does not turn Wireless debugging on or disable authentication.

The phone selector changes the illustrated connection preview. For a connected
vivo V2059, the preview also reads the phone's own accessible boot-image entry
and shows it while opening. This is a visual preview: the phone does not reboot,
and the system archive found on this model contains a single still image. Other
phones use an illustration. The motion respects macOS Reduce Motion.
The **Preview animation** button plays the scan, pairing, connection, and
completion effects without starting a connection. The real progress indicators
advance only after ADB reports the corresponding events.

The companion's separate no-debugging connection is still under development.

Run connection parsing and process timeout tests with:

```sh
swiftc -swift-version 5 -D WRAPPY_CONNECT_TEST -parse-as-library \
  connect-macos/WrappyConnect.swift connect-macos/ConnectTests.swift \
  -o /tmp/wrappy-connect-tests
/tmp/wrappy-connect-tests
```
