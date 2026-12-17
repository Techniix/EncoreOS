/* EncoreOS keyboard support for the virtio-input NDRV (MIT). */
#ifndef ENCORE_KEYBOARD_H
#define ENCORE_KEYBOARD_H
/* code: Linux input key code; value: 1 press, 0 release, 2 repeat */
void KeyEvent(int code, int value);
#endif
