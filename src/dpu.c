#include "dpu.h"
#include "sha256.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef __PROSPERO__
#include <sys/mount.h>
#include <ps5/kernel.h>
#endif
#include <time.h>
#include <unistd.h>

#ifndef DPU_SYSTEM_SETTINGS
#define DPU_SYSTEM_SETTINGS "/system_data/settings"
#endif
#ifndef DPU_DATA_DIR
#define DPU_DATA_DIR "/data"
#endif
#ifndef DPU_MNT_ROOT
#define DPU_MNT_ROOT "/mnt"
#endif
#ifndef DPU_SFLASH_DEVICE
#define DPU_SFLASH_DEVICE "/dev/sflash0"
#endif

#define MAX_FILE_SIZE (64u * 1024u * 1024u)
#define SFLASH_SIZE (2u * 1024u * 1024u)
#define SFLASH_A "sflash0-a.bin"
#define SFLASH_B "sflash0-b.bin"
static int selected_storage=0;
static int path(char *out,size_t cap,const char *base,const char *name);
static const char *mount_for(int index){
    static char mounts[DPU_DEVICE_COUNT][128];
    static int prepared=0;
    if(!prepared){
        for(int i=0;i<8;i++)snprintf(mounts[i],sizeof(mounts[i]),"%s/usb%d",DPU_MNT_ROOT,i);
        snprintf(mounts[8],sizeof(mounts[8]),"%s/ext0",DPU_MNT_ROOT);
        snprintf(mounts[9],sizeof(mounts[9]),"%s/ext1",DPU_MNT_ROOT);
        snprintf(mounts[10],sizeof(mounts[10]),"%s",DPU_DATA_DIR);
        prepared=1;
    }
    return index>=0&&index<DPU_DEVICE_COUNT?mounts[index]:NULL;
}
static int archive_root(char out[256]){return path(out,256,mount_for(selected_storage),"PS5-DPU");}
void dpu_discover(DpuDevice devices[DPU_DEVICE_COUNT]){
    for(int i=0;i<DPU_DEVICE_COUNT;i++){
        snprintf(devices[i].label,sizeof(devices[i].label),i<8?"USB%d":i<10?"EXT%d":"DATA",i<8?i:i-8);
        snprintf(devices[i].mount,sizeof(devices[i].mount),"%s",mount_for(i));devices[i].mounted=0;
    }
#ifdef __PROSPERO__
    /* getmntinfo is backed by the PS5 SDK's getfsstat syscall wrapper. */
    struct statfs *fs=NULL;int count=getmntinfo(&fs,MNT_WAIT);
    if(count>0&&fs){
        for(int i=0;i<DPU_DEVICE_COUNT;i++)for(int j=0;j<count;j++)
            if(strcmp(devices[i].mount,fs[j].f_mntonname)==0)devices[i].mounted=1;
        /* getmntinfo owns this cached buffer; callers must not free it. */
    }
    /* A restricted loader can hide individual mounts; probe any missing one. */
    for(int i=0;i<DPU_DEVICE_COUNT;i++){
        if(!devices[i].mounted){
            struct statfs one;
            if(statfs(devices[i].mount,&one)==0&&strcmp(one.f_mntonname,devices[i].mount)==0)
                devices[i].mounted=1;
        }
    }
#else
    /* Host preview: use device IDs, with DATA allowed as a normal directory. */
    struct stat parent,child;
    for(int i=0;i<DPU_DEVICE_COUNT;i++){
        const char *base=i==10?"/":DPU_MNT_ROOT;
        if(stat(base,&parent)==0&&stat(devices[i].mount,&child)==0&&S_ISDIR(child.st_mode))
            devices[i].mounted=(i==10||parent.st_dev!=child.st_dev);
    }
#endif
}
int dpu_select_storage(int index){if(index<0||index>=DPU_DEVICE_COUNT)return -1;selected_storage=index;return 0;}
int dpu_selected_storage(void){return selected_storage;}

