#include <stdio.h>
#include <stdlib.h>
#include "qemu/osdep.h"
#include "qemu/module.h"
#include "qemu/range.h"
#include "hw/hw.h"
#include "qom/object.h"
#include "hw/qdev-core.h"
#include "net/net.h"
#include "qemu/units.h"
#include "hw/acpi/aml-build.h"
#include "hw/acpi/pcc.h"
#include "hw/platform-bus.h"
#include "hw/arm/mctp-pcc.h"
#include "hw/irq.h"
#include "hw/intc/arm_gic_common.h"
#include "trace.h"
#include <errno.h>
#include <sys/inotify.h>

const char in_dir[] = "/tmp/pcc/in";
char read_buffer[8000];

char inotify_buf[4096]
               __attribute__ ((aligned(__alignof__(struct inotify_event))));


static void mctp_pcc_build_pcc(AcpiDevPccIf *adev, GArray *table_data )
{
	trace_mctp_pcc_build_pcc(adev, table_data);
	MctpPccState * s = (MctpPccState *)adev;
	s->outbox_index = 0;
	pcct_build_ext_mem(table_data, &s->outbox_subtable);
	s->inbox_index = 1;
	pcct_build_ext_mem(table_data, &s->inbox_subtable);
}

static void pcc_timer_callback(void *opaque) {
       /*call the irq here */
       MctpPccState * s = opaque;
       const struct inotify_event *event;
       if (s->notify_on_complete)
       {
	   s->notify_on_complete--;
           qemu_irq_raise(s->irq[0]);
           timer_mod(s->timer, 100);
	   return;
       }

	int len = read(s->inotify_fd, inotify_buf,  sizeof(inotify_buf));
	if (len <= 0){
		timer_mod(s->timer, 100);
		return;
	}
        event = (const struct inotify_event *) inotify_buf;

	//TODO check flags before writing.
	int indir_fd = open(in_dir, O_DIRECTORY);
	if (indir_fd < 0){
		perror("opening in_dir failed");
		return;
	}
	int infile_fd = openat(indir_fd, event->name, 0, O_RDONLY);
	        if (infile_fd == -1){
                 perror(__func__);
                 return;
        }
	close(indir_fd);
        uint8_t * shared_buffer = &s->inbox.buffer[BUFFER_OFFSET];

	int rc = read(infile_fd, read_buffer, sizeof(read_buffer));
        for (int i = 0; i < rc; i++){
		shared_buffer[i] = read_buffer[i];
        }
	close(infile_fd);
	//TODO make IRQ a member of mbox
        qemu_irq_raise(s->irq[1]);

}

static void pcc_set_flag(struct pcc_ext *mbox, int offset,uint64_t val){
    uint64_t * base = (uint64_t *)&mbox->buffer[offset];
    *base = val;
}

static PcctExtMemSubtable* mctp_pcct_ext_mem_subtable_fn(AcpiDevPccIf *adev, int index)
{
	MctpPccState * s = (MctpPccState *)adev;
	if (index == 1)
		return &s->outbox_subtable;
	else
		return &s->inbox_subtable;
}

