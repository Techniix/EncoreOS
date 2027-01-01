# To try on real PCs

What is built and tested as far as an emulated PC allows, and now needs a
real one. Moved here from `docs/PROJECT.md` on 2027-01-01 so that it can be
gone through in one sitting. Tick a line with the date and the PC; whatever
goes wrong becomes an item in `docs/PROJECT.md`.

**If something does not work:** put a USB stick in, open the *EncoreOS*
control panel, *Startup*, and click *Save a Report to a USB Stick*. The file
has what is needed to look into it.

## 1. Ten minutes on any PC, started from the USB stick

- [ ] It starts, the chime plays once and no louder than Mac OS's own sounds
- [ ] Wi-Fi: the Control Strip lists networks; join one; a page opens
- [ ] Wired network: a page opens with the cable in
- [ ] The display is at its own resolution; EncoreOS Display offers the
      monitor's others; after a change the pointer reaches every edge
      (reported 2026-12-19, since mended)
- [ ] Volume keys; the power button asks as on a Mac; Sleep, and waking up
- [ ] A USB stick put in appears on the desktop, and goes when it is pulled
- [ ] *Set the clock over the Internet* off in the EncoreOS control panel, a
      time set by hand in Date & Time: it is still right after a restart
      (did nothing before 2027-01-01)

## 2. Laptops

- [ ] Touchpad: moves, taps, scrolls with two fingers (Acer Nitro 5: dead
      with the images of 2026-12-19; the missing drivers are in since)
- [ ] Brightness keys and the Brightness module of the Control Strip
- [ ] Battery module; closing the lid sleeps
- [ ] NTFS disks of a Windows with Fast Startup on: readable, not writable

## 3. External monitors

- [ ] The Brightness module sets a monitor's own brightness (DDC/CI, new
      2027-01-01). It may take a minute to notice a monitor plugged in later.
      Some monitors have "DDC/CI" in their menu, which must be on
- [ ] Brightness keys of a keyboard do the same
- [ ] High-resolution panel at 150 % and 200 % "Size of items": Linux apps
      sharp, Mac programs scaled

## 4. Bluetooth and controllers

- [ ] Pair a keyboard, a mouse, headphones
- [ ] DualSense, Switch Pro and 8BitDo pads, by cable and Bluetooth: named in
      Game Controllers, rumble, "Mac OS only"
- [ ] A commercial InputSprocket game with one of them

## 5. Linux apps

- [ ] Setting up from nothing in the image: how long the first set-up takes
- [ ] An app from Flathub: opens, Open and Save dialogs, a file on a USB stick
- [ ] Microphone: record something in a Linux app; a red microphone appears
  beside the headphones in the Control Strip, its menu names the app, and
  "Off" under Microphone Level silences it. The same with a webcam, and with
  a Bluetooth headset.
- [ ] Linux App Settings: an app without "Play sound" is silent, one without
      "Use cameras" sees none
- [ ] Video and sound in Firefox

## 6. With the hardware at hand

- [ ] Wi-Fi cards, one of a family: MediaTek MT7922, MT7925; Intel AX, BE200;
      Qualcomm WCN785x; Realtek rtw89
- [ ] A network with a sign-in page (a hotel's, a phone's hotspot)
- [ ] The same printer from a Linux app (File, Print), and a page from Mac
  OS to an AirPrint printer: neither could work before 2027-01-01.
- [ ] Backstage: every part has its name and driver, the Overview marks
  nothing that works, temperatures and fans are believable. Copy Everything
  makes a good report of what is wrong.
- [ ] A laptop's keys for the keyboard light and for the microphone.
- [ ] A printer: USB, AirPrint
- [ ] A disc drive: a data disc, burning, an audio CD (no analogue sound)
- [ ] A serial adapter with a modem or a Palm cradle
- [ ] USB devices that have Mac OS 9 drivers: MIDI, scanners, dongles
- [ ] PCI cards in a slot or a Thunderbolt box: FireWire, SCSI, sound
- [ ] An update from one preview to the next on an installed PC
