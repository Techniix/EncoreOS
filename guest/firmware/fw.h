/* EncoreOS firmware: shared declarations.
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

#define LOG_ADDR 0x00d00000u
#define LOG_SIZE 0x00010000u

void fw_log(const char *fmt, ...);

/* pci.c */
struct pci_bar { uint32_t addr, size; uint8_t io, mem64, prefetch, reg; };
struct pci_fn {
    uint8_t devfn;
    uint16_t vendor, device;
    uint32_t class_rev;
    uint8_t irq_pin;
    int nbars;
    struct pci_bar bar[6];
};
int pci_scan(struct pci_fn *fns, int max);
