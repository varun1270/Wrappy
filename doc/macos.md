# On macOS

## Install

Wrappy is built from source. Follow [build.md](build.md) to build and install it.

To get an app that you can open from Finder, Launchpad or Spotlight:

```bash
release/build_macos_app.sh build/server/wrappy-server
ditto build-macos-app/dist/Wrappy.app /Applications/Wrappy.app
```

It opens your phone with `--phone-3d`, and writes its log to
`~/Library/Logs/Wrappy.log`. It uses the libraries installed by Homebrew: if it
stops opening after a Homebrew upgrade, run these commands again.


## Run

_Make sure that your device meets the [prerequisites](/README.md#prerequisites)._

Once installed, run from a terminal:

```bash
wrappy
```

or with arguments (here to disable audio and record to `file.mkv`):

```bash
wrappy --no-audio --record=file.mkv
```

Documentation for command line arguments is available:
 - `man wrappy`
 - `wrappy --help`
 - on [github](/README.md)
