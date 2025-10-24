#include "qemu/osdep.h"
#include "qemu/module.h"
#include "qemu/range.h"
#include "hw/hw.h"
#include "qom/object.h"
#include "hw/qdev-core.h"
#include "net/net.h"
#include "stdio.h"
#include "qemu/units.h"
#include "hw/acpi/aml-build.h"
#include "hw/acpi/pcc.h"
#include "hw/platform-bus.h"
#include "hw/arm/mctp-pcc.h"


static int pcct_index=0;



static void build_pcct_address_structure(GArray *table_data, struct ACPI_Generic_Address *addr)
{
        build_append_int_noprefix(table_data, addr->space_id, 1);
        build_append_int_noprefix(table_data, addr->bit_width, 1);
        build_append_int_noprefix(table_data, addr->bit_offset, 1);
        build_append_int_noprefix(table_data, addr->encoded_access_width,1);
        build_append_int_noprefix(table_data, addr->address,8);
}

//Build a Platform Communication Channel Table
//returns the index of the new entry
int pcct_build_ext_mem(GArray *table_data, PcctExtMemSubtable *subtable)
{
	build_append_int_noprefix(table_data, subtable->subtable_type, 1);
	build_append_int_noprefix(table_data, subtable->length, 1);
	build_append_int_noprefix(table_data, subtable->platform_interrupt, 4);
	build_append_int_noprefix(table_data, subtable->flags, 1);
	build_append_int_noprefix(table_data, 00, 1);  //reserved
	build_append_int_noprefix(table_data, subtable->base_address, 8);
	build_append_int_noprefix(table_data, subtable->address_length, 4);
	build_pcct_address_structure(table_data,   &subtable->doorbell_register);

	build_append_int_noprefix(table_data, 0000000000000000, 8);  //Preserve Mask
	build_append_int_noprefix(table_data, 0x0000000052C00000, 8); // Write Mask
	build_append_int_noprefix(table_data, 0x000003E8, 4); //Command Latency
	build_append_int_noprefix(table_data, 0, 4);  //Maximum Turnaround Time
	build_append_int_noprefix(table_data, 0x00002710,4);  //Minimum Turnaround time

	build_pcct_address_structure(table_data, &subtable->platform_ack_register);

	build_append_int_noprefix(table_data, 0x0000000000000000, 8);  //ACK Preserve Mask
	build_append_int_noprefix(table_data, 0x0000000000010001, 8);  //ACK Set Mask
	build_append_int_noprefix(table_data, 0x0000000000000000, 8);  //Reserved
	build_pcct_address_structure(table_data, &subtable->command_complete_register);

	build_append_int_noprefix(table_data, 0x0000000000000001, 8);   //Command Complete Check Mask
	build_pcct_address_structure(table_data, &subtable->command_update_register);

	build_append_int_noprefix(table_data, 0x00000000FFFFFFFE, 8);  // Command Update Preserve Mask
	build_append_int_noprefix(table_data, 0x0000000000000000, 8);  //  Command Update Set Mask

	build_pcct_address_structure(table_data, &subtable->error_status_register);
	build_append_int_noprefix(table_data, 0x0000000000000004, 8);  //Error Status Mask
	pcct_index++;
	return pcct_index;
}


