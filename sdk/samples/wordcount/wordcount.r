/* Word Count's resources (Rez): its version for Get Info, and its texts. */
#include "MacTypes.r"

resource 'vers' (1) {
    0x01, 0x00, release, 0x00, 0 /* US */,
    "1.0",
    "1.0, an EncoreOS native application"
};

resource 'STR#' (128, "Texts") {
    {
        "Drop text files on Word Count's icon,",
        "or choose Word Count to open them with.",
        "Could not read it (error %d)."
    }
};
