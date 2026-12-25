#ifndef ZX_FUSION_ACPI_H
#define ZX_FUSION_ACPI_H

int acpi_init(unsigned long long rsdp_address);
int acpi_hpet_base(unsigned long long *base);
int acpi_poweroff(void);
int acpi_reboot(void);

#endif