static void mctp_pcc_build_ssd(AcpiDevPccIf *adev, Aml * scope)
{
    MctpPccState * s = (MctpPccState *)adev;
    int vender_defined_type = 0xC0;

    Aml *mctp_dev = aml_device("MCTP");
    Aml *soc0_dev = aml_device("SOC0");
    Aml *crs = aml_method("_CRS", 0, 0);

    Aml * field = aml_field("SHOB", AML_DWORD_ACC, AML_NOLOCK, AML_PRESERVE);

    aml_append(soc0_dev, aml_name_decl("SHBA",  aml_int(0x1FFEE000)));
    aml_append(soc0_dev, aml_name_decl("_HID", aml_string("PLA0001")));
    aml_append(soc0_dev, aml_name_decl("_STR",  aml_string("AC04 Socket")));

    aml_append(soc0_dev,
               aml_operation_region("SHOB", AML_SYSTEM_MEMORY,
                                    aml_name("SHBA"), 0x5A));
    aml_append(field, aml_named_field("MCP0", s->outbox_index));
    aml_append(field, aml_named_field("MCP1", s->inbox_index));
    aml_append(soc0_dev, field);

    aml_append(mctp_dev, aml_name_decl("_HID", aml_string("DMT0001")));
    aml_append(mctp_dev, aml_name_decl("_UID", aml_int(0x0)));
    //TODO this used to be a reference to the SOC UID, but it is not set.
    //     it can be built this way once there is a UID to reference
    //Aml *uid = aml_method("_UID", 0, 0);
    //aml_append(uid,aml_return(aml_name("^^UID")));
    //aml_append(mctp_dev, uid);

    Aml *rbuf = aml_resource_template();
    aml_append(rbuf,
	       aml_dword_space(
		    vender_defined_type,
		    AML_RESOURCE_CONSUMER,
		    AML_POS_DECODE,   //AmlDecode dec,
		    AML_MIN_FIXED,    //AmlMinFixed min_fixed,
		    AML_MAX_FIXED,    //AmlMaxFixed max_fixed,
		    0x0,              //AML_ENTIRE_RANGE,
		    0,	              //uint32_t addr_gran,
		    0x00000000,	      //uint32_t addr_min,
				      //The offset of the outbox PCCT entry
		    0x00000000,	      //uint32_t addr_max,
		    0x0,	      //uint32_t addr_trans,
		    0x1, 0x0, 0x0, NULL));             // range_len);

    aml_append(rbuf,
	       aml_dword_space(
		    vender_defined_type,
		    AML_RESOURCE_CONSUMER,
		    AML_POS_DECODE,   //AmlDecode dec,
		    AML_MIN_FIXED,    //AmlMinFixed min_fixed,
		    AML_MAX_FIXED,    //AmlMaxFixed max_fixed,
		    0x0,              //AML_ENTIRE_RANGE,
		    0,	              //uint32_t addr_gran,
		    0x00000001,	      //uint32_t addr_min,
				      //The offset of the inbox PCCT entry
		    0x00000001,	      //uint32_t addr_max,
		    0x0,	      //uint32_t addr_trans,
		    0x1,0x0,0x0, NULL));            //range_len

    aml_append(mctp_dev, aml_name_decl("RBUF",  rbuf));

    aml_append(crs,aml_return(aml_name("RBUF")));

    aml_append(mctp_dev,  crs) ;
    aml_append(soc0_dev, mctp_dev);
    aml_append(scope, soc0_dev);
}

uint64_t mctp_pcc_mailbox_read(void *opaque, hwaddr offset,
                               unsigned size)
{
    trace_mctp_pcc_mailbox_read(opaque, offset, size);

    MctpPccState * s = opaque;
    struct pcc_ext *mbox;

    //TODO get proper error code
    if (offset > MCTP_PCC_MEM_SIZE * 2 )
	    return -1;

    if (offset < MCTP_PCC_MEM_SIZE){
	mbox =  &s->outbox;
    } else {
	mbox =  &s->inbox;
	offset -= MCTP_PCC_MEM_SIZE;
    }

    uint64_t * base = (uint64_t *) &mbox->buffer[offset];

    return *base;
}

static void dump_buffer(struct pcc_ext *mbox)
{
#if 0
    PccSharedMemory *pcc_header = (PccSharedMemory *)&mbox->buffer[BUFFER_OFFSET];
    fprintf(stderr, "mbox address = %p\n", mbox);
    fprintf(stderr, "        first value in the buffer is %lx\n", (uint64_t)mbox->buffer[BUFFER_OFFSET]);
    fprintf(stderr, "        first 32bit in the buffer is %x\n",  (uint32_t)mbox->buffer[BUFFER_OFFSET]);
    fprintf(stderr, "message buffer signatureis %x\n", pcc_header->signature);
    fprintf(stderr, "message buffer  length is %d\n", pcc_header->length);
    fprintf(stderr, "        message length byte =  is %d\n", mbox->buffer[BUFFER_OFFSET + 8]);
    fprintf(stderr, "message buffer command %x\n", pcc_header->command);
    fprintf(stderr, "buffer contents\n");

    for (int i = BUFFER_OFFSET; i < BUFFER_OFFSET + 256;  i++)
    {
        if (i % 8 == 0 ) fprintf(stderr, "\n %04d:", i);
        fprintf(stderr, "%2x ", mbox->buffer[i]);
    }
#endif
}

