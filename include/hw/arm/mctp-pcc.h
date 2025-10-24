/*
 * Copyright (c) 2025 Ampere Computing.
 *
 * MCTP PCC definitions  
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#ifndef MCTP_PCC_H
#define MCTP_PCC_H

#include "hw/acpi/pcc.h"
#include "qemu/timer.h"

#define TYPE_MCTP_PCC "mctp-pcc"

#define MCTP_PCC_MEM_SIZE 0x00000400
#define OUTBOX_BASE 0x0a008000
#define INBOX_BASE OUTBOX_BASE + MCTP_PCC_MEM_SIZE
#define DOORBELL_OFFSET 0
#define COMMAND_COMPLETE_OFFSET (DOORBELL_OFFSET + sizeof(uint64_t))
#define PLATFORM_ACK_OFFSET     (COMMAND_COMPLETE_OFFSET + sizeof(uint64_t))
#define COMMAND_UPDATE_OFFSET   (PLATFORM_ACK_OFFSET + sizeof(uint64_t))
#define ERROR_STATUS_OFFSET     (COMMAND_UPDATE_OFFSET + sizeof(uint64_t))
#define BUFFER_OFFSET           (ERROR_STATUS_OFFSET + sizeof(uint64_t))
#define ADDRESS_LENGTH          (MCTP_PCC_MEM_SIZE - BUFFER_OFFSET)


struct pcc_ext_registers {
    uint64_t doorbell;
    uint64_t command_complete;
    uint64_t platform_ack;
    uint64_t command_update;
    uint64_t error_status;
};

struct pcc_ext {
	uint8_t buffer[MCTP_PCC_MEM_SIZE];
};


struct MctpPccState {
    SysBusDevice parent_obj;
    MemoryRegion mmio;
    struct pcc_ext outbox;
    struct pcc_ext inbox;
    PcctExtMemSubtable outbox_subtable;
    PcctExtMemSubtable inbox_subtable;
    int outbox_index;
    int inbox_index;
    qemu_irq irq[2];
    QEMUTimer *timer;
    int notify_on_complete;
    int inotify_fd;
};

struct mctp_hdr {
        uint8_t      version;
        uint8_t      dest;
        uint8_t      src;
        uint8_t      flags_seq_tag;
};


typedef struct MctpPccState MctpPccState;

uint64_t mctp_pcc_mailbox_read(void *opaque, hwaddr offset,
                                    unsigned size);

void mctp_pcc_mailbox_write(void *opaque, hwaddr offset,
                                 uint64_t val, unsigned size);



#endif

