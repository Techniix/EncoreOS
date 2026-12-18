/* EncoreOS keyboard support for the virtio-input NDRV (MIT). */
#ifndef ENCORE_KEYBOARD_H
#define ENCORE_KEYBOARD_H
/* code: Linux input key code; value: 1 press, 0 release, 2 repeat */
void KeyEvent(int code, int value);
/* Startup keys from the firmware (/chosen "encoreos,startup-keys"): held
 * from driver start until the first key or button event from the host */
void KeyStartupInit(void);
void KeyStartupRelease(void);
#endif
