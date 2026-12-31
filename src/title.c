#include <ps5/kernel.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define TITLE_ID "DPDU00001"
#define TITLE_DIR "/user/app/" TITLE_ID
#define STAGE_DIR "/data/homebrew/" TITLE_ID

__asm__(".section .rodata\n.global dpu_param\n.global dpu_param_end\n"
        "dpu_param:\n.incbin \"assets/title-param.json\"\ndpu_param_end:\n"
        ".global dpu_icon\n.global dpu_icon_end\n"
        "dpu_icon:\n.incbin \"assets/title-icon.png\"\ndpu_icon_end:\n.previous\n");
extern const uint8_t dpu_param[],dpu_param_end[],dpu_icon[],dpu_icon_end[];

int sceAppInstUtilInitialize(void);
int sceAppInstUtilTerminate(void);
int sceKernelSendNotificationRequest(int,void *,size_t,int);

void dpu_notify(const char *message){
    struct {char reserved[45];char message[3075];} request;
    memset(&request,0,sizeof(request));snprintf(request.message,sizeof(request.message),"%s",message);
    sceKernelSendNotificationRequest(0,&request,sizeof(request),0);
    fprintf(stderr,"%s\n",message);
}
static int same_file(const char *path,const uint8_t *data,size_t size){
    struct stat st;if(stat(path,&st)!=0||st.st_size!=(off_t)size)return 0;
    FILE *f=fopen(path,"rb");if(!f)return 0;
    uint8_t buf[4096];size_t at=0;int match=1;
    while(at<size){size_t want=size-at<sizeof(buf)?size-at:sizeof(buf);
        if(fread(buf,1,want,f)!=want||memcmp(buf,data+at,want)){match=0;break;}at+=want;}
    if(fclose(f)!=0)match=0;return match;
}
static int write_asset(const char *path,const uint8_t *data,size_t size){
    int fd=open(path,O_CREAT|O_TRUNC|O_WRONLY,0644);if(fd<0)return -1;
    size_t at=0;while(at<size){ssize_t n=write(fd,data+at,size-at);if(n<0&&errno==EINTR)continue;if(n<=0){close(fd);return -1;}at+=(size_t)n;}
    int result=fsync(fd);if(result!=0&&(errno==EINVAL||errno==ENOTSUP))result=0;
    if(close(fd)!=0)result=-1;return result;
}
static void record_install(const char *stage,int code){
    char line[160];
    int n=snprintf(line,sizeof(line),"PS5-DPU title install: %s rc=0x%08x\n",stage,(unsigned)code);
    if(n>0&&(size_t)n<sizeof(line))
        write_asset("/data/ps5-dpu-title-install-status.txt",(const uint8_t *)line,(size_t)n);
    fprintf(stderr,"%s",line);
}
static int owned_title(const char *param_path){
    FILE *f=fopen(param_path,"rb");if(!f)return errno==ENOENT;
    char buf[4096];size_t n=fread(buf,1,sizeof(buf)-1,f);fclose(f);buf[n]=0;
    return strstr(buf,"IV9999-DPDU00001_00-DRIVEPAIRUTIL001")!=NULL;
}
static int staged_title_mounted(void){
    char link[128];
    FILE *f=fopen(TITLE_DIR "/mount.lnk","rb");if(!f)return 0;
    size_t n=fread(link,1,sizeof(link)-1,f);fclose(f);link[n]=0;
    link[strcspn(link,"\r\n")]=0;
    return strcmp(link,STAGE_DIR)==0;
}
/* On firmware without InstallTitleDir, ShadowMountPlus registers staged homebrew. */
static int stage_title(size_t param_size,size_t icon_size){
    const char *param_path=STAGE_DIR "/sce_sys/param.json";
    const char *icon_path=STAGE_DIR "/sce_sys/icon0.png";
    const char *eboot_path=STAGE_DIR "/eboot.bin";
    struct stat st;
    if(!owned_title(param_path)||
       (stat(eboot_path,&st)==0&&st.st_size!=0)){
        record_install("staged title ID collision",-1);return -1;
    }
    if((mkdir("/data/homebrew",0755)!=0&&errno!=EEXIST)||
       (mkdir(STAGE_DIR,0755)!=0&&errno!=EEXIST)||
       (mkdir(STAGE_DIR "/sce_sys",0755)!=0&&errno!=EEXIST)||
       write_asset(param_path,dpu_param,param_size)!=0||
       write_asset(icon_path,dpu_icon,icon_size)!=0||
       (stat(eboot_path,&st)!=0&&write_asset(eboot_path,dpu_param,0)!=0)){
        record_install("stage title files",errno);return -1;
    }
    if(staged_title_mounted()){
        record_install("registered by ShadowMountPlus",0);return 0;
    }
    record_install("staged for ShadowMountPlus",1);return 1;
}
int dpu_install_title(void){
    const char *param_path=TITLE_DIR "/sce_sys/param.json";
    const char *icon_path=TITLE_DIR "/sce_sys/icon0.png";
    const char *marker_path=TITLE_DIR "/.dpu-registered";
    static const uint8_t marker[]="PS5-DPU Media title\n";
    size_t param_size=(size_t)(dpu_param_end-dpu_param),icon_size=(size_t)(dpu_icon_end-dpu_icon);
    if(same_file(param_path,dpu_param,param_size)&&same_file(icon_path,dpu_icon,icon_size)&&
       same_file(marker_path,marker,sizeof(marker)-1)){record_install("already registered",0);return 0;}
    if(!owned_title(param_path)){record_install("title ID collision",-1);return -1;}
    if(same_file(STAGE_DIR "/sce_sys/param.json",dpu_param,param_size)&&
       same_file(STAGE_DIR "/sce_sys/icon0.png",dpu_icon,icon_size)&&
       staged_title_mounted()){
        record_install("registered by ShadowMountPlus",0);return 0;
    }
    int rc=sceAppInstUtilInitialize();
    if(rc){record_install("initialize",rc);return stage_title(param_size,icon_size);}
    uint32_t handle=0;
    typedef int (*InstallTitleDir)(const char *,const char *,void *);
    InstallTitleDir install=NULL;
    if(kernel_dynlib_handle(-1,"libSceAppInstUtil.sprx",&handle)==0)
        install=(InstallTitleDir)kernel_dynlib_resolve(-1,handle,"Wudg3Xe3heE");
    if(!install){record_install("resolve InstallTitleDir",-1);sceAppInstUtilTerminate();return stage_title(param_size,icon_size);}
    if((mkdir(TITLE_DIR,0755)!=0&&errno!=EEXIST)||
       (mkdir(TITLE_DIR "/sce_sys",0755)!=0&&errno!=EEXIST)||
       write_asset(param_path,dpu_param,param_size)!=0||
       write_asset(icon_path,dpu_icon,icon_size)!=0){
        int error=errno;record_install("write title files",error);
        sceAppInstUtilTerminate();return -1;
    }
    rc=install(TITLE_ID,"/user/app/",NULL);
    sceAppInstUtilTerminate();
    if(rc){record_install("InstallTitleDir",rc);return stage_title(param_size,icon_size);}
    if(write_asset(marker_path,marker,sizeof(marker)-1)!=0)
        fprintf(stderr,"PS5-DPU: could not record title registration\n");
    record_install("registered",0);
    return 0;
}
