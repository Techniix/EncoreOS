/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SIZE resource of EncoreOS's own Mac programs (not ISp Check, which has
 * its own). Retro68's default with one change: high-level event aware.
 * Without it the Event Manager refuses Apple events these programs send
 * (EncoreOS Update's and Startup System's Restart to the Finder) and never
 * delivers the ones they handle (the Finder's Quit at Restart and Shut
 * Down, so the shared Quit handler in sysapp.c never ran). Every event
 * loop and dialog filter passes kHighLevelEvent to AEProcessAppleEvent
 * (sa_dialog_event for the dialog-based ones).
 * CAN_BACKGROUND: for programs that go on behind others (background.r). */
#include "Processes.r"

resource 'SIZE' (-1) {
	reserved,
	ignoreSuspendResumeEvents,
	reserved,
#ifdef CAN_BACKGROUND
	canBackground,
#else
	cannotBackground,
#endif
	needsActivateOnFGSwitch,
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
	1024 * 1024,
	1024 * 1024
};
