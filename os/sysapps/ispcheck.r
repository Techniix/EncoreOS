/* ISp Check: InputSprocket's application resource ('isap' 128, documented
   in the InputSprocket Reference): flags 3 = uses InputSprocket and uses
   ISpInit, so InputSprocket's configuration dialog serves this program. */
data 'isap' (128) {
    $"0000 0003 0000 0000 0000 0000 0000 0000"
};

/* InputSprocket's configuration dialog is built in the program's own heap
   (with Retro68's default partition ISpConfigure gave memFullErr) */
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