static void msg(char *out,size_t cap,const char *fmt,...) {
    if(!out||!cap)return;
    va_list ap; va_start(ap,fmt); vsnprintf(out,cap,fmt,ap); va_end(ap);
}
static int path(char *out,size_t cap,const char *base,const char *name) {
    int n=snprintf(out,cap,"%s/%s",base,name); return n>0&&(size_t)n<cap?0:-1;
}
static int regular_file(const char *filename) {
    struct stat st; return lstat(filename,&st)==0&&S_ISREG(st.st_mode)&&st.st_size>=0&&(uint64_t)st.st_size<=MAX_FILE_SIZE;
}
static int file_digest(const char *filename,uint64_t *size,char hash[65]) {
    FILE *in=fopen(filename,"rb"); if(!in)return -1;
    DpuSha256 s; dpu_sha256_init(&s); uint8_t buf[8192]; size_t n; uint64_t count=0;
    while((n=fread(buf,1,sizeof(buf),in))>0) { count+=n; if(count>MAX_FILE_SIZE){fclose(in);return -1;} dpu_sha256_update(&s,buf,n); }
    int ok=!ferror(in)&&fclose(in)==0; if(!ok)return -1;
    dpu_sha256_final(&s,hash); *size=count; return 0;
}
static int copy_file(const char *src,const char *dst,uint64_t *size,char hash[65]) {
    if(!regular_file(src))return -1;
    FILE *in=fopen(src,"rb"); if(!in)return -1;
    FILE *out=fopen(dst,"wb"); if(!out){fclose(in);return -1;}
    DpuSha256 s; dpu_sha256_init(&s); uint8_t buf[8192]; size_t n; uint64_t count=0; int ok=1;
    while((n=fread(buf,1,sizeof(buf),in))>0){
        count+=n; if(count>MAX_FILE_SIZE||fwrite(buf,1,n,out)!=n){ok=0;break;}
        dpu_sha256_update(&s,buf,n);
    }
    if(ferror(in))ok=0;
    if(fflush(out)!=0)ok=0;
    if(fsync(fileno(out))!=0&&errno!=EINVAL&&errno!=ENOTSUP)ok=0;
    if(fclose(out)!=0)ok=0;
    if(fclose(in)!=0)ok=0;
    if(!ok){unlink(dst);return -1;}
    dpu_sha256_final(&s,hash); *size=count; return 0;
}
static int valid_name(const char *name) {
    size_t n=strlen(name); if(n==0||n>=DPU_MAX_NAME)return 0;
    for(size_t i=0;i<n;i++)if(!((name[i]>='a'&&name[i]<='z')||(name[i]>='A'&&name[i]<='Z')||(name[i]>='0'&&name[i]<='9')||name[i]=='.'||name[i]=='_'||name[i]=='-'))return 0;
    return 1;
}
static int is_sysreg(const char *name){return strncmp(name,"sysreg.",7)==0&&valid_name(name);}
static int add_copy(DpuArchive *a,const char *source,const char *name,char *detail,size_t cap){
    if(a->count>=DPU_MAX_FILES){msg(detail,cap,"Too many sysreg files (maximum %d).",DPU_MAX_FILES);return -1;}
    char dest[384]; if(path(dest,sizeof(dest),a->folder,name)!=0){msg(detail,cap,"Archive path too long.");return -1;}
    DpuEntry *e=&a->files[a->count];
    if(copy_file(source,dest,&e->size,e->sha256)!=0){msg(detail,cap,"Could not copy %s: %s",name,strerror(errno));return -1;}
    snprintf(e->name,sizeof(e->name),"%s",name); a->count++;return 0;
}
/* The PS5 loader cannot open SFlash with its default auth ID. Temporarily
 * use the read access ID observed in MODI's engine, then restore it before
 * reading any bytes. Never request write access to the device. */
