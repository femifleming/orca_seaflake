// MIDI out for the SDL front end: see midi_port.h.

#include "midi_port.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PORT_NAME "Orca Seaflake TT"

static char status[200] = "MIDI OUT: NONE";

static void upper(char *s) {
    for (; *s; s++)
        if (*s >= 'a' && *s <= 'z') *s -= 32;
}

////////////////////////////////////////////////////////////////////////////
#if defined(__APPLE__)

#include <CoreMIDI/CoreMIDI.h>

static MIDIClientRef client;
static MIDIEndpointRef src;

void midi_port_open(const char *choice) {
    (void)choice;
    if (MIDIClientCreate(CFSTR(PORT_NAME), NULL, NULL, &client) != noErr) return;
    if (MIDISourceCreate(client, CFSTR(PORT_NAME), &src) == noErr)
        snprintf(status, sizeof status, "MIDI OUT: \"%s\" (VIRTUAL)", PORT_NAME);
    upper(status);
}

void midi_port_close(void) {
    if (src) MIDIEndpointDispose(src);
    if (client) MIDIClientDispose(client);
    src = 0;
    client = 0;
}

void midi_port_send(const uint8_t *b, int n) {
    if (!src || n < 1 || n > 3) return;
    Byte buf[64];
    MIDIPacketList *pl = (MIDIPacketList *)buf;
    MIDIPacket *p = MIDIPacketListInit(pl);
    MIDIPacketListAdd(pl, sizeof(buf), p, 0, n, b);
    MIDIReceived(src, pl);
}

const char *midi_port_next(void) {
    return NULL;  // the virtual source is always there; nothing to choose
}
int midi_port_count(void) {
    return 1;
}
const char *midi_port_name(int i) {
    return i == 0 ? PORT_NAME " (virtual)" : "";
}

////////////////////////////////////////////////////////////////////////////
#elif defined(_WIN32)

#include <windows.h>
#include <mmsystem.h>

static HMIDIOUT out;
static int out_index = -1;
static char names[64][MAXPNAMELEN];
static int n_names;

static void scan(void) {
    n_names = 0;
    UINT n = midiOutGetNumDevs();
    for (UINT i = 0; i < n && n_names < 64; i++) {
        MIDIOUTCAPSA caps;
        if (midiOutGetDevCapsA(i, &caps, sizeof caps) != MMSYSERR_NOERROR) caps.szPname[0] = 0;
        snprintf(names[n_names++], MAXPNAMELEN, "%s", caps.szPname);
    }
}

