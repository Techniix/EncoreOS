/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Install EncoreOS's SIZE resource, overriding Retro68's default: the app
 * is high-level event aware, so the Finder can ask it to quit at restart
 * and it can send the Finder its Restart event (Apple events are refused
 * from applications that are not). */
#include "Processes.r"

resource 'SIZE' (-1) {
	reserved,
	acceptSuspendResumeEvents,
	reserved,
	canBackground,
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
