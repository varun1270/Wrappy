# Wrappy Companion (development)

This is an independent Android application project. It is **not yet a usable
Wrappy connection**: there is no pairing, network listener, Mac client, video
transport, or remote input session. The existing ADB server and desktop app are
unchanged by this project.

The development UI can request Android screen-capture consent and run a local
capture test. It discards the encoded frames; it does not write them to a file
or send them anywhere. The foreground notification and app offer a stop button.
Android's screen-sharing indicator also allows the user to stop projection. A
separately enabled accessibility service contains a local gesture dispatch
entry point, but it is not connected to any external input.

The project also contains an internal Wrappy-format video writer, bounded touch
message handling, and a single-use TLS-session primitive. These are not wired
into a Mac connection. The Keystore-backed TLS identity has not passed the
on-device handshake check on the connected vivo, so it must not be enabled as a
remote service yet. A later test also timed out on a plain loopback connection
before reaching TLS, so the cause of the handshake failure remains unresolved.

To build with Android SDK 36, Java 17 or later, and Gradle 8.14.2:

```sh
gradle -p companion assembleDebug testDebugUnitTest
```

The output is `companion/build/outputs/apk/debug/WrappyCompanion-debug.apk`.
This debug build is for development only.

Before enabling any remote session, the remaining work includes authenticated
pairing and encrypted transport, integrating the Mac video and control paths,
handling disconnects and capture revocation, and end-to-end tests on real
phones. ADB-only features must be disabled or clearly identified when the
companion is the active connection.