static void pcc_check_and_notify(MctpPccState * state, struct pcc_ext *mbox)
{
	PccSharedMemory * header = (PccSharedMemory *)mbox->buffer;
	bool notify_on_completion = header->flags | 0x1;
	if (notify_on_completion)
	{
	    state->notify_on_complete++;
	    timer_mod(state->timer, 100);
	}
}

static void pcc_save_message(MctpPccState * state ,struct pcc_ext *mbox)
{
	time_t rawtime;
	struct tm * timeinfo;
	char buffer[16];
	char file_name[255];
	time (&rawtime);
	timeinfo = localtime (&rawtime);
	strftime (buffer,16,"%G%m%d%H%M%S",timeinfo);
	sprintf(file_name, "/tmp/pcc/out/pcc-%s", buffer);
	PccSharedMemory * header = (PccSharedMemory *)&mbox->buffer[BUFFER_OFFSET];
	//header length field does not include the signature, flags, or length
	//values from the header.
	int length = header->length + sizeof(PccSharedMemory) - 4;
	int fd;
	fd = creat(file_name, S_IWUSR);
	if (fd < 0) {
		perror(__func__);
		return;
	}
	int written = write(fd, &mbox->buffer[BUFFER_OFFSET],length);
	if (written != length) {
		perror(__func__);
	}
	close(fd);
}

static void handle_outbox_doorbell(MctpPccState * state, struct pcc_ext *mbox)
{
    uint64_t * base = (uint64_t *)&mbox->buffer[PLATFORM_ACK_OFFSET];
    *base = 0;
    base = (uint64_t *)&mbox->buffer[COMMAND_COMPLETE_OFFSET];
    *base = 1;
    pcc_set_flag(mbox, DOORBELL_OFFSET, 0x0000000000011111);
    pcc_save_message(state, mbox);
    pcc_check_and_notify(state, mbox);
    dump_buffer(mbox);
}

static void handle_inbox_doorbell(MctpPccState * state, struct pcc_ext *mbox)
{
}

void mctp_pcc_mailbox_write(void *opaque, hwaddr offset,
                                 uint64_t val, unsigned size)
{
    trace_mctp_pcc_mailbox_write(opaque, offset, val, size);

    MctpPccState * s = opaque;
    struct pcc_ext *mbox;

    if (offset > MCTP_PCC_MEM_SIZE * 2 )
        return;
    if (offset < MCTP_PCC_MEM_SIZE){
	mbox = &s->outbox;
    } else {
	mbox = &s->inbox;
	offset -= MCTP_PCC_MEM_SIZE;
    }

    if (offset > ADDRESS_LENGTH * 2)
	    return;
    uint64_t * base = (uint64_t *)&mbox->buffer[offset];
    *base = val;
    switch (offset) {
	case DOORBELL_OFFSET:
	    if (mbox == &s->outbox)
		handle_outbox_doorbell(s, mbox);
	    else
		handle_inbox_doorbell(s, mbox);
	    break;
        case COMMAND_COMPLETE_OFFSET:
            break;
        case PLATFORM_ACK_OFFSET:
            pcc_set_flag(mbox, PLATFORM_ACK_OFFSET, 0x00000000000000000);
	    if (mbox == &s->outbox){
	            qemu_irq_lower(s->irq[0]);
	    }else{
		    qemu_irq_lower(s->irq[1]);
	    }
	    break;
        case COMMAND_UPDATE_OFFSET:
            break;
        case ERROR_STATUS_OFFSET:
            break;
	default: //write to the buffer
    };
    //TODO deal with sizes other than 8
}

