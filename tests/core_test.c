#include "dpu.h"
#include "sha256.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void write_text(const char *path,const char *value){
    FILE *f=fopen(path,"wb");assert(f);assert(fwrite(value,1,strlen(value),f)==strlen(value));assert(fclose(f)==0);
}
static void read_text(const char *path,char *buffer,size_t size){
    FILE *f=fopen(path,"rb");assert(f);size_t n=fread(buffer,1,size-1,f);buffer[n]=0;assert(fclose(f)==0);
}
static void make_sflash(const char *path){
    FILE *f=fopen(path,"wb");assert(f);
    unsigned char block[4096];
    for(int chunk=0;chunk<512;chunk++){
        for(size_t i=0;i<sizeof(block);i++)block[i]=(unsigned char)(chunk+i);
        assert(fwrite(block,1,sizeof(block),f)==sizeof(block));
    }
    assert(fclose(f)==0);
}
int main(void){
    DpuSha256 sha;char hash[65];dpu_sha256_init(&sha);dpu_sha256_update(&sha,"abc",3);dpu_sha256_final(&sha,hash);
    assert(strcmp(hash,"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")==0);
    char block[1000];memset(block,'a',sizeof(block));dpu_sha256_init(&sha);
    for(int i=0;i<1000;i++)dpu_sha256_update(&sha,block,sizeof(block));
    dpu_sha256_final(&sha,hash);
    assert(strcmp(hash,"cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0")==0);
    assert(dpu_select_storage(10)==0);
    DpuDevice devices[DPU_DEVICE_COUNT];dpu_discover(devices);assert(devices[10].mounted);
    write_text(DPU_SYSTEM_SETTINGS "/sysreg.0","original pairing artifact");
    write_text(DPU_DATA_DIR "/ddd_dump_cert.bin","certificate bytes");
    make_sflash(DPU_SFLASH_DEVICE);
    DpuArchive archive;char detail[384];
    assert(dpu_backup(&archive,detail,sizeof(detail))==0);assert(archive.count==4);
    assert(dpu_verify(&archive,detail,sizeof(detail))==0);
    char filename[384];snprintf(filename,sizeof(filename),"%s/sysreg.0",archive.folder);
    write_text(filename,"tampered");
    assert(dpu_verify(&archive,detail,sizeof(detail))!=0);
    assert(dpu_backup(&archive,detail,sizeof(detail))==0);
    snprintf(filename,sizeof(filename),"%s/sflash0-b.bin",archive.folder);
    FILE *flash_copy=fopen(filename,"r+b");assert(flash_copy);
    assert(fputc(42,flash_copy)!=EOF);assert(fclose(flash_copy)==0);
    assert(dpu_verify(&archive,detail,sizeof(detail))!=0);
    assert(dpu_backup(&archive,detail,sizeof(detail))==0);
    char source_hash[65],saved_hash[65];uint64_t source_size,saved_size;
    assert(dpu_verify(&archive,detail,sizeof(detail))==0);
    dpu_sha256_init(&sha);
    FILE *flash=fopen(DPU_SFLASH_DEVICE,"rb");assert(flash);
    unsigned char bytes[4096];size_t n;
    while((n=fread(bytes,1,sizeof(bytes),flash))>0)dpu_sha256_update(&sha,bytes,n);
    source_size=(uint64_t)ftell(flash);assert(fclose(flash)==0);
    dpu_sha256_final(&sha,source_hash);assert(source_size==2u*1024u*1024u);
    snprintf(filename,sizeof(filename),"%s/sflash0-a.bin",archive.folder);
    flash=fopen(filename,"rb");assert(flash);dpu_sha256_init(&sha);
    while((n=fread(bytes,1,sizeof(bytes),flash))>0)dpu_sha256_update(&sha,bytes,n);
    saved_size=(uint64_t)ftell(flash);assert(fclose(flash)==0);
    dpu_sha256_final(&sha,saved_hash);assert(saved_size==source_size&&strcmp(saved_hash,source_hash)==0);
    write_text(DPU_SYSTEM_SETTINGS "/sysreg.0","changed console file");
    assert(dpu_restore(&archive,detail,sizeof(detail))==0);
    assert(strstr(detail,"SFlash was not written")!=NULL);
    char result[80];read_text(DPU_SYSTEM_SETTINGS "/sysreg.0",result,sizeof(result));
    assert(strcmp(result,"original pairing artifact")==0);
    assert(unlink(DPU_SFLASH_DEVICE)==0);
    assert(dpu_backup(&archive,detail,sizeof(detail))==0&&archive.count==2);
    assert(dpu_verify(&archive,detail,sizeof(detail))==0);
    assert(strstr(detail,"SFlash is absent")!=NULL);
    write_text(DPU_SFLASH_DEVICE,"short device");
    assert(dpu_backup(&archive,detail,sizeof(detail))==0&&archive.count==2);
    assert(strstr(detail,"SFlash read failed; no flash image was saved")!=NULL);
    assert(dpu_verify(&archive,detail,sizeof(detail))==0);
    puts("core archive, SFlash capture/verification, and file restore: OK");
    return 0;
}
