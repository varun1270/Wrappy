# Wrappy Link

Connect an Android phone to a Mac without adb, a cable or wireless debugging. It has two parts:

 - [`link-android/`](../link-android): the app for the phone (Android 10 or later);
 - [`link-macos/`](../link-macos): the app for the Mac (macOS 15 or later), which contains Wrappy.

## Build and install

```bash
link-android/build.sh      # test and build the APK
ninja -C build             # Wrappy itself
link-macos/build.sh        # build/Wrappy Link.app
```

Copy the APK to the phone and open it, or use `adb install` once. The app itself never uses adb.

The webcam is separate, since Apple only lets a paid team sign it: run `WRAPPY_TEAM=<team> link-macos/Camera/build.sh`
before `link-macos/build.sh`, with `WRAPPY_LINK_TEAM=<team>` if Wrappy Link is signed by another one. Without it, the rest works.

Then open both apps on the same Wi-Fi, and scan the QR code of the Mac with the phone. Once they are paired, they can also
be connected without a common Wi-Fi, by the hotspot of the phone (see below).

Everything else is off until it is allowed in the phone app. If the APK was opened from a browser
or a file manager, Android 13 and later first refuse _Control the screen_ and _Notifications_
("Restricted setting"): open the details of the app, then its menu, _Allow restricted settings_.

## Features

| | Needs, on the phone |
|---|---|
| Show the screen in the 3D phone | the agreement asked by Android each time |
| Sound of the phone | _Sound_ |
| Use the phone as a display of the Mac (needs _Screen Recording_ on the Mac) | opens at once with _Control the screen_, otherwise by a notification |
| Draw in the apps of the Mac with the pen of a tablet, on its display (needs _Accessibility_ on the Mac) | |
| Use the phone as a webcam of the Mac, and as its microphone (needs _Wrappy Camera_ and _Wrappy Microphone_ on the Mac) | the camera and the microphone, asked the first time; opens at once with _Control the screen_, otherwise by a notification |
| Touch, scroll, type, paste, navigation and volume keys, drop files | _Control the screen_ |
| Notifications: read, reply, press their buttons (such as to answer a call), dismiss | _Notifications and music_ |
| Control the music | _Notifications and music_ |
| Browse and save the photos | _Photos_ |
| Browse and save the files, move them to another folder | _All files_ |
| Send files to the phone, in `Download/Wrappy Link` | |
| Send folders, or into a chosen folder | _All files_ |
| Send files, texts and links to the Mac: _Share_, _Send to Mac_, in `Downloads/Wrappy` | |
| Shared clipboard | |
| Open an app, a link or a number on the phone | opens at once with _Control the screen_, otherwise by a notification |
| Use the mobile internet of the phone on the Mac, by its hotspot | turned on at once with _Control the screen_, otherwise by a notification |
| Turn on this hotspot without a common Wi-Fi | _Bluetooth_ |
| Battery, storage, flashlight, find my phone, find my Mac | |
| From the phone: battery and volume of the Mac, mute it, turn off its display | |

Files can be dragged in all directions: from the _Files_ and _Photos_ pages to the Finder or another app
(it is always a copy, received where it is dropped), from the Finder to a folder of the _Files_ page or to the
open one, and from a folder of the phone to another one or to the path at the top (it is moved). Elsewhere in
the window, they go to `Download/Wrappy Link`. A folder opens when the pointer stays over it. Several files are
selected by a click with Cmd or Shift. Nothing is ever replaced: the new one is named `name (2)`. The hidden
files of the phone are neither shown nor copied to the Mac, and the links of the Mac are not sent.

The display is sent through the USB cable if it is connected and the USB debugging is already allowed
(adb must be installed on the Mac): it is much steadier than the Wi-Fi, and used as soon as it is connected. The connection is the same,
encrypted and only with the paired phone. On a Xiaomi phone, allow _Open new windows while running in
the background_ in its _Other permissions_, otherwise a notification must be tapped each time. macOS has
no documented way to add a monitor, so a new version of macOS could prevent it.

It behaves like a monitor: it rotates with the phone, macOS remembers its position, and the size of its text
is chosen in the settings or in the menu bar. If the connection is lost or the phone is locked, the windows
stay on it for 10 seconds, then it is removed until the phone is back. When the screens of the Mac are off,
the phone can sleep too. _Back_ or _Home_ on the phone stops it.