/* ------------------------------------------------------------------------- */
/* MemoryRegionOps structure – tells QEMU which callbacks to use */

static const MemoryRegionOps mctp_pcc_mailbox_ops = {
    .read  = mctp_pcc_mailbox_read,
    .write = mctp_pcc_mailbox_write,
    .endianness = DEVICE_NATIVE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 8,
    },
    .impl = {
        .min_access_size = 8, /* This is a must to enable quadword 64bit reads/writes */
        .max_access_size = 8,
        .unaligned = false,
    }
};

OBJECT_DECLARE_SIMPLE_TYPE(MctpPccState, MCTP_PCC)

int outbox_irq = 80 + GIC_INTERNAL;// + 32;
int inbox_irq = 81 + GIC_INTERNAL;

static void mctp_pcc_realize(DeviceState *dev, Error **errp)
{
	struct MctpPccState  *s = MCTP_PCC(dev);
	SysBusDevice *sbd = SYS_BUS_DEVICE(dev);

	memory_region_init_io(&s->mmio, OBJECT(s), &mctp_pcc_mailbox_ops, s, "mctp_pcc_inbox-mmio", 0x8000);
        sysbus_init_mmio(sbd, &s->mmio);
        sysbus_init_irq(sbd, &s->irq[0]);
        sysbus_init_irq(sbd, &s->irq[1]);

	s->timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, pcc_timer_callback, s);

	PcctExtMemSubtable outbox_subtable = {
		subtable_type: 3,
		length: 0xA4,
		platform_interrupt: outbox_irq,
		flags: 00,
		base_address: OUTBOX_BASE + BUFFER_OFFSET,
		address_length: ADDRESS_LENGTH,
		doorbell_register: {
			space_id: 00,
			bit_width : 0x20,
			bit_offset : 00,
			encoded_access_width : 03,
			address : OUTBOX_BASE + DOORBELL_OFFSET,
		},
		preserve_mask : 0x0000000000000000,
		write_mask : 0x0000000052C00000,
		command_latency : 0x000003E8,
		maximum_access_rate : 00000000,
		minimum_turnaround_time : 0x00002710,
		platform_ack_register: {
			space_id: 00,
			bit_width : 0x20,
			bit_offset : 00,
			encoded_access_width : 03,
			address :  OUTBOX_BASE + PLATFORM_ACK_OFFSET,
		},
		ack_preserve_mask : 0x0000000000000000,
		ack_set_mask : 0x0000000000010001,
		command_complete_register: {
			space_id: 00,
			bit_width : 0x20,
			bit_offset : 00,
			encoded_access_width : 03,
			address : OUTBOX_BASE + COMMAND_COMPLETE_OFFSET,
		},
		command_complete_check_mask: 0x0000000000000001,
		command_update_register: {
			space_id: 00,
			bit_width : 0x20,
			bit_offset : 00,
			encoded_access_width : 03,
			address : OUTBOX_BASE + COMMAND_UPDATE_OFFSET,
		},
		command_update_preserve_mask: 0x00000000FFFFFFFE,
		command_update_set_mask : 0x0000000000000000,
		error_status_register: {
			space_id: 00,
			bit_width: 0x20,
			bit_offset: 00,
			encoded_access_width : 03,
			address : OUTBOX_BASE + ERROR_STATUS_OFFSET,
		},
		error_status_mask : 0x0000000000000004
	};

	PcctExtMemSubtable inbox_subtable = {
		subtable_type: 4,
		length: 0xA4,
		platform_interrupt: inbox_irq,
		flags: 00,
		base_address: INBOX_BASE + BUFFER_OFFSET,
		address_length: ADDRESS_LENGTH,
		doorbell_register: {
			space_id: 00,
			bit_width : 0x20,
			bit_offset : 00,
			encoded_access_width : 03,
			address : INBOX_BASE + DOORBELL_OFFSET,
		},
		preserve_mask : 0x0000000000000000,
		write_mask : 0x0000000052C00000,
		command_latency : 0x000003E8,
		maximum_access_rate : 00000000,
		minimum_turnaround_time : 0x00002710,
		platform_ack_register: {
			space_id: 00,
			bit_width : 0x20,
			bit_offset : 00,
			encoded_access_width : 03,
			address : INBOX_BASE + PLATFORM_ACK_OFFSET,
		},
		ack_preserve_mask : 0x0000000000000000,
		ack_set_mask : 0x0000000000010001,
		command_complete_register: {
			space_id: 00,
			bit_width : 0x20,
			bit_offset : 00,
			encoded_access_width : 03,
			address : INBOX_BASE + COMMAND_COMPLETE_OFFSET,
		},
		command_complete_check_mask: 0x0000000000000001,
		command_update_register: {
			space_id: 00,
			bit_width : 0x20,
			bit_offset : 00,
			encoded_access_width : 03,
			address : INBOX_BASE + COMMAND_UPDATE_OFFSET,
		},
		command_update_preserve_mask: 0x00000000FFFFFFFE,
		command_update_set_mask : 0x0000000000000000,
		error_status_register: {
			space_id: 00,
			bit_width: 0x20,
			bit_offset: 00,
			encoded_access_width : 03,
			address : INBOX_BASE + ERROR_STATUS_OFFSET,
		},
		error_status_mask : 0x0000000000000004
	};

	memcpy(&s->outbox_subtable, &outbox_subtable, sizeof(outbox_subtable));
	memcpy(&s->inbox_subtable, &inbox_subtable, sizeof(inbox_subtable));

