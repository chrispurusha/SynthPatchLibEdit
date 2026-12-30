# Building SynthPatchLibEdit

## Prerequisites

Install the following via Homebrew (https://brew.sh):

```
brew install cmake uncrustify
```

- **cmake** — builds glfw and freetype
- **uncrustify** — code formatter (optional, only needed when editing source)

Xcode and its command line tools are also required:

```
xcode-select --install
```

## 1. Clone beside SynthLib

SynthLib is a shared checkout beside this project, not part of it:

```
git clone --recurse-submodules https://github.com/chrispurusha/SynthLib.git
git clone https://github.com/chrispurusha/SynthPatchLibEdit.git
git clone https://github.com/chrispurusha/AllAlike.git     # optional: the drawn front panels
```

A project builds against whatever SynthLib is checked out, so keep it up to date with `git -C ../SynthLib pull`.

## 2. Build SynthLib

Nothing to do by hand: each build runs `SynthLib/do-build` first, which builds the library and its third-party
libraries when they are out of date. See `SynthLib/Docs/build.md`.

## 3. Build

`./do-build` builds a universal Release app, with the layouts inside it, and installs it in `/Applications` (`--no-install` builds only; it will not replace a running copy). Or open `SynthPatchLibEdit.xcodeproj` and build normally; either runs `../SynthLib/do-build` first.

## 4. Code formatting (optional)

After editing source files, run from the repository root:

```
./do-uncrustify
```

## Windows

Built on the Mac by cross-compiling, or on Windows itself - see `Docs/windows-port.md`. `./do-release-windows beta`
makes the release zip, one file with an `x64` and an `arm64` folder.

## Linux

Cross-compiled on the Mac with zig - see `Docs/linux-port.md`. `./do-release-linux beta` makes the release `.tar.gz`, one file with an
`x86_64` and an `aarch64` folder. How to install and set it up is in its `Read Me First.txt` (`platform/linux/`).
