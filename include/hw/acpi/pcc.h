#ifndef ACPI_PCC_INTERFACE_H
#define ACPI_PCC_INTERFACE_H

#include "qom/object.h"
#include "hw/acpi/aml-build.h"
#include "hw/qdev-core.h"

#define TYPE_ACPI_DEV_PCC_IF "acpi-dev-pcc-interface"


typedef struct AcpiDevPccIfClass AcpiDevPccIfClass;
DECLARE_CLASS_CHECKERS(AcpiDevPccIfClass, ACPI_DEV_PCC_IF, TYPE_ACPI_DEV_PCC_IF)
#define ACPI_DEV_PCC_IF(obj) \
     INTERFACE_CHECK(AcpiDevPccIf, (obj), TYPE_ACPI_DEV_PCC_IF)


struct ACPI_Generic_Address {
	int8_t space_id;
	int8_t bit_width;
	int8_t bit_offset;
	int8_t encoded_access_width;
	uint64_t address;
};

struct PcctExtMemSubtable{
	uint8_t subtable_type;
	uint32_t length;
	uint32_t platform_interrupt;
	uint8_t flags;
	uint64_t base_address;
	uint32_t address_length;
    	struct ACPI_Generic_Address doorbell_register;
	uint64_t preserve_mask;
	uint64_t write_mask;
	uint32_t command_latency;
	uint32_t maximum_access_rate;
	uint32_t minimum_turnaround_time;
	struct ACPI_Generic_Address platform_ack_register;
	uint64_t ack_preserve_mask;
	uint64_t ack_set_mask;
	struct ACPI_Generic_Address command_complete_register;
	uint8_t command_complete_check_mask;
	struct ACPI_Generic_Address command_update_register;
	uint64_t command_update_preserve_mask;
	uint64_t command_update_set_mask;
	struct ACPI_Generic_Address error_status_register;
	uint64_t error_status_mask;
};

/* Extended PCC Subspace Shared Memory Region (ACPI 6.2) */     
struct acpi_pcct_ext_pcc_shared_memory {
        uint32_t signature;
        uint32_t flags;
        uint32_t length;
        uint32_t command;
}; 

typedef struct PcctExtMemSubtable PcctExtMemSubtable; 
typedef struct AcpiDevPccIf AcpiDevPccIf;
typedef void (*dev_pcc_fn)(AcpiDevPccIf *adev, GArray * table_data);
typedef void (*dev_ssd_fn)(AcpiDevPccIf *adev, Aml * scope);
typedef PcctExtMemSubtable* (*dev_pcct_ext_mem_subtable_fn)(AcpiDevPccIf *adev, int index);
typedef struct acpi_pcct_ext_pcc_shared_memory PccSharedMemory;

	
/**
 * AcpiDevPccIfClass:
 *
 * build_dev_pcc: adds device specific PCC subtable blob to provided scope
 *
 * Interface is designed for providing generic callback that builds device
 * specific PCC Table.
 */
struct AcpiDevPccIfClass {
    /* <private> */
    InterfaceClass parent_class;

    /* <public> */
    dev_pcc_fn build_dev_pcc;
    dev_ssd_fn build_dev_ssd;
    dev_pcct_ext_mem_subtable_fn get_ext_mem_subtable;
};

static inline dev_pcc_fn get_dev_pcc_func(DeviceState *dev)
{
    if (object_dynamic_cast(OBJECT(dev), TYPE_ACPI_DEV_PCC_IF)) {
        AcpiDevPccIfClass *klass = ACPI_DEV_PCC_IF_GET_CLASS(dev);
        return klass->build_dev_pcc;
    }
    return NULL;
}

static inline void call_dev_pcc_func(DeviceState *dev, GArray *table_data)
{
    dev_pcc_fn fn = get_dev_pcc_func(dev);
    if (fn) {
         fprintf(stderr, "ADAM found dev_pcc_fn and dev = %p\n", dev);
         fn(ACPI_DEV_PCC_IF(dev), table_data);
    }
}

static inline dev_ssd_fn get_dev_ssd_func(DeviceState *dev)
{
    if (object_dynamic_cast(OBJECT(dev), TYPE_ACPI_DEV_PCC_IF)) {
        AcpiDevPccIfClass *klass = ACPI_DEV_PCC_IF_GET_CLASS(dev);
        return klass->build_dev_ssd;
    }
    return NULL;
}

static inline void call_dev_ssd_func(DeviceState *dev, Aml *scope)
{
    dev_ssd_fn fn = get_dev_ssd_func(dev);
    if (fn) {
        fn(ACPI_DEV_PCC_IF(dev), scope);
    }
}

int pcct_build_ext_mem(GArray *table_data, PcctExtMemSubtable *subtable);

#endif
