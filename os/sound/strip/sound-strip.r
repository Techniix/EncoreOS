/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EncoreOS Sound Device Control Strip module: resources. The code is the PEF in
 * the data fork; 'cfrg' 0 says so. */
#include "CodeFragments.r"

resource 'cfrg' (0) {
    {
        kPowerPCCFragArch, kIsCompleteCFrag, kNoVersionNum, kNoVersionNum,
        kDefaultStackSize, kNoAppSubFolder,
        kImportLibraryCFrag, kDataForkCFragLocator, kZeroOffset, kCFragGoesToEOF,
        "EncoreOS Sound Device"
    }
};

type 'vers' { hex byte; hex byte; hex byte; hex byte; integer; pstring; pstring; };
resource 'vers' (1) {
    0x01, 0x00, 0x80, 0x00, 0, "1.0", "1.0, EncoreOS Sound Device: where the PC's sound goes and which microphone it uses"
};

/* Finder bundle: owner 'EnSD', file type 'sdev' */
data 'EnSD' (0) { "EncoreOS Sound Device Control Strip module" };
data 'FREF' (128) { $"7364 6576 0000 00" };
data 'BNDL' (128) {
    $"456E 5344 0000 0000"          /* owner EnSD, id 0, one type (count-1 = 0) */
    $"4652 4546 0000 0000 0080"     /* FREF: local 0 -> 128 */
};
