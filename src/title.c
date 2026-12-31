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
static int owned_title(const char *param_path){
    FILE *f=fopen(param_path,"rb");if(!f)return 1;
    char buf[4096];size_t n=fread(buf,1,sizeof(buf)-1,f);fclose(f);buf[n]=0;
    return strstr(buf,"IV9999-DPDU00001_00-DRIVEPAIRUTIL001")!=NULL;
}
int dpu_install_title(void){
    const char *param_path=TITLE_DIR "/sce_sys/param.json";
    const char *icon_path=TITLE_DIR "/sce_sys/icon0.png";
    const char *marker_path=TITLE_DIR "/.dpu-registered";
    static const uint8_t marker[]="PS5-DPU Media title\n";
    size_t param_size=(size_t)(dpu_param_end-dpu_param),icon_size=(size_t)(dpu_icon_end-dpu_icon);
    if(same_file(param_path,dpu_param,param_size)&&same_file(icon_path,dpu_icon,icon_size)&&
       same_file(marker_path,marker,sizeof(marker)-1))return 0;
    if(!owned_title(param_path)){fprintf(stderr,"PS5-DPU: title ID collision\n");return -1;}
    int rc=sceAppInstUtilInitialize();if(rc){fprintf(stderr,"PS5-DPU: AppInstUtil init 0x%x\n",rc);return -1;}
    if((mkdir(TITLE_DIR,0755)!=0&&errno!=EEXIST)||
       (mkdir(TITLE_DIR "/sce_sys",0755)!=0&&errno!=EEXIST)||
       write_asset(param_path,dpu_param,param_size)!=0||
       write_asset(icon_path,dpu_icon,icon_size)!=0){
        fprintf(stderr,"PS5-DPU: Media title files: %s\n",strerror(errno));
        sceAppInstUtilTerminate();return -1;
    }
    uint32_t handle=0;
    typedef int (*InstallTitleDir)(const char *,const char *,void *);
    InstallTitleDir install=NULL;
    if(kernel_dynlib_handle(-1,"libSceAppInstUtil.sprx",&handle)==0)
        install=(InstallTitleDir)kernel_dynlib_resolve(-1,handle,"Wudg3Xe3heE");
    if(!install){fprintf(stderr,"PS5-DPU: title registration API unavailable\n");sceAppInstUtilTerminate();return -1;}
    rc=install(TITLE_ID,"/user/app/",NULL);
    sceAppInstUtilTerminate();
    if(rc){fprintf(stderr,"PS5-DPU: title registration 0x%x\n",rc);return -1;}
    if(write_asset(marker_path,marker,sizeof(marker)-1)!=0)
        fprintf(stderr,"PS5-DPU: could not record title registration\n");
    return 0;
}