A tablet or a phone with an active pen (such as the S Pen or a USI pen) is also a drawing tablet: use it as a
display, move the window of the drawing app to it, and draw. The apps receive the pressure, the tilt, the eraser and
the hover of the pen, as from any graphics tablet. Its button is a right click, the second one a middle click. macOS
asks once to allow Wrappy Link in _Accessibility_, when the pen is first used. The fingers and the palm do nothing on
the display, and neither does a passive stylus with a rubber tip, which Android can not distinguish from a finger. A
tablet has more space than a phone, according to its size.

To use the phone as a webcam, open the _Camera_ page and add _Wrappy Camera_ to this Mac, once: macOS asks to allow it in
_System Settings, General, Login Items & Extensions_. Then choose _Use it as a webcam_, there or in the menu bar, and choose
_Wrappy Camera_ in FaceTime, Zoom, Meet, OBS or another app. The phone only opens its camera while an app shows it, or while the
page is visible: the rest of the time, the apps see the logo. A notification on the phone can stop it.

It uses the USB cable under the same conditions as the display, and the Wi-Fi otherwise. It changes to the cable once it is
connected, and comes back by itself after a lost connection or a phone call. On a slow Wi-Fi, the quality of the picture is
reduced. The picture is upright in all positions, but only fills the window if the phone is held sideways. The lens, the zoom,
the brightness, the light and the mirror can be changed during a call. Some phones hide their additional lenses from the apps.
_Keep me in the middle_ finds the faces on the Mac, and follows them slowly. By USB, the phone then sends more pixels (1440p),
so that the part shown stays sharp.
It works best with the phone held sideways: an upright picture is narrow, and has black sides if you are very near.

_Use its microphone_ adds _Wrappy Microphone_, with the password of an administrator. It is a driver of the sound system, in
`/Library/Audio/Plug-Ins/HAL`: delete it there to remove it. The phone only records while an app listens to it.

To use the internet of the phone, type the name and the password of its hotspot in the settings, once: Android does
not tell them to the apps. Then choose _Use its internet_ in the menu bar. Android does not let an app turn on the
hotspot either, so _Control the screen_ opens its page and presses its switch. The phone must be unlocked, and a Xiaomi
phone needs the same permission as above, otherwise a notification must be tapped. If the hotspot has a password, macOS
asks to allow Wrappy Link in _Location Services_, since it hides the names of the networks from the other apps. The Mac
remembers the network of a hotspot without a password: anybody can join it, or create one with the same name.
_Stop using its internet_ turns off the hotspot, and macOS goes back to a Wi-Fi it knows.

Without a common Wi-Fi, _Use its internet_ is also on the page shown while the Mac is looking for the phone. The Mac asks for
the hotspot by Bluetooth, joins it, then everything works as on a Wi-Fi. The Bluetooth of both must be on, but nothing has to
be paired in its settings: it only carries this request, since it is too slow for the rest.

Android sets some limits to the apps, which only adb can exceed:

 - what is copied on the phone is only sent by the button _Clipboard_ (also in the quick settings) or
   by _Share_, since an app in the background can not read the clipboard;
 - the screens protected by their app (banks, private browsing) are black;
 - the phone screen can not be turned off while it is mirrored;
 - some apps do not let their sound be captured, and the calls are never captured;
 - a mouse drag is repeated by short gestures, so it is less precise than with adb.

