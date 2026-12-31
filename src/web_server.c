#include "dpu.h"
#include "firmware.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifndef DPU_WEB_PORT
#define DPU_WEB_PORT 8149
#endif

__asm__(".section .rodata\n.global dpu_html\n.global dpu_html_end\n"
        "dpu_html:\n.incbin \"web/index.html\"\ndpu_html_end:\n.previous\n");
extern const char dpu_html[],dpu_html_end[];

#ifdef __PROSPERO__
int dpu_install_title(void);
void dpu_notify(const char *message);
int sceUserServiceInitialize(void *);
int sceSystemServiceLaunchWebBrowser(const char *,void *);
#endif

static const char *actions[]={"BACKUP","READ","VERIFY","RESTORE","QUIT"};
static DpuArchive archive;
static DpuFirmware firmware;
static char status_text[384]="Choose storage, then BACKUP, READ, VERIFY, or RESTORE.";
static char token[33];
static int status_error=0,armed_action=-1,armed_storage=-1,running=1;
static time_t armed_at=0;

static int append(char *out,size_t cap,size_t *used,const char *fmt,...){
    if(*used>=cap)return -1;
    va_list ap;va_start(ap,fmt);int n=vsnprintf(out+*used,cap-*used,fmt,ap);va_end(ap);
    if(n<0||(size_t)n>=cap-*used)return -1;
    *used+=(size_t)n;return 0;
}
static int append_json_string(char *out,size_t cap,size_t *used,const char *s){
    if(append(out,cap,used,"\""))return -1;
    for(const unsigned char *p=(const unsigned char *)s;*p;p++){
        if(*p=='"'||*p=='\\'){if(append(out,cap,used,"\\%c",*p))return -1;}
        else if(*p<32){if(append(out,cap,used,"\\u%04x",*p))return -1;}
        else if(append(out,cap,used,"%c",*p))return -1;
    }
    return append(out,cap,used,"\"");
}
static void state_json(char out[8192]){
    DpuDevice devices[DPU_DEVICE_COUNT];dpu_discover(devices);
    size_t n=0;out[0]=0;
    append(out,8192,&n,"{\"ok\":%s,\"token\":\"%s\",\"storage\":%d,\"firmware\":",status_error?"false":"true",token,dpu_selected_storage());
    append_json_string(out,8192,&n,firmware.version);
    append(out,8192,&n,",\"firmwareSource\":");append_json_string(out,8192,&n,firmware.source);
    append(out,8192,&n,",\"status\":");append_json_string(out,8192,&n,status_text);
    append(out,8192,&n,",\"files\":");
    char files[512]="";size_t f=0;
    for(int i=0;i<archive.count&&i<4;i++)append(files,sizeof(files),&f,"%s%s %.8s",i?" | ":"FILES ",archive.files[i].name,archive.files[i].sha256);
    append_json_string(out,8192,&n,files);
    append(out,8192,&n,",\"devices\":[");
    for(int i=0;i<DPU_DEVICE_COUNT;i++){
        if(i)append(out,8192,&n,",");
        append(out,8192,&n,"{\"label\":");append_json_string(out,8192,&n,devices[i].label);
        append(out,8192,&n,",\"mounted\":%s}",devices[i].mounted?"true":"false");
    }
    append(out,8192,&n,"]}");
}
static int write_all(int fd,const char *buf,size_t size){
    while(size){ssize_t n=send(fd,buf,size,0);if(n<0&&errno==EINTR)continue;if(n<=0)return -1;buf+=n;size-=(size_t)n;}return 0;
}
static void respond(int fd,int code,const char *type,const char *body,size_t size){
    char hdr[512];const char *reason=code==200?"OK":code==403?"Forbidden":code==404?"Not Found":code==409?"Conflict":"Bad Request";
    int n=snprintf(hdr,sizeof(hdr),"HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nContent-Security-Policy: default-src 'self'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self'; img-src 'self' data:; frame-ancestors 'none'\r\n\r\n",code,reason,type,size);
    if(n>0&&(size_t)n<sizeof(hdr)){write_all(fd,hdr,(size_t)n);write_all(fd,body,size);}
}
static const char *header(const char *req,const char *name,char *value,size_t cap){
    size_t wanted=strlen(name);const char *line=strstr(req,"\r\n");if(!line)return NULL;line+=2;
    while(*line&&!(line[0]=='\r'&&line[1]=='\n')){
        const char *end=strstr(line,"\r\n");if(!end)break;
        if((size_t)(end-line)>wanted&&strncasecmp(line,name,wanted)==0&&line[wanted]==':'){
            const char *v=line+wanted+1;while(v<end&&(*v==' '||*v=='\t'))v++;
            size_t len=(size_t)(end-v);if(len>=cap)return NULL;memcpy(value,v,len);value[len]=0;return value;
        }
        line=end+2;
    }
    return NULL;
}
static int valid_token(const char *req){char value[80];return header(req,"X-DPU-Token",value,sizeof(value))&&strcmp(value,token)==0;}
static int parse_index(const char *uri,const char *prefix,int *action,int *storage){
    char extra;return sscanf(uri,prefix,action,storage,&extra)==2&&*action>=0&&*action<5&&*storage>=0&&*storage<DPU_DEVICE_COUNT;
}
static void handle(int fd){
    char req[8192];size_t used=0;req[0]=0;
    while(used<sizeof(req)-1){
        ssize_t n=recv(fd,req+used,sizeof(req)-1-used,0);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)break;
        used+=(size_t)n;req[used]=0;if(strstr(req,"\r\n\r\n"))break;
    }
    if(!strstr(req,"\r\n\r\n")){respond(fd,400,"text/plain","Bad request",11);return;}
    char method[8],uri[96],version[16];
    if(sscanf(req,"%7s %95s %15s",method,uri,version)!=3||strncmp(version,"HTTP/1.",7)!=0){respond(fd,400,"text/plain","Bad request",11);return;}
    char host[80],expected[80];snprintf(expected,sizeof(expected),"127.0.0.1:%d",DPU_WEB_PORT);
    if(!header(req,"Host",host,sizeof(host))||(strcmp(host,expected)!=0&&snprintf(expected,sizeof(expected),"localhost:%d",DPU_WEB_PORT)>0&&strcmp(host,expected)!=0)){
        respond(fd,403,"text/plain","Forbidden",9);return;
    }
    if(!strcmp(method,"GET")&&!strcmp(uri,"/")){
        respond(fd,200,"text/html; charset=utf-8",dpu_html,(size_t)(dpu_html_end-dpu_html));return;
    }
    if(!strcmp(method,"GET")&&!strcmp(uri,"/api/state")){
        char body[8192];state_json(body);respond(fd,200,"application/json",body,strlen(body));return;
    }
    if(strcmp(method,"POST")!=0||!valid_token(req)){respond(fd,403,"text/plain","Forbidden",9);return;}
    int action,storage,code=200;char suffix;
    if(sscanf(uri,"/api/select/%d%c",&storage,&suffix)==1&&storage>=0&&storage<DPU_DEVICE_COUNT){
        DpuDevice devices[DPU_DEVICE_COUNT];dpu_discover(devices);
        if(!devices[storage].mounted){snprintf(status_text,sizeof(status_text),"Selected storage is not mounted.");status_error=1;code=409;}
        else{dpu_select_storage(storage);armed_action=-1;archive.count=0;snprintf(status_text,sizeof(status_text),"Selected %s at %s.",devices[storage].label,devices[storage].mount);status_error=0;}
    }else if(parse_index(uri,"/api/arm/%d/%d%c",&action,&storage)){
        DpuDevice devices[DPU_DEVICE_COUNT];dpu_discover(devices);
        if(action!=4&&!devices[storage].mounted){snprintf(status_text,sizeof(status_text),"Selected storage is not mounted.");status_error=1;code=409;}
        else{armed_action=action;armed_storage=storage;armed_at=time(NULL);snprintf(status_text,sizeof(status_text),"Are you sure you want to %s? Press again within 10 seconds.",actions[action]);status_error=action==3;}
    }else if(parse_index(uri,"/api/run/%d/%d%c",&action,&storage)){
        time_t now=time(NULL);
        if(armed_action!=action||armed_storage!=storage||now<armed_at||now-armed_at>10){snprintf(status_text,sizeof(status_text),"Confirmation expired. Select the action again.");status_error=1;code=409;}
        else{
            armed_action=-1;dpu_select_storage(storage);archive.count=0;
            if(action==4){snprintf(status_text,sizeof(status_text),"PS5-DPU server stopped. Load the payload again to reopen it.");status_error=0;running=0;}
            else{
                DpuDevice devices[DPU_DEVICE_COUNT];dpu_discover(devices);
                if(!devices[storage].mounted){snprintf(status_text,sizeof(status_text),"Selected storage is not mounted.");status_error=1;code=409;}
                else{
                    int rc=action==0?dpu_backup(&archive,status_text,sizeof(status_text)):
                           action==1?dpu_read(&archive,status_text,sizeof(status_text)):
                           action==2?dpu_verify(&archive,status_text,sizeof(status_text)):
                                     dpu_restore(&archive,status_text,sizeof(status_text));
                    status_error=rc!=0;
                }
            }
        }
    }else{respond(fd,404,"text/plain","Not found",9);return;}
    char body[8192];state_json(body);respond(fd,code,"application/json",body,strlen(body));
}
static int make_token(void){
    uint8_t bytes[16];int fd=open("/dev/urandom",O_RDONLY);if(fd<0)return -1;
    size_t n=0;while(n<sizeof(bytes)){ssize_t got=read(fd,bytes+n,sizeof(bytes)-n);if(got<0&&errno==EINTR)continue;if(got<=0){close(fd);return -1;}n+=(size_t)got;}close(fd);
    for(size_t i=0;i<sizeof(bytes);i++)snprintf(token+i*2,3,"%02x",bytes[i]);
    return 0;
}
int main(void){
    signal(SIGPIPE,SIG_IGN);
    if(make_token()!=0){fprintf(stderr,"PS5-DPU: no secure random source\n");return 1;}
    dpu_detect_firmware(&firmware);
    DpuDevice devices[DPU_DEVICE_COUNT];dpu_discover(devices);
    for(int i=0;i<DPU_DEVICE_COUNT;i++)if(devices[i].mounted){dpu_select_storage(i);break;}
    int srv=socket(AF_INET,SOCK_STREAM,0);if(srv<0){perror("socket");return 1;}
    int one=1;setsockopt(srv,SOL_SOCKET,SO_REUSEADDR,&one,sizeof(one));
    struct sockaddr_in addr;memset(&addr,0,sizeof(addr));addr.sin_family=AF_INET;addr.sin_port=htons(DPU_WEB_PORT);addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    if(bind(srv,(struct sockaddr *)&addr,sizeof(addr))!=0||listen(srv,8)!=0){perror("PS5-DPU bind/listen");close(srv);return 1;}
#ifdef __PROSPERO__
    sceUserServiceInitialize(NULL);
    int installed=dpu_install_title();
    dpu_notify(installed==0?"PS5-DPU ready. Open its Media tile.":
        installed==1?"PS5-DPU title staged; ShadowMountPlus will register it.":
        "PS5-DPU server ready; Media tile install failed.");
    if(sceSystemServiceLaunchWebBrowser("http://127.0.0.1:8149/",NULL)!=0)dpu_notify("PS5-DPU: open the Media tile to view the GUI.");
#else
    fprintf(stderr,"PS5-DPU web GUI: http://127.0.0.1:%d/\n",DPU_WEB_PORT);
#endif
    while(running){
        int client=accept(srv,NULL,NULL);if(client<0){if(errno==EINTR)continue;break;}
        struct timeval timeout={5,0};setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
        handle(client);close(client);
    }
    close(srv);return 0;
}
