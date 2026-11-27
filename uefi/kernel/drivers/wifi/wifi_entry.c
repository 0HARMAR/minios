#include "log.h"

extern int wifi_stack_probe_main(const unsigned char *fw, unsigned int len);
extern void minios_log_flush(void);

void wifi_stack_probe(const unsigned char *fw, unsigned int len)
{
    klog("WIFI: stack entry, fw=%u bytes\n", len);
    minios_log_flush();
    wifi_stack_probe_main(fw, len);
    minios_log_flush();
}
