#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# sane-rules.sh SANE-SOURCE: the udev rules that give scanners to the group
# "scanner", from SANE's lists of models (doc/descriptions*/*.desc: ":usbid
# VENDOR PRODUCT", ":scsi VENDOR PRODUCT TYPE"). SANE's own tool for it,
# sane-desc, is not run when SANE is cross-compiled, as it is in Buildroot.
# Compared with its output for 1.4.0: the same and, in addition, the models
# that SANE lists as not supported (199), for which makers have drivers.
cat "$1"/doc/descriptions/*.desc "$1"/doc/descriptions-external/*.desc | LC_ALL=C awk '
    BEGIN {
        print "ACTION==\"remove\", GOTO=\"sane_end\""
        print "ENV{DEVTYPE}==\"usb_device\", GOTO=\"sane_usb\""
        print "SUBSYSTEMS==\"scsi\", KERNEL==\"sg[0-9]*\", GOTO=\"sane_scsi\""
        print "GOTO=\"sane_end\""
        give = "MODE=\"0664\", GROUP=\"scanner\", ENV{libsane_matched}=\"yes\""
    }
    # the line without comments; fields are between quotes
    { sub(/;.*/, ""); n = split($0, q, "\"") }
    /^:usbid/ && q[2] ~ /^0x[0-9a-fA-F]+$/ && q[4] ~ /^0x[0-9a-fA-F]+$/ {
        r = sprintf("ATTR{idVendor}==\"%s\", ATTR{idProduct}==\"%s\", %s", tolower(substr(q[2], 3)), tolower(substr(q[4], 3)), give)
        if (!(r in usb)) { usb[r]; u[++nu] = r }
    }
    /^:scsi/ && n >= 7 && q[2] != "ignore" && tolower(q[6]) == "processor" {
        r = sprintf("ATTRS{type}==\"3\", ATTRS{vendor}==\"%s\", ATTRS{model}==\"%s\", %s", q[2], q[4], give)
        if (!(r in scsi)) { scsi[r]; s[++ns] = r }
    }
    END {
        print "LABEL=\"sane_usb\""
        for (i = 1; i <= nu; i++) print u[i]
        # the PC must not put a scanner to sleep: many do not wake up
        print "ENV{libsane_matched}==\"yes\", TEST==\"power/control\", ATTR{power/control}=\"on\""
        print "GOTO=\"sane_end\""
        print "LABEL=\"sane_scsi\""
        print "ATTRS{type}==\"6\", " give
        print "ATTRS{type}==\"3\", ATTRS{vendor}==\"EPSON\", ATTRS{model}==\"SCANNER*\", " give   # "SCANNER GT-7000" and so on
        for (i = 1; i <= ns; i++) print s[i]
        print "LABEL=\"sane_end\""
        if (nu < 500) { print "sane-rules.sh: only " nu + 0 " USB scanners found" > "/dev/stderr"; exit 1 }
    }'
