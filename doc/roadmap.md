# Roadmap

What is planned for the 3D phone (`--phone-3d`), in the order it will be built.
Each step is usable on its own, and is controlled from the dock.

| Step | Feature               | What it does                                              | Status      |
| ---- | --------------------- | --------------------------------------------------------- | ----------- |
| 1    | Showcase video        | Record the whole 3D phone, with a background, camera moves and highlighted taps | Done, except in Windows and Linux releases (no encoder) |
| 2    | File panel            | Browse the files of the device, save them to the computer, and see the progress of the files dropped on the phone | Planned |
| 3    | App launcher          | Search the apps of the device, and open one               | Planned     |
| 4    | Apps in their window  | Open an app in a separate window (uses [virtual displays](virtual-display.md)) | Planned |
| 5    | Instant replay        | Keep the last 30 seconds, to save them afterwards         | Planned     |
| 6    | Bug report            | One folder with a screenshot, the replay, the logs and the details of the device (needs step 5) | Planned |
| 7    | Draw on the screen    | Pen, arrows and spotlight, also visible in captures       | Planned     |
| 8    | Macros                | Record taps and swipes, and replay them                   | Planned     |
| 9    | Copy text             | Select an area of the screen to copy its text (macOS text recognition) | Planned |
| 10   | Test switches         | Dark mode, font size, language, slow network              | Planned     |
| 11   | Notifications         | Show the notifications of the device on the computer      | To study    |
| 12   | Several phones        | Side by side, possibly with the same input sent to all    | To study    |

Smaller additions, to be done along the way: wireless pairing by QR code, battery
and connection status in the dock, an image as showcase background, game controls
on the keyboard, showcase videos at 60 fps (drawing the phone must be faster).

## To study first

 - **Notifications**: reading them from the shell is limited, a small companion
   app on the device may be necessary, in particular to reply.
 - **Several phones**: the program handles one device per process.
 - **Slow network**: may not be possible on every device without root.