static void use(int i) {
    if (out) {
        midiOutReset(out);
        midiOutClose(out);
        out = NULL;
    }
    out_index = -1;
    if (i >= 0 && i < n_names && midiOutOpen(&out, (UINT)i, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
        out_index = i;
        snprintf(status, sizeof status, "MIDI OUT: \"%s\" (F12 M CHANGES)", names[i]);
    }
    else if (i >= 0 && i < n_names)
        snprintf(status, sizeof status, "MIDI OUT: \"%s\" IS BUSY (F12 M CHANGES)", names[i]);
    else
        snprintf(status, sizeof status, "MIDI OUT: NONE (F12 M PICKS A PORT, E.G. LOOPMIDI)");
    upper(status);
}

void midi_port_open(const char *choice) {
    scan();
    int pick = -1;
    if (choice) {
        // a remembered port by name ("" = the player chose none), or a number
        for (int i = 0; i < n_names; i++)
            if (choice[0] && !strcmp(names[i], choice)) pick = i;
        if (pick < 0 && choice[0] >= '0' && choice[0] <= '9') pick = atoi(choice);
    }
    else {
        // first run: the first port that is not the built-in GS synth, else the GS synth
        for (int i = 0; i < n_names && pick < 0; i++)
            if (!strstr(names[i], "GS Wavetable")) pick = i;
        if (pick < 0 && n_names) pick = 0;
    }
    use(pick);
}

void midi_port_close(void) {
    use(-1);
}

void midi_port_send(const uint8_t *b, int n) {
    if (!out || n < 1 || n > 3) return;
    DWORD m = b[0] | (n > 1 ? b[1] << 8 : 0) | (n > 2 ? b[2] << 16 : 0);
    midiOutShortMsg(out, m);
}

const char *midi_port_next(void) {
    int cur = out_index;
    scan();
    int next = cur + 1 >= n_names ? -1 : cur + 1;
    use(next);
    return next < 0 ? "" : names[next];
}
int midi_port_count(void) {
    scan();
    return n_names;
}
const char *midi_port_name(int i) {
    return i >= 0 && i < n_names ? names[i] : "";
}

////////////////////////////////////////////////////////////////////////////
#elif defined(__linux__) && !defined(NO_ALSA)

#include <alsa/asoundlib.h>

static snd_seq_t *seq;
static int me = -1, my_client;
static snd_midi_event_t *enc;
static struct {
    int client, port;
    char name[160];
} dests[64];
static int n_dests, conn = -1;  // index into dests, -1 = no connection made by us

static void scan(void) {
    n_dests = 0;
    if (!seq) return;
    snd_seq_client_info_t *ci;
    snd_seq_port_info_t *pi;
    snd_seq_client_info_alloca(&ci);
    snd_seq_port_info_alloca(&pi);
    snd_seq_client_info_set_client(ci, -1);
    while (snd_seq_query_next_client(seq, ci) >= 0) {
        int c = snd_seq_client_info_get_client(ci);
        if (c == 0 || c == my_client) continue;  // the system client, ourselves
        snd_seq_port_info_set_client(pi, c);
        snd_seq_port_info_set_port(pi, -1);
        while (snd_seq_query_next_port(seq, pi) >= 0 && n_dests < 64) {
            unsigned caps = snd_seq_port_info_get_capability(pi);
            if ((caps & (SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE)) !=
                (SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE))
                continue;
            if (caps & SND_SEQ_PORT_CAP_NO_EXPORT) continue;
            dests[n_dests].client = c;
            dests[n_dests].port = snd_seq_port_info_get_port(pi);
            snprintf(dests[n_dests].name, sizeof dests[0].name, "%s:%s", snd_seq_client_info_get_name(ci),
                     snd_seq_port_info_get_name(pi));
            n_dests++;
        }
    }
}

static void connect_to(int i) {
    if (conn >= 0 && conn < n_dests) snd_seq_disconnect_to(seq, me, dests[conn].client, dests[conn].port);
    conn = -1;
    if (i >= 0 && i < n_dests && snd_seq_connect_to(seq, me, dests[i].client, dests[i].port) >= 0) conn = i;
    if (conn >= 0)
        snprintf(status, sizeof status, "MIDI OUT: \"%s\" -> %s (F12 M CHANGES)", PORT_NAME, dests[conn].name);
    else
        snprintf(status, sizeof status, "MIDI OUT: \"%s\" (ALSA, F12 M CONNECTS A SYNTH)", PORT_NAME);
    upper(status);
}

void midi_port_open(const char *choice) {
    if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_OUTPUT, 0) < 0) {
        seq = NULL;
        snprintf(status, sizeof status, "MIDI OUT: NO ALSA SEQUENCER");
        return;
    }
    snd_seq_set_client_name(seq, PORT_NAME);
    my_client = snd_seq_client_id(seq);
    me = snd_seq_create_simple_port(seq, PORT_NAME, SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
                                    SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    snd_midi_event_new(64, &enc);
    scan();
    int pick = -1;
    if (choice && choice[0])
        for (int i = 0; i < n_dests; i++)
            if (!strcmp(dests[i].name, choice)) pick = i;
    connect_to(pick);
}

void midi_port_close(void) {
    if (enc) snd_midi_event_free(enc);
    if (seq) snd_seq_close(seq);
    enc = NULL;
    seq = NULL;
}

void midi_port_send(const uint8_t *b, int n) {
    if (!seq || me < 0 || !enc || n < 1) return;
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_midi_event_reset_encode(enc);
    if (snd_midi_event_encode(enc, b, n, &ev) <= 0 || ev.type == SND_SEQ_EVENT_NONE) return;
    snd_seq_ev_set_source(&ev, me);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);
    snd_seq_event_output_direct(seq, &ev);
}

const char *midi_port_next(void) {
    if (!seq) return NULL;
    char cur[160] = "";
    if (conn >= 0) snprintf(cur, sizeof cur, "%s", dests[conn].name);
    if (conn >= 0) snd_seq_disconnect_to(seq, me, dests[conn].client, dests[conn].port);
    conn = -1;
    scan();
    int at = -1;
    for (int i = 0; i < n_dests; i++)
        if (cur[0] && !strcmp(dests[i].name, cur)) at = i;
    int next = at + 1 >= n_dests ? -1 : at + 1;
    connect_to(next);
    return next < 0 ? "" : dests[next].name;
}
int midi_port_count(void) {
    scan();
    return n_dests;
}
const char *midi_port_name(int i) {
    return i >= 0 && i < n_dests ? dests[i].name : "";
}

////////////////////////////////////////////////////////////////////////////
#else  // no MIDI API

void midi_port_open(const char *choice) {
    (void)choice;
}
void midi_port_close(void) {}
void midi_port_send(const uint8_t *b, int n) {
    (void)b;
    (void)n;
}
const char *midi_port_next(void) {
    return NULL;
}
int midi_port_count(void) {
    return 0;
}
const char *midi_port_name(int i) {
    (void)i;
    return "";
}

#endif

const char *midi_port_status(void) {
    return status;
}
