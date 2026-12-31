#include "firmware.h"
#include "kstuff_firmwares.h"
#include <stdio.h>
#include <string.h>
#ifdef __PROSPERO__
#include <sys/sysctl.h>
#include <ps5/kernel.h>
#endif

static int table_has(uint32_t key){
    for(unsigned i=0;i<sizeof(kstuff_firmwares)/sizeof(kstuff_firmwares[0]);i++)
        if(kstuff_firmwares[i]==key)return 1;
    return 0;
}
void dpu_detect_firmware(DpuFirmware *out){
    memset(out,0,sizeof(*out));
    snprintf(out->version,sizeof(out->version),"UNKNOWN");
    snprintf(out->source,sizeof(out->source),"UNAVAILABLE");
#ifdef __PROSPERO__
    /* Same read-only kern.version sysctl used by kstuff-ng r0gdb_get_fw_version(). */
    int mib[2]={1,46};uint32_t raw=0;size_t size=sizeof(raw);
    if(sysctl(mib,2,&raw,&size,NULL,0)==0&&size==sizeof(raw)&&raw&&table_has(raw>>16)){
        out->raw=raw;out->kstuff_table=1;
        snprintf(out->source,sizeof(out->source),"KSTUFF-NG TABLE");
    }else{
        /* The SDK service is the fallback when no exact table is available. */
        out->raw=kernel_get_fw_version();
        if(out->raw)snprintf(out->source,sizeof(out->source),"SDK FALLBACK");
    }
    if(out->raw){uint32_t key=out->raw>>16;snprintf(out->version,sizeof(out->version),"%x.%02x",key>>8,key&255);}
#else
    (void)table_has;
#endif
}
