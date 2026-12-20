/* The app host's memory: its frame buffers (320 KB) and room for
   the Toolbox objects the program asks for (windows, regions, resources).
   An application can give its own 'SIZE' (-1) in its resources. */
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
