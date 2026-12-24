# Window

## Disable window

To disable window (may be useful for recording or for playing audio only):

```bash
wrappy --no-window --record=file.mp4
# Ctrl+C to interrupt
```

## Title

By default, the window title is the device model. It can be changed:

```bash
wrappy --window-title='My device'
```

It also updates the terminal title, unless `--no-terminal-title` is set.

## Position and size

The initial window position and size may be specified:

```bash
wrappy --window-x=100 --window-y=100 --window-width=800 --window-height=600
```

By default, the window aspect ratio is preserved when resizing. To disable this
behavior:

```bash
wrappy --no-window-aspect-ratio-lock
```

## Background color

To maintain the device aspect ratio (when using `--no-window-aspect-ratio-lock`
or in fullscreen mode), padding is added around the device. By default, it is
dark gray (`#222`).

This can be changed:

```bash
# Use the hexadecimal color code #234567
# (r, g, b) = (0x23, 0x45, 0x67) = (35, 69, 103)
wrappy --fullscreen --background-color=#234567

# The leading '#' is optional
wrappy --fullscreen --background-color=234567

# Hexadecimal color shorthand (3-digit form) is supported
wrappy --fullscreen --background-color=#567
# is equivalent to:
wrappy --fullscreen --background-color=#556677
```

## Borderless

To disable window decorations:

```bash
wrappy --window-borderless
```

## 3D phone

To display the device screen inside a 3D phone, in a transparent borderless
window:

```bash
wrappy --phone-3d
```

| Action                        | How                                        |
|-------------------------------|--------------------------------------------|
| Rotate the phone              | Drag it, or scroll with the pointer off the screen |
| Choose its angle              | Tilt button of the dock: two sliders, or Front, Left, Right and Back |
| Portrait or landscape         | Landscape / Portrait button of the dock, if the app on the device supports it |
| Face the screen again         | Double-click the phone, off the screen     |
| Power and volume              | Click its side buttons                     |
| Move the window               | <kbd>MOD</kbd> + drag                      |
| Resize the window             | <kbd>MOD</kbd> + scroll                    |

<kbd>MOD</kbd> is the [shortcut modifier](shortcuts.md). Clicking the screen
controls the device, even when the phone is tilted.

The back and the sides of the phone can be wrapped in an image (PNG, JPEG or
WebP), like a vinyl skin, with cutouts around the cameras, buttons and ports:

```bash
wrappy --phone-3d --phone-skin=artwork.jpg
```

The image keeps its proportions: what does not fit the shape of the phone is
cropped, equally on both sides.

### Phones, skins and quick actions

The dock beside the phone chooses the phone or the skin, flips the phone to see
its back, takes screenshots, records the device, sends Back, Home and Recent apps
to it, opens the settings, enters or leaves fullscreen, and closes the window. In
fullscreen, it is shown even if "Show buttons" is off.
Drag the background of the dock to move the window.

Choosing a phone or a skin turns the phone around and opens a sheet of cards.
Hover a card to try it on the phone, and click to keep it. The phone sheet also
has a row of colors: hover one to see it on the bare phone, click to keep it. Scroll over the sheet
to see more cards. <kbd>Esc</kbd>, a click beside the phone or the same button
closes the sheet and turns the phone back.

The same choices are in the menu in the system tray (the menu bar on macOS),
which also has Power, Volume, Fullscreen, "Show buttons", and the captures and
settings below.

| Phone            | `--phone-model` | Colors |
|------------------|-----------------|--------|
| Galaxy S26 Ultra | `s26-ultra`     | Cobalt Violet, Black, White, Sky Blue, Silver Shadow, Pink Gold |
| Pixel 10 Pro     | `pixel-10-pro`  | Moonstone, Obsidian, Porcelain, Jade |
| iPhone 17 Pro    | `iphone-17-pro` | Cosmic Orange, Deep Blue, Silver |

Only the colors the makers sell are offered (on screen, they are approximations).
Each phone remembers its own. A skin covers the back, so the color then shows
only around it.

Only the look changes: the screen always mirrors the connected Android device.

To add a skin, choose the "Add image" card and pick a file: it is copied into the skin
library. "Open skins folder" in the menu shows this library.

The phone, its color, the skin, the settings and whether the buttons are shown are
remembered. Set
`WRAPPY_PHONE3D_DIR` to store them (and the skins) in another directory.

### Screenshots and recordings

The camera button saves a PNG image, and the record button starts and stops a
video of the device screen (without the 3D phone), showing its duration. To
record from the command line, see [recording](recording.md). If the device is
rotated meanwhile, the recording continues in another file.

They are saved in the `Wrappy` folder of your pictures. A message confirms it:
click it to open the folder.

### Showcase

The showcase button records a video of the whole 3D phone in front of a
background, to present an app. Its sheet shows a preview, and the choices:

 - the shape of the video: 9:16, 1:1 or 16:9;
 - the motion of the phone: still, swaying or spinning (it is added to the angle
   you give to the phone, which can still be rotated while recording);
 - whether the clicks on the screen are highlighted;
 - the background (the green one is to be replaced in a video editor).

The video (H.264, 30 fps) is saved with the other captures. The record button
stops it. It requires FFmpeg to be built with an H.264 encoder.

### Settings

The settings button opens a sheet of switches:

| Setting              | Effect                                              |
|----------------------|-----------------------------------------------------|
| Phone in screenshots | Capture the 3D phone as it is rotated, on a transparent background, rather than only the screen |
| Copy screenshots     | Also copy them to the clipboard                     |
| Record sound         | Record the sound of the device with the video       |
| Always on top        | Keep the window above the others                    |
| Device screen off    | Turn the device screen off while mirroring (not remembered) |

"Open folder" and "Change folder" are about where the captures are saved.


## Always on top

To keep the window always on top:

```bash
wrappy --always-on-top
```

## Fullscreen

The app may be started directly in fullscreen:

```bash
wrappy --fullscreen
wrappy -f   # short version
```

Fullscreen mode can then be toggled dynamically with <kbd>MOD</kbd>+<kbd>f</kbd>
or <kbd>F11</kbd> (see [shortcuts](shortcuts.md)).


## Disable screensaver

By default, _wrappy_ does not prevent the screensaver from running on the
computer. To disable it:

```bash
wrappy --disable-screensaver
```


## Render fit

By default, the video stream is rendered in [letterbox] mode: the content fits
the window as best as possible while preserving the aspect ratio.

For [flex displays], the display is continuously resized to match the window, so
render fit is _unscaled_: the content is rendered without scaling.

It is also possible to _stretch_ the content to fit the window without
preserving the aspect ratio (`--render-fit=stretched`).

```bash
wrappy --render-fit=letterbox  # default
wrappy --render-fit=unscaled   # default for flex displays
wrappy --render-fit=stretched
```

[letterbox]: https://en.wikipedia.org/wiki/Letterboxing_(filming)
[flex displays]: virtual-display.md#flex-display