//initialize flags
	pcc_set_flag(&s->outbox, DOORBELL_OFFSET, 0);
	pcc_set_flag(&s->outbox, COMMAND_COMPLETE_OFFSET, 1);
	pcc_set_flag(&s->outbox, PLATFORM_ACK_OFFSET, 0x0);
	pcc_set_flag(&s->outbox, COMMAND_UPDATE_OFFSET, 1);
	pcc_set_flag(&s->outbox, ERROR_STATUS_OFFSET, 0);

	pcc_set_flag(&s->inbox, DOORBELL_OFFSET, 0);
	pcc_set_flag(&s->inbox, COMMAND_COMPLETE_OFFSET, 0);
	pcc_set_flag(&s->inbox, PLATFORM_ACK_OFFSET, 0xffff);
	pcc_set_flag(&s->inbox, COMMAND_UPDATE_OFFSET, 0);
	pcc_set_flag(&s->inbox, ERROR_STATUS_OFFSET, 0);


//  Start tracking the inbox subdirectory to see if there are any incoming messages.

	s->inotify_fd =  inotify_init1(IN_NONBLOCK);
	int watchd = inotify_add_watch(s->inotify_fd, in_dir, IN_CLOSE_WRITE);
	if (watchd == -1){
		perror(__func__);
		exit(1);
	}
}

static void mctp_pcc_class_init(ObjectClass *class, const void *data)
{
	trace_mctp_pcc_class_init(class, data);
	AcpiDevPccIfClass *adevc = ACPI_DEV_PCC_IF_CLASS(class);
	DeviceClass *dc = DEVICE_CLASS(class);
	dc->realize = mctp_pcc_realize;
	adevc->build_dev_pcc = mctp_pcc_build_pcc;
	adevc->build_dev_ssd = mctp_pcc_build_ssd;
	adevc->get_ext_mem_subtable = mctp_pcct_ext_mem_subtable_fn;
}


static void mctp_pcc_instance_init(Object *obj)
{
}

static const TypeInfo mctp_pcc_info = {
    .name = TYPE_MCTP_PCC,
    .instance_size = sizeof(struct MctpPccState),
    .parent = TYPE_SYS_BUS_DEVICE,
    .class_init = mctp_pcc_class_init,
    .instance_init = mctp_pcc_instance_init,
    .interfaces = (InterfaceInfo[]) {
        {
	     TYPE_ACPI_DEV_PCC_IF,
	}
    },
};

static void mctp_pcc_register_types(void)
{
    type_register_static(&mctp_pcc_info);
}

type_init(mctp_pcc_register_types)

