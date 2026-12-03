ORCA SEAFLAKE TT - the emulator for Windows and Linux
=====================================================

Orca Seaflake is a firmware for the monome Teletype. This program runs that
firmware's own code on your computer: the Teletype's screen (6x), its TR and
CV outputs, the ER-301 ports, and a log of everything it would send on the
I2C bus. Notes for a Disting EX go out as MIDI, so a synth on the computer
can play them. It can also flash the firmware onto a real Teletype.

Start it:
  Windows  double-click "orca-seaflake-tt.exe"
  Linux    ./orca-seaflake-tt   (needs SDL2 and ALSA: on Debian/Ubuntu
           sudo apt install libsdl2-2.0-0 libasound2)

Keys: everything the Teletype's keyboard does (space plays, alt+h is the
firmware's help, ctrl+o loads a patch ...). The emulator's own commands are
F12 then a letter; F12 H shows all of them with the full key and operator
tables:
  F11      the front-panel button         F12 M  MIDI out: next port
  F12 H    help                            F12 I  import SFSCAN/SFPATCH from a USB stick
  F12 E    export to a USB stick           F12 U  flash the Teletype
  F12 D    screensaver now                 F12 Q  quit

MIDI out
  Linux    an ALSA port called "Orca Seaflake TT". Connect it to a synth with
           F12 M (steps through the synths it finds; remembered), or with
           aconnect, qjackctl or the synth's own MIDI input menu.
  Windows  Windows has no virtual MIDI ports, so the emulator opens an
           existing output: the first one that is not the built-in
           "Microsoft GS Wavetable Synth" (else that one). F12 M steps
           through the outputs; the choice is remembered. To reach a DAW,
           install loopMIDI (Tobias Erichsen) and pick its port.
           orca-seaflake-tt.exe --midi-port NAME-OR-NUMBER picks one too.

Your patches, songs and scenes are saved in
  Windows  %APPDATA%\Orca Seaflake Teletype
  Linux    ~/.local/share/Orca Seaflake Teletype

Flashing a Teletype (see FLASHING.TXT and the manual first: it erases scenes)
  needs dfu-programmer:
  Linux    sudo apt install dfu-programmer (and run the emulator with
           permission to the USB device, e.g. a udev rule for 03eb:2ff6)
  Windows  put dfu-programmer.exe (dfu-programmer.github.io) next to the
           emulator, and give the Teletype's bootloader ("AT32UC3B DFU",
           USB 03eb:2ff6) the libusb-win32 / WinUSB driver with Zadig.
  The Teletype goes into its bootloader when you hold the front-panel button
  while switching the case on; connect it with a USB A-to-A cable. The
  emulator shows TELETYPE FOUND, then F12 U, then Y flashes
  orca-seaflake-teletype.hex (next to the emulator).
  The Mac app's ports check (writing the Disting EX / ER-301 settings into
  the firmware before flashing) is not in this version: it flashes the
  firmware as built.

Licence: GPL-2.0 (LICENSE). Orca Seaflake for Teletype is a fork of
monome/teletype and libavr32 (monome, GPL-2.0).
