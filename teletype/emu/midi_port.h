// MIDI out for the SDL front end (main.c), one file per operating system's API:
//
//   macOS    CoreMIDI virtual source "Orca Seaflake TT" (any app can listen to it)
//   Linux    ALSA sequencer port "Orca Seaflake TT" (aconnect / qjackctl / any app
//            can connect to it); midi_port_next() also connects it to a synth
//   Windows  Windows has no virtual MIDI ports: the emulator opens an existing
//            output (a synth, an interface, or a loopMIDI port), chosen with
//            midi_port_next() or --midi-port, remembered between runs

#ifndef _MIDI_PORT_H_
#define _MIDI_PORT_H_

#include <stdint.h>

// choice: the remembered port name (Windows) / connection (Linux), or NULL
void midi_port_open(const char *choice);
void midi_port_close(void);
void midi_port_send(const uint8_t *bytes, int n);
// step to the next output / connection; returns its name ("" = none), which
// the caller can save and pass to midi_port_open next time
const char *midi_port_next(void);
// one line for the window, e.g. MIDI OUT: "ORCA SEAFLAKE TT"
const char *midi_port_status(void);
// the available outputs, for --list-midi
int midi_port_count(void);
const char *midi_port_name(int i);

#endif