## Security

 - Every connection uses TLS 1.3, with a certificate on both sides. The key of the phone is created
   in the Android Keystore and can not leave it. The key of the Mac is in
   `~/Library/Application Support/Wrappy Link`, readable by the user only.
 - There is no server on the Internet, no account and no certification authority: each device only
   accepts the exact certificate of the other one. An unknown computer is refused by the
   handshake, before anything it sends is read.
 - The QR code contains the fingerprint of the Mac and a secret of 128 bits, used once and valid for
   3 minutes. The phone asks for a confirmation, then proves that it has seen the secret, by an HMAC
   which includes both certificates: nobody can stand between them.
 - The phone is advertised on the network with a random name.
 - _Forget_ closes the connections of the Mac at once.
 - The files received get a safe name in the chosen folder. The Mac can only reach the shared storage of the
   phone, and a file only appears once it is complete. The Mac never opens by itself a link or a
   file it received. The phone only opens the links of the web, phone, messages, mail and maps.
 - The password of the hotspot is in the same folder as the key of the Mac, readable by the user only. It is not sent
   to the phone, and _Forget_ deletes it.
 - By Bluetooth, the phone only accepts to turn its hotspot on or off. The request is signed by the key of a paired Mac,
   for a number that the phone chose for it: nobody can create or repeat it. While a Mac is paired and _Bluetooth_ is
   allowed, the devices nearby can see that a phone has Wrappy Link, but not its name.
 - The phone only sends its camera and its microphone to the Mac for which the user has started them, and shows it by a notification.
   _Wrappy Camera_ only accepts the pictures of Wrappy Link, which it recognizes by its signature. The faces are only looked for
   on the Mac, and nothing is kept.
 - What is marked as private by the password managers is not sent by the shared clipboard.
 - Wrappy connects to Wrappy Link on a port of this Mac only, with a secret given in its environment
   (option `--link`).

A paired and unlocked Mac can do what was allowed on the phone, so only pair your own. The phone can only
make the Mac ring, change its volume and turn off its display. While it is used as a display, and if the Mac allows it
in _Accessibility_, its pen can also click, but only on this display.

## Protocol

The phone listens on the port 47150 (or another one if it is in use) and advertises
`_wrappylink._tcp`. The first line of each connection is a JSON object, such as `{"open": "main"}`:

 - `pair`: see [`Pairing.swift`](../link-macos/Sources/Pairing.swift);
 - `main`: messages in both directions, one JSON object per line;
 - `display`: the video of a virtual monitor of the Mac, see [`Display.swift`](../link-macos/Sources/Display.swift),
   and the pen of the phone, see [`Pen.java`](../link-android/src/main/java/com/wrappy/link/Pen.java);
 - `camera`: the video of the camera, see [`Webcam.swift`](../link-macos/Sources/Webcam.swift), and `microphone`: its sound, see
   [`Microphone.swift`](../link-macos/Sources/Microphone.swift);
 - `video`, `audio`, `control`: the streams of [Wrappy](develop.md);
 - `get`: one file, `{"path": ...}`, `{"photo": id}` or `{"id": of an offer}`;
 - `put`: one file, with its `name` and `size`. With a `folder` (from the root of the shared storage), the phone
   first answers `{"ready": true}` or an `error`, then gives the `path` of the file at the end.

In `main`, `display` asks the phone to open its display, which answers `display-ready` each time it is visible.
`display-end` (from the phone) and `display-stop` (from the Mac) close it.

In the same way, `camera` asks to use the phone as a webcam, which answers `camera-ready`, and `camera-end` or `camera-stop` ends it.
It contains the settings (`lens`, `zoom`, `exposure` from -1 to 1, `microphone`), which `camera-set` changes. The phone says
`"camera": true` in its status if it knows them.

The requests `move` (`path`, to `folder`) and `folder` (create `name` in `path`) give the new `path`.
The phone says `"folders": true` in its status if it knows them and the `folder` of `put`: otherwise the Mac only
sends files to `Download/Wrappy Link`. It says `"pen": true` if it has an active pen.

`{"type": "hotspot", "on": true}` asks the phone to turn on its hotspot, or to turn it off. The phone tells its state by
`hotspot` in its status, which is absent if it has none. The Mac does not wait for it, since the phone may leave the
Wi-Fi at once: it looks for the network, then connects to the phone at the address of its router.

If it is not connected, the Mac asks it by Bluetooth Low Energy. It reads a number of 16 bytes, writes its request (see
[`BluetoothRequest.java`](../link-android/src/main/java/com/wrappy/link/BluetoothRequest.java)), then reads the answer: 1 if a
notification must be tapped on the phone, or 0.

## Tests

`link-android/build.sh` runs the tests of the phone app. `link-macos/test.sh` checks the Mac side
with a simulated phone ([`fake_phone.py`](../link-macos/Tests/fake_phone.py)), including the refusal
of a wrong secret, of an unknown Mac and of an impostor. It also runs the driver of the microphone without installing it
([`microphone.c`](../link-macos/Tests/microphone.c)). `link-macos/screens.sh` saves a picture of each page.
[`real_phone.swift`](../link-macos/Tests/real_phone.swift) does the same with a real phone.
