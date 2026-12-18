/* EncoreOS Media Creator: memory and multitasking (overrides Retro68's
   default SIZE). Can run in the background while it writes, like
   Apple's own disk utilities. */
#include "Processes.r"
resource 'SIZE' (-1) {
	reserved, acceptSuspendResumeEvents, reserved, canBackground,
	doesActivateOnFGSwitch, backgroundAndForeground, dontGetFrontClicks,
	ignoreChildDiedEvents, is32BitCompatible, isHighLevelEventAware,
	onlyLocalHLEvents, notStationeryAware, dontUseTextEditServices,
	reserved, reserved, reserved,
	3 * 1024 * 1024,
	2 * 1024 * 1024
};
