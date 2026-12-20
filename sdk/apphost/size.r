/* The app host's memory: its frame buffers (about 1.3 MB) and room for
   the Toolbox objects the program asks for (windows, regions, resources).
   An application can give its own 'SIZE' (-1) in its resources. */
#include "Processes.r"
resource 'SIZE' (-1) {
	reserved, acceptSuspendResumeEvents, reserved, canBackground,
	doesActivateOnFGSwitch, backgroundAndForeground, dontGetFrontClicks,
	ignoreChildDiedEvents, is32BitCompatible, isHighLevelEventAware,
	onlyLocalHLEvents, notStationeryAware, dontUseTextEditServices,
	reserved, reserved, reserved,
	4 * 1024 * 1024,
	3 * 1024 * 1024
};