static int sflash_open_readonly(int flags){
    int fd=open(DPU_SFLASH_DEVICE,flags);
#ifdef __PROSPERO__
    if(fd>=0)return fd;
    int first_errno=errno;
    if(first_errno!=EACCES&&first_errno!=EPERM)return -1;
    uint64_t original=kernel_get_ucred_authid(-1);
    if(!original){errno=first_errno;return -1;}
    if(kernel_set_ucred_authid(-1,0x4801000000000013ULL)!=0){errno=first_errno;return -1;}
    fd=open(DPU_SFLASH_DEVICE,flags);
    int open_errno=errno;
    int restored=kernel_set_ucred_authid(-1,original);
    if(restored!=0||kernel_get_ucred_authid(-1)!=original){
        if(fd>=0)close(fd);errno=EPERM;return -1;
    }
    if(fd<0)errno=open_errno;
#endif
    return fd;
}
/* Each pass opens the device afresh. Never request write access to SFlash. */
static int sflash_read_copy(const char *dest,uint64_t *size,char hash[65]){
    int flags=O_RDONLY;
#ifdef O_NOFOLLOW
    flags|=O_NOFOLLOW;
#endif
    int fd=sflash_open_readonly(flags);if(fd<0)return -1;
    struct stat st;
    if(fstat(fd,&st)!=0){close(fd);return -1;}
#ifdef __PROSPERO__
    if(!S_ISCHR(st.st_mode)&&!S_ISBLK(st.st_mode)){close(fd);errno=EINVAL;return -1;}
#else
    if(!S_ISCHR(st.st_mode)&&!S_ISBLK(st.st_mode)&&!S_ISREG(st.st_mode)){close(fd);errno=EINVAL;return -1;}
#endif
    FILE *out=fopen(dest,"wb");if(!out){close(fd);return -1;}
    DpuSha256 sha;dpu_sha256_init(&sha);uint8_t buf[8192];uint64_t total=0;int ok=1;
    while(total<SFLASH_SIZE){
        size_t want=SFLASH_SIZE-total<sizeof(buf)?(size_t)(SFLASH_SIZE-total):sizeof(buf);
        ssize_t n=read(fd,buf,want);
        if(n<0&&errno==EINTR)continue;
        if(n<=0){ok=0;break;}
        if(fwrite(buf,1,(size_t)n,out)!=(size_t)n){ok=0;break;}
        dpu_sha256_update(&sha,buf,(size_t)n);total+=(uint64_t)n;
    }
    if(ok){
        uint8_t extra[8192];
        ssize_t n;
        do { n=read(fd,extra,sizeof(extra)); } while(n<0&&errno==EINTR);
        if(n!=0)ok=0; /* Reject a truncated capture of a larger device. */
    }
    if(fflush(out)!=0)ok=0;
    if(fsync(fileno(out))!=0&&errno!=EINVAL&&errno!=ENOTSUP)ok=0;
    if(fclose(out)!=0)ok=0;
    if(close(fd)!=0)ok=0;
    if(!ok){unlink(dest);return -1;}
    dpu_sha256_final(&sha,hash);*size=total;return 0;
}
static int add_sflash_copies(DpuArchive *a,char *detail,size_t cap){
    char first[384],second[384],hash[65];uint64_t size;
    if(path(first,sizeof(first),a->folder,SFLASH_A)||path(second,sizeof(second),a->folder,SFLASH_B)){
        msg(detail,cap,"SFlash archive path too long.");return -1;
    }
    const char *names[]={SFLASH_A,SFLASH_B};const char *paths[]={first,second};
    for(int i=0;i<2;i++){
        if(a->count>=DPU_MAX_FILES||sflash_read_copy(paths[i],&size,hash)!=0){
            msg(detail,cap,"SFlash read %d failed; incomplete archive will be ignored.",i+1);return -1;
        }
        DpuEntry *e=&a->files[a->count++];snprintf(e->name,sizeof(e->name),"%s",names[i]);e->size=size;snprintf(e->sha256,sizeof(e->sha256),"%s",hash);
        if(file_digest(paths[i],&size,hash)!=0||size!=e->size||strcmp(hash,e->sha256)!=0){
            msg(detail,cap,"SFlash saved copy %d failed read-back verification.",i+1);return -1;
        }
    }
    if(strcmp(a->files[a->count-2].sha256,a->files[a->count-1].sha256)!=0){
        msg(detail,cap,"Independent SFlash reads differ; incomplete archive will be ignored.");return -1;
    }
    return 0;
}
static int write_manifest(const DpuArchive *a,char *detail,size_t cap){
    char tmp[384],dest[384];
    if(path(tmp,sizeof(tmp),a->folder,"manifest.tmp")||path(dest,sizeof(dest),a->folder,"manifest.txt"))return -1;
    FILE *f=fopen(tmp,"wb");if(!f){msg(detail,cap,"Cannot create USB manifest.");return -1;}
    int ok=fprintf(f,"PS5-DPU 1\n")>0;
    for(int i=0;i<a->count;i++)if(fprintf(f,"%s\t%" PRIu64 "\t%s\n",a->files[i].name,a->files[i].size,a->files[i].sha256)<0)ok=0;
    if(fflush(f)!=0)ok=0;
    if(fsync(fileno(f))!=0&&errno!=EINVAL&&errno!=ENOTSUP)ok=0;
    if(fclose(f)!=0)ok=0;
    if(!ok||rename(tmp,dest)!=0){unlink(tmp);msg(detail,cap,"Cannot finish USB manifest.");return -1;}
    return 0;
}
static int make_archive_folder(DpuArchive *a,char *detail,size_t cap){
    DpuDevice devices[DPU_DEVICE_COUNT];dpu_discover(devices);
    if(!devices[selected_storage].mounted){msg(detail,cap,"Selected storage is not mounted.");return -1;}
    char root[256];if(archive_root(root)){msg(detail,cap,"Storage path too long.");return -1;}
    if(mkdir(root,0700)!=0&&errno!=EEXIST){msg(detail,cap,"Cannot create PS5-DPU folder on selected storage.");return -1;}
    time_t now=time(NULL);struct tm *tm=localtime(&now);char stamp[40];
    if(!tm||strftime(stamp,sizeof(stamp),"%Y%m%d-%H%M%S",tm)==0){msg(detail,cap,"Console clock unavailable.");return -1;}
    for(int i=0;i<100;i++){
        int n=snprintf(a->folder,sizeof(a->folder),"%s/%s-%02d",root,stamp,i);
        if(n<0||(size_t)n>=sizeof(a->folder))return -1;
        if(mkdir(a->folder,0700)==0)return 0;
        if(errno!=EEXIST)break;
    }
    msg(detail,cap,"Cannot create a unique USB backup folder.");return -1;
}
int dpu_backup(DpuArchive *a,char *detail,size_t cap){
    memset(a,0,sizeof(*a));if(make_archive_folder(a,detail,cap))return -1;
    DIR *d=opendir(DPU_SYSTEM_SETTINGS);
    if(!d){msg(detail,cap,"Cannot read /system_data/settings. Privileged access is needed.");return -1;}
    struct dirent *de;int found=0;char source[384];
    while((de=readdir(d))!=NULL){
        if(!is_sysreg(de->d_name))continue;
        if(path(source,sizeof(source),DPU_SYSTEM_SETTINGS,de->d_name)||!regular_file(source))continue;
        found++;
        if(add_copy(a,source,de->d_name,detail,cap)){closedir(d);return -1;}
    }
    closedir(d);
    if(!found){msg(detail,cap,"No sysreg.* files found. Backup not completed.");return -1;}
    const char *optional[]={"ddd_dump_nonce.bin","ddd_dump_cert.bin"};
    for(int i=0;i<2;i++){
        if(path(source,sizeof(source),DPU_DATA_DIR,optional[i]))continue;
        if(regular_file(source)&&add_copy(a,source,optional[i],detail,cap))return -1;
    }
    int sflash=0,failed=0,flash_errno=0;int fd=sflash_open_readonly(O_RDONLY);
    if(fd>=0){
        close(fd);int before=a->count;
        if(add_sflash_copies(a,detail,cap)==0)sflash=1;
        else{
            char first[384],second[384];failed=1;a->count=before;
            if(!path(first,sizeof(first),a->folder,SFLASH_A))unlink(first);
            if(!path(second,sizeof(second),a->folder,SFLASH_B))unlink(second);
        }
    }else flash_errno=errno;
    if(write_manifest(a,detail,cap))return -1;
    if(sflash)
        msg(detail,cap,"Saved %d files to %s, including two verified SFlash reads. Keep archive private.",a->count,mount_for(selected_storage));
    else if(failed)
        msg(detail,cap,"Saved %d file artifacts to %s. File-only backup. SFlash read failed; no flash image was saved.",a->count,mount_for(selected_storage));
    else
        msg(detail,cap,"Saved %d file artifacts to %s. File-only backup. SFlash open failed (%d: %s); no flash image was saved.",a->count,mount_for(selected_storage),flash_errno,strerror(flash_errno));
    return 0;
}
static int parse_archive(DpuArchive *a,char *detail,size_t cap){
    char manifest[384];if(path(manifest,sizeof(manifest),a->folder,"manifest.txt"))return -1;
    FILE *f=fopen(manifest,"rb");if(!f){msg(detail,cap,"No PS5-DPU manifest found.");return -1;}
    char line[256];if(!fgets(line,sizeof(line),f)||strcmp(line,"PS5-DPU 1\n")!=0){fclose(f);msg(detail,cap,"Unknown backup format.");return -1;}
    a->count=0;
    while(fgets(line,sizeof(line),f)){
        if(a->count>=DPU_MAX_FILES){fclose(f);msg(detail,cap,"Backup has too many files.");return -1;}
        char name[DPU_MAX_NAME],hash[65],extra;uint64_t size;
        if(sscanf(line,"%95[^\t]\t%" SCNu64 "\t%64[0-9a-f]%c",name,&size,hash,&extra)!=4||extra!='\n'||!valid_name(name)||strlen(hash)!=64){fclose(f);msg(detail,cap,"Malformed manifest.");return -1;}
        if(!is_sysreg(name)&&strcmp(name,"ddd_dump_nonce.bin")&&strcmp(name,"ddd_dump_cert.bin")&&strcmp(name,SFLASH_A)&&strcmp(name,SFLASH_B)){fclose(f);msg(detail,cap,"Unexpected backup file.");return -1;}
        for(int i=0;i<a->count;i++)if(strcmp(a->files[i].name,name)==0){fclose(f);msg(detail,cap,"Duplicate manifest entry.");return -1;}
        DpuEntry *e=&a->files[a->count++];snprintf(e->name,sizeof(e->name),"%s",name);e->size=size;snprintf(e->sha256,sizeof(e->sha256),"%s",hash);
    }
    int ok=!ferror(f);
    if(fclose(f)!=0)ok=0;
    if(!ok||a->count==0){msg(detail,cap,"Empty or unreadable manifest.");return -1;}
    int flash_a=0,flash_b=0;
    for(int i=0;i<a->count;i++){
        flash_a+=strcmp(a->files[i].name,SFLASH_A)==0;
        flash_b+=strcmp(a->files[i].name,SFLASH_B)==0;
        if((!strcmp(a->files[i].name,SFLASH_A)||!strcmp(a->files[i].name,SFLASH_B))&&a->files[i].size!=SFLASH_SIZE){msg(detail,cap,"Unexpected SFlash image size.");return -1;}
    }
    if(flash_a!=flash_b){msg(detail,cap,"Incomplete SFlash image pair.");return -1;}
    return 0;
}
int dpu_read(DpuArchive *a,char *detail,size_t cap){
    memset(a,0,sizeof(*a));char root[256];if(archive_root(root))return -1;DIR *d=opendir(root);
    if(!d){msg(detail,cap,"No archives found on selected storage.");return -1;}
    char latest[64]="";struct dirent *de;
    while((de=readdir(d))){
        const char *n=de->d_name;size_t len=strlen(n);
        if(len!=18||n[8]!='-'||n[15]!='-')continue;
        int valid=1;for(size_t i=0;i<len;i++)if(i!=8&&i!=15&&(n[i]<'0'||n[i]>'9'))valid=0;
        if(valid&&strcmp(n,latest)>0){
            char candidate[384],manifest[384];
            if(path(candidate,sizeof(candidate),root,n)==0&&path(manifest,sizeof(manifest),candidate,"manifest.txt")==0&&regular_file(manifest))
                memcpy(latest,n,len+1);
        }
    }
    closedir(d);
    if(!latest[0]){msg(detail,cap,"No complete backup found.");return -1;}
    if(path(a->folder,sizeof(a->folder),root,latest)){msg(detail,cap,"Archive path too long.");return -1;}
    if(parse_archive(a,detail,cap))return -1;
    int sflash=0;for(int i=0;i<a->count;i++)sflash+=strcmp(a->files[i].name,SFLASH_A)==0;
    msg(detail,cap,"Latest archive: %s | %d files | SFlash: %s.",latest,a->count,sflash?"two copies":"absent");return 0;
}
int dpu_verify(DpuArchive *a,char *detail,size_t cap){
    if(dpu_read(a,detail,cap))return -1;
    for(int i=0;i<a->count;i++){
        char filename[384],hash[65];uint64_t size=0;
        if(path(filename,sizeof(filename),a->folder,a->files[i].name)||!regular_file(filename)||file_digest(filename,&size,hash)||size!=a->files[i].size||strcmp(hash,a->files[i].sha256)){
            msg(detail,cap,"Integrity check failed: %s",a->files[i].name);return -1;
        }
    }
    const char *first=NULL,*second=NULL;
    for(int i=0;i<a->count;i++){
        if(!strcmp(a->files[i].name,SFLASH_A))first=a->files[i].sha256;
        if(!strcmp(a->files[i].name,SFLASH_B))second=a->files[i].sha256;
    }
    if(first&&(!second||strcmp(first,second)!=0)){msg(detail,cap,"SFlash copies differ.");return -1;}
    if(first)msg(detail,cap,"Verified %d files, including two matching SFlash reads. Pairing status is not tested.",a->count);
    else msg(detail,cap,"Verified %d file artifacts. SFlash is absent; flash was not verified.",a->count);
    return 0;
}
int dpu_restore(DpuArchive *a,char *detail,size_t cap){
    if(dpu_verify(a,detail,cap))return -1;
    char safety[256],stamp[48],root[256];time_t now=time(NULL);struct tm *tm=localtime(&now);
    if(archive_root(root))return -1;
    if(!tm||strftime(stamp,sizeof(stamp),"%Y%m%d-%H%M%S",tm)==0){msg(detail,cap,"Console clock unavailable.");return -1;}
    if(snprintf(safety,sizeof(safety),"%s/pre-restore-%s",root,stamp)>=(int)sizeof(safety)||mkdir(safety,0700)!=0){msg(detail,cap,"Cannot create pre-restore snapshot.");return -1;}
    DIR *d=opendir(DPU_SYSTEM_SETTINGS);
    if(!d){msg(detail,cap,"Cannot read current sysreg files.");return -1;}
    struct dirent *de;char src[384],dst[384],hash[65];uint64_t size;
    while((de=readdir(d))){
        if(!is_sysreg(de->d_name))continue;
        if(path(src,sizeof(src),DPU_SYSTEM_SETTINGS,de->d_name)||path(dst,sizeof(dst),safety,de->d_name))continue;
        if(regular_file(src)&&copy_file(src,dst,&size,hash)){closedir(d);msg(detail,cap,"Pre-restore snapshot failed. No files written.");return -1;}
    }
    closedir(d);
    int changed=0;
    for(int i=0;i<a->count;i++){
        const char *name=a->files[i].name;if(!is_sysreg(name))continue;
        char tmp[384];
        if(path(src,sizeof(src),a->folder,name)||path(dst,sizeof(dst),DPU_SYSTEM_SETTINGS,name)||snprintf(tmp,sizeof(tmp),"%s.ps5dpu-tmp",dst)>=(int)sizeof(tmp)){msg(detail,cap,"Path too long after %d writes.",changed);return -1;}
        if(copy_file(src,tmp,&size,hash)||size!=a->files[i].size||strcmp(hash,a->files[i].sha256)||rename(tmp,dst)!=0){unlink(tmp);msg(detail,cap,"Restore stopped after %d file%s. Snapshot: %s",changed,changed==1?"":"s",safety);return -1;}
        changed++;
    }
    msg(detail,cap,"Restored %d sysreg file%s; snapshot saved. SFlash was not written. Re-pairing unverified.",changed,changed==1?"":"s");return 0;
}
