# Roadmap

The features of the 3D phone (`--phone-3d`), in the order they were built. Each is
controlled from the dock, and documented in [window](window.md#3d-phone).

| Step | Feature               | What it does                                              | Status      |
| ---- | --------------------- | --------------------------------------------------------- | ----------- |
| 1    | Showcase video        | Record the whole 3D phone, with a background, camera moves and highlighted taps | Done, except in Windows and Linux releases (no encoder) |
| 2    | File panel            | Browse the files of the device, save them to the computer, and see the progress of the files dropped on the phone | Done |
| 3    | App launcher          | Search the apps of the device, and open one               | Done |
| 4    | Apps in their window  | Open an app in a separate window (uses [virtual displays](virtual-display.md)) | Done |
| 5    | Instant replay        | Keep the last 30 seconds, to save them afterwards         | Done |
| 6    | Bug report            | One folder with a screenshot, the replay, the logs and the details of the device (needs step 5) | Done |
| 7    | Draw on the screen    | Pen, arrows and spotlight, also visible in captures       | Done |
| 8    | Macros                | Record taps and swipes, and replay them                   | Done |
| 9    | Copy text             | Select an area of the screen to copy its text (macOS text recognition) | Done |
| 10   | Test switches         | Dark mode, font size, language, slow network              | Done |
| 11   | Notifications         | Show the notifications of the device on the computer      | Done |
| 12   | Several phones        | Side by side, possibly with the same input sent to all    | Done |

Smaller additions, also done: wireless pairing by QR code, battery and connection
status in the dock, an image as showcase background, and game controls on the
keyboard.

## Remaining

 - **Showcase videos at 60 fps**: they target 60 fps, but on an Apple M1 a vertical
   video of the most detailed phones gets about 33. Computing the phone takes 8 to
   17 ms per image and reading it 9 ms, for 16.7 ms available: drawing the phone
   must be faster. Skipped frames are reported when the recording ends.
 - **Notifications**: replying to them would require a companion app on the device.
 - **Copy text**: only on macOS.
