/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Linux Windows resources (Retro68 Rez). 'cfrg' comes from RetroPPCAPPL.r. */
#include "Processes.r"
#include "MacTypes.r"

resource 'vers' (1) {
    0x01, 0x00, release, 0x00, verUS,
    "1.0",
    "1.0, EncoreOS: Linux applications in Mac OS windows"
};

/* Runs in the background too: Linux windows open, close, retitle and
 * copy to the clipboard while another program is in front, and the
 * window server's events must be taken in then (without canBackground
 * the Process Manager gives a background program no time at all, so
 * nothing happened until the user switched to it). Suspend and resume
 * events tell it when to hand the keyboard and the clipboard over. */
resource 'SIZE' (-1) {
    reserved,
    acceptSuspendResumeEvents,
    reserved,
    canBackground,
    doesActivateOnFGSwitch,
    backgroundAndForeground,
    dontGetFrontClicks,
    ignoreChildDiedEvents,
    is32BitCompatible,
    isHighLevelEventAware,
    onlyLocalHLEvents,
    notStationeryAware,
    dontUseTextEditServices,
    reserved,
    reserved,
    reserved,
    8192 * 1024,        /* a picture on the clipboard is in here twice */
    1024 * 1024
};
