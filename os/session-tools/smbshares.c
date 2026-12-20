/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * smbshares: a file server's shared folders, for EncoreOS's network shares
 * (host/encored/src/netshares.rs), with libsmb2 (LGPL-2.1).
 *
 *   SMB_USER=name SMB_PASSWORD=secret smbshares SERVER
 *
 * Prints "name TAB comment" for each shared folder people can open (disk
 * shares that are not hidden: no IPC$, printers or names ending in $).
 * The password comes from the environment, never the command line (other
 * programs can read command lines). Exit 0 on success, 2 when the name or
 * password is refused, 3 when the server can't be reached.
 */
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>

/* libsmb2's headers use these types without including them */
#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-raw.h>
#include <smb2/libsmb2-share-enum.h>

int main(int argc, char **argv)
{
    if (argc != 2 || !argv[1][0] || argv[1][0] == '-') {
        fprintf(stderr, "usage: SMB_USER=... SMB_PASSWORD=... smbshares SERVER\n");
        return 1;
    }
    const char *user = getenv("SMB_USER"), *pass = getenv("SMB_PASSWORD");
    struct smb2_context *smb2 = smb2_init_context();
    if (!smb2) return 3;
    smb2_set_timeout(smb2, 10);
    smb2_set_security_mode(smb2, SMB2_NEGOTIATE_SIGNING_ENABLED);
    if (user && *user) {
        smb2_set_user(smb2, user);
        smb2_set_password(smb2, pass ? pass : "");
    } else {
        smb2_set_user(smb2, "guest");
        smb2_set_password(smb2, "");
    }
    if (smb2_connect_share(smb2, argv[1], "IPC$", NULL) < 0) {
        const char *err = smb2_get_error(smb2);
        fprintf(stderr, "smbshares: %s\n", err);
        smb2_destroy_context(smb2);
        /* a refused logon, as opposed to a server that isn't there */
        return err && (strstr(err, "LOGON_FAILURE") || strstr(err, "ACCESS_DENIED") ||
                       strstr(err, "Authentication")) ? 2 : 3;
    }
    struct smb2_share_enum_reply *rep = smb2_share_enum_sync(smb2, SMB2_SHARE_INFO_1);
    if (!rep) {
        fprintf(stderr, "smbshares: %s\n", smb2_get_error(smb2));
        smb2_disconnect_share(smb2);
        smb2_destroy_context(smb2);
        return 3;
    }
    for (uint32_t i = 0; i < rep->entries_read; i++) {
        const char *name = rep->share_info.info_1[i].netname;
        const char *remark = rep->share_info.info_1[i].remark;
        uint32_t type = rep->share_info.info_1[i].type;
        size_t n = name ? strlen(name) : 0;
        if (!n || (type & 3) != SMB2_SHARE_TYPE_DISKTREE || (type & SMB2_SHARE_TYPE_HIDDEN) || name[n - 1] == '$')
            continue;
        printf("%s\t%s\n", name, remark ? remark : "");
    }
    smb2_free_data(smb2, rep);
    smb2_disconnect_share(smb2);
    smb2_destroy_context(smb2);
    return 0;
}
