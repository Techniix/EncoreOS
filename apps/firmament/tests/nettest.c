/*
 * Firmament: a network game keeps every machine's world identical. A host
 * and a player that joins late, both in this process over loopback, both
 * giving commands; their worlds are compared at the end.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../net.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static FwWorld host_w, cli_w;
static FwNet *cli;
static char err[200];

static void *join(void *arg)
{
    (void)arg;
    cli = fwn_join("127.0.0.1", FW_PORT + 7, &cli_w, err, sizeof err);
    return NULL;
}

int main(void)
{
    FwNet *host = fwn_host(FW_PORT + 7, err, sizeof err);
    pthread_t th;
    int joining = 1;
    if (!host) {
        printf("host: %s\n", err);
        return 1;
    }
    fw_generate(&host_w, 99, SZ_SMALL);
    host_w.mode = FW_ASCENSION;
    for (int t = 0; t < 2500; t++) {
        fwn_poll(host, &host_w);
        if (t == 5) {
            FwCommand c = { 0, 0, P_FOLK, 3, 0, 160, 100, 0, 0 };
            fwn_command(host, &host_w, &c);
        }
        if (t == 300)
            pthread_create(&th, NULL, join, NULL);
        fw_tick(&host_w, 2);
        fwn_ticked(host, &host_w);
        fwn_poll(host, &host_w);
        if (joining && t > 300) {
            /* the join finishes while the host keeps polling */
            usleep(1000);
            if (cli || err[0]) {
                pthread_join(th, NULL);
                joining = 0;
                if (!cli) {
                    printf("join: %s\n", err);
                    return 1;
                }
                printf("joined at tick %u as player %d\n", cli_w.tick, fwn_player(cli));
                if (fwn_player(cli) != 1) {
                    printf("wrong player number\n");
                    return 1;
                }
            }
        }
        if (cli) {
            fwn_poll(cli, &cli_w);
            if (t == 600) {
                FwCommand c = { 0, 0, P_GRIM, 3, 0, 120, 90, 0, 0 };
                fwn_command(cli, &cli_w, &c);
            }
            if (t == 900) {
                FwCommand c = { 0, 0, P_METEOR, 1, 0, 150, 100, 0, 0 };
                fwn_command(cli, &cli_w, &c);
            }
            while (cli_w.tick < fwn_allowed(cli)) {
                fw_tick(&cli_w, 3);
                fwn_ticked(cli, &cli_w);
            }
            fwn_poll(cli, &cli_w);
        }
    }
    /* let the player catch up */
    for (int i = 0; i < 200 && cli_w.tick < host_w.tick; i++) {
        fwn_poll(host, &host_w);
        fwn_poll(cli, &cli_w);
        while (cli_w.tick < fwn_allowed(cli))
            fw_tick(&cli_w, 3), fwn_ticked(cli, &cli_w);
        usleep(1000);
    }
    fwn_poll(host, &host_w);
    {
        FwStats a, b;
        fw_stats(&host_w, &a);
        fw_stats(&cli_w, &b);
        printf("host tick %u: %d people, %d villages; player tick %u: %d people, %d villages\n",
               host_w.tick, a.people, a.villages, cli_w.tick, b.people, b.villages);
        printf("%s\n", fwn_status(host));
        if (host_w.tick != cli_w.tick || fw_hash(&host_w) != fw_hash(&cli_w) || strstr(fwn_status(host), "out of step")) {
            printf("DIFFERENT\n");
            return 1;
        }
    }
    printf("identical\n");
    fwn_close(cli);
    fwn_close(host);
    return 0;
}
