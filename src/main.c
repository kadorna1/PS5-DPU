#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>
#include "dpu.h"
#include "firmware.h"
#include "font_bits.h"

enum { W=1600,H=900,CARD_COUNT=5 };
static const char *labels[CARD_COUNT]={"BACKUP","READ","VERIFY","RESTORE","QUIT"};
static const char *descriptions[CARD_COUNT][2]={
    {"SAVE FILES", "TO STORAGE"}, {"VIEW LATEST", "ARCHIVE"}, {"CHECK ARCHIVE", "HASHES"},
    {"COPY FILES", "TO CONSOLE"}, {"CLOSE", "PS5-DPU"}
};
typedef struct { SDL_Window *window; SDL_Renderer *renderer; SDL_Texture *font; int selected; int running; int armed; int armed_action; int verbose; Uint32 arm_until; Uint32 next_scan; Uint32 last_activation; char status[384]; char files[384]; int status_error; DpuArchive archive; DpuDevice devices[DPU_DEVICE_COUNT]; DpuFirmware firmware; } App;

static SDL_Color rgb(unsigned value){SDL_Color c={(Uint8)(value>>16),(Uint8)(value>>8),(Uint8)value,255};return c;}
static void color(SDL_Renderer *r,unsigned value){SDL_Color c=rgb(value);SDL_SetRenderDrawColor(r,c.r,c.g,c.b,c.a);}
static void box(SDL_Renderer *r,int x,int y,int w,int h,unsigned fill){SDL_Rect rect={x,y,w,h};color(r,fill);SDL_RenderFillRect(r,&rect);}
static void faded_box(SDL_Renderer *r,int x,int y,int w,int h,unsigned fill,Uint8 alpha){SDL_Rect rect={x,y,w,h};SDL_Color c=rgb(fill);SDL_SetRenderDrawColor(r,c.r,c.g,c.b,alpha);SDL_RenderFillRect(r,&rect);}
static void line(SDL_Renderer *r,int x1,int y1,int x2,int y2,unsigned stroke){color(r,stroke);SDL_RenderDrawLine(r,x1,y1,x2,y2);}
static void outline(SDL_Renderer *r,int x,int y,int w,int h,unsigned stroke){SDL_Rect rect={x,y,w,h};color(r,stroke);SDL_RenderDrawRect(r,&rect);}
static void ring(SDL_Renderer *r,int cx,int cy,int radius,unsigned stroke){
    color(r,stroke);for(int a=0;a<360;a+=2){double p=a*0.017453292519943295,q=(a+2)*0.017453292519943295;SDL_RenderDrawLine(r,cx+(int)(SDL_cos(p)*radius),cy+(int)(SDL_sin(p)*radius),cx+(int)(SDL_cos(q)*radius),cy+(int)(SDL_sin(q)*radius));}
}
static void backdrop(SDL_Renderer *r){
    /* Original dim technical illustration: drive, two transfer arrows, console. */
    SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND);
    faded_box(r,184,311,185,306,0x6399a7,105);
    faded_box(r,202,329,149,270,0xa2d1d8,76);
    faded_box(r,218,371,117,5,0x86c8d0,155); /* drive slot */
    faded_box(r,1268,261,160,363,0x6e9cab,110);
    faded_box(r,1291,282,112,326,0xa2cad4,80);
    faded_box(r,1263,283,14,300,0xc7edf0,125);
    faded_box(r,1418,283,14,300,0xc7edf0,125);
    faded_box(r,1344,338,5,204,0x96d8df,135);
    for(int a=25;a<175;a+=3){double p=a*0.017453292519943295,q=(a+3)*0.017453292519943295;
        SDL_SetRenderDrawColor(r,64,205,216,145);SDL_RenderDrawLine(r,800+(int)(SDL_cos(p)*139),455+(int)(SDL_sin(p)*139),800+(int)(SDL_cos(q)*139),455+(int)(SDL_sin(q)*139));}
    for(int a=205;a<355;a+=3){double p=a*0.017453292519943295,q=(a+3)*0.017453292519943295;
        SDL_SetRenderDrawColor(r,64,205,216,145);SDL_RenderDrawLine(r,800+(int)(SDL_cos(p)*139),455+(int)(SDL_sin(p)*139),800+(int)(SDL_cos(q)*139),455+(int)(SDL_sin(q)*139));}
    line(r,666,470,649,498,0x244b5b);line(r,666,470,690,490,0x244b5b);
    line(r,935,440,951,412,0x244b5b);line(r,935,440,911,421,0x244b5b);
}
static void header_art(SDL_Renderer *r){
    unsigned ink=0x3b6978;
    outline(r,764,65,57,88,ink);line(r,774,86,811,86,ink);
    for(int a=30;a<165;a+=5){double p=a*0.017453292519943295,q=(a+5)*0.017453292519943295;
        line(r,891+(int)(SDL_cos(p)*42),109+(int)(SDL_sin(p)*42),891+(int)(SDL_cos(q)*42),109+(int)(SDL_sin(q)*42),ink);}
    for(int a=210;a<345;a+=5){double p=a*0.017453292519943295,q=(a+5)*0.017453292519943295;
        line(r,891+(int)(SDL_cos(p)*42),109+(int)(SDL_sin(p)*42),891+(int)(SDL_cos(q)*42),109+(int)(SDL_sin(q)*42),ink);}
    line(r,849,119,841,137,ink);line(r,849,119,865,132,ink);
    line(r,933,99,941,80,ink);line(r,933,99,918,87,ink);
    outline(r,972,48,45,113,ink);line(r,979,53,979,155,ink);
    line(r,1010,53,1010,155,ink);line(r,994,77,994,133,ink);
}
static SDL_Texture *make_font(SDL_Renderer *renderer){
    SDL_Surface *surface=SDL_CreateRGBSurfaceWithFormat(0,16*DPU_FONT_W,6*DPU_FONT_H,32,SDL_PIXELFORMAT_RGBA32);
    if(!surface)return NULL;
    SDL_FillRect(surface,NULL,SDL_MapRGBA(surface->format,255,255,255,0));
    Uint32 *pixels=(Uint32 *)surface->pixels;int pitch=surface->pitch/4;
    const int glyph_bytes=(DPU_FONT_W*DPU_FONT_H+7)/8;
    for(int g=0;g<96;g++)for(int py=0;py<DPU_FONT_H;py++)for(int px=0;px<DPU_FONT_W;px++){
        int n=py*DPU_FONT_W+px;
        if(dpu_font_bits[g*glyph_bytes+n/8]&(1<<(7-n%8))){
            int x=(g%16)*DPU_FONT_W+px,y=(g/16)*DPU_FONT_H+py;
            pixels[y*pitch+x]=SDL_MapRGBA(surface->format,255,255,255,255);
        }
    }
    SDL_Texture *texture=SDL_CreateTextureFromSurface(renderer,surface);SDL_FreeSurface(surface);
    if(texture)SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
    return texture;
}
static void text_at(App *app,int x,int y,const char *value,int scale,unsigned fill){
    SDL_Color c=rgb(fill);SDL_SetTextureColorMod(app->font,c.r,c.g,c.b);
    for(const unsigned char *p=(const unsigned char *)value;*p;p++){
        if(*p=='\n'){y+=DPU_FONT_H*scale;x=0;continue;}
        if(*p>=32&&*p<128){int g=*p-32;SDL_Rect source={(g%16)*DPU_FONT_W,(g/16)*DPU_FONT_H,DPU_FONT_W,DPU_FONT_H};SDL_Rect dest={x,y,DPU_FONT_W*scale,DPU_FONT_H*scale};SDL_RenderCopy(app->renderer,app->font,&source,&dest);}
        x+=DPU_FONT_W*scale;
    }
}
static void centered(App *app,int cx,int y,const char *value,int scale,unsigned fill){text_at(app,cx-(int)strlen(value)*DPU_FONT_W*scale/2,y,value,scale,fill);}
static void wrapped(App *app,int x,int y,const char *value,int max_chars,unsigned fill){
    char part[80];int count=0,row=0;
    while(*value&&row<2){
        count=0;
        while(value[count]&&count<max_chars)count++;
        if(value[count]&&count==max_chars){int end=count;while(end>0&&value[end]!=' ')end--;if(end>0)count=end;}
        memcpy(part,value,(size_t)count);part[count]=0;
        text_at(app,x,y+row*38,part,1,fill);value+=count;while(*value==' ')value++;row++;
    }
}
static void icon(SDL_Renderer *r,int type,int cx,int cy,unsigned ink){
    switch(type){
        case 0: /* archive tray and downward arrow */
            outline(r,cx-33,cy+16,66,24,ink);line(r,cx,cy-39,cx,cy+8,ink);
            line(r,cx-19,cy-10,cx,cy+9,ink);line(r,cx+19,cy-10,cx,cy+9,ink);
            break;
        case 1: /* document */
            outline(r,cx-27,cy-37,54,74,ink);line(r,cx-14,cy-16,cx+13,cy-16,ink);
            line(r,cx-14,cy-2,cx+13,cy-2,ink);line(r,cx-14,cy+12,cx+6,cy+12,ink);
            break;
        case 2: /* verified seal */
            ring(r,cx,cy,37,ink);line(r,cx-20,cy,cx-5,cy+16,ink);line(r,cx-5,cy+16,cx+23,cy-17,ink);
            break;
        case 3: /* restore, upward */
            outline(r,cx-33,cy+16,66,24,ink);line(r,cx,cy+16,cx,cy-35,ink);
            line(r,cx-19,cy-16,cx,cy-35,ink);line(r,cx+19,cy-16,cx,cy-35,ink);
            break;
        case 4: /* power */
            ring(r,cx,cy+2,36,ink);box(r,cx-9,cy-42,18,48,0x14283b);line(r,cx,cy-42,cx,cy-2,ink);
            break;
    }
}
static void render(App *app){
    SDL_Renderer *r=app->renderer;color(r,0x07131f);SDL_RenderClear(r);
    backdrop(r);
    box(r,0,0,W,12,0x24c8d4);box(r,0,12,W,175,0x0b1e2e);
    header_art(r);
    /* Original disc/database mark. */
    ring(r,104,100,49,0x24c8d4);ring(r,104,100,18,0x24c8d4);
    box(r,137,67,35,67,0x0b1e2e);line(r,147,73,181,73,0x24c8d4);
    line(r,147,99,181,99,0x24c8d4);line(r,147,125,181,125,0x24c8d4);
    text_at(app,214,42,"PS5-DPU",2,0xf2f8fa);
    text_at(app,216,112,"DISC DRIVE DATA BACKUP",1,0x9bbac6);
    char header[64];int storage=dpu_selected_storage();
    snprintf(header,sizeof(header),"STORAGE %s",app->devices[storage].label);
    text_at(app,1050,59,header,1,0x7bdde2);
    text_at(app,1050,105,app->verbose?"VERBOSE ON":"VERBOSE OFF",1,app->verbose?0x75e8cb:0x819aa8);
    char fw[80];snprintf(fw,sizeof(fw),"FW %s %s",app->firmware.version,app->firmware.source);
    text_at(app,1050,145,fw,1,0x88aebc);
    for(int i=0;i<DPU_DEVICE_COUNT;i++){
        int x=76+i*132;int mounted=app->devices[i].mounted,chosen=i==storage;
        box(r,x,202,122,39,mounted?0x174a4a:0x13212d);
        outline(r,x,202,122,39,chosen?0x69e4e5:mounted?0x377077:0x2b3c48);
        centered(app,x+61,205,app->devices[i].label,1,mounted?0xe1fbf8:0x67808d);
    }
    for(int i=0;i<CARD_COUNT;i++){
        int x=78+i*292,y=255,w=276,h=350;int chosen=i==app->selected;
        box(r,x+8,y+10,w,h,0x06101b);faded_box(r,x,y,w,h,chosen?0x19394c:0x122838,188);
        outline(r,x,y,w,h,chosen?0x42d6db:0x2d4757);box(r,x,y,6,h,chosen?0x42d6db:0x31586a);
        box(r,x+84,y+37,108,108,chosen?0x205065:0x19394c);
        icon(r,i,x+138,y+91,chosen?0x75eef1:0xa8c2ca);
        centered(app,x+138,y+179,labels[i],1,chosen?0xffffff:0xdbe9ed);
        line(r,x+36,y+229,x+w-36,y+229,chosen?0x377d8a:0x304b5b);
        centered(app,x+138,y+251,descriptions[i][0],1,0x93b2bf);
        centered(app,x+138,y+289,descriptions[i][1],1,0x93b2bf);
        if(chosen)box(r,x+101,y+h-7,74,7,0x4de1e3);
    }
    box(r,78,638,1444,194,0x0e2535);outline(r,78,638,1444,194,0x315466);
    box(r,78,638,6,194,app->status_error?0xff8b78:0x4cddbf);
    text_at(app,112,652,"STATUS",1,app->status_error?0xffb0a1:0x72dfc8);
    /* The messages are kept shorter than the 62-character panel width. */
    wrapped(app,112,695,app->status,63,0xe1eef1);
    if(app->verbose&&app->files[0])wrapped(app,112,773,app->files,63,0xa7c5d0);
    text_at(app,78,850,"L1/R1 STORAGE   TRIANGLE VERBOSE   CROSS RUN   CIRCLE QUIT",1,0x7899a8);
    SDL_RenderPresent(r);
}
static void set_files(App *app){
    app->files[0]=0;int n=0;
    for(int i=0;i<app->archive.count&&i<3;i++){
        const char *name=app->archive.files[i].name;
        int wrote=snprintf(app->files+n,sizeof(app->files)-(size_t)n,"%s%s %.8s",i?" | ":"FILES ",name,app->archive.files[i].sha256);
        if(wrote<0||wrote>=(int)(sizeof(app->files)-(size_t)n))break;
        n+=wrote;
    }
}
static void choose_storage(App *app,int index){
    if(index<0||index>=DPU_DEVICE_COUNT)return;
    if(!app->devices[index].mounted){snprintf(app->status,sizeof(app->status),"%s is not mounted. Choose a lit storage tab.",app->devices[index].label);app->status_error=1;return;}
    dpu_select_storage(index);app->armed=0;app->files[0]=0;app->status_error=0;
    snprintf(app->status,sizeof(app->status),"Selected %s at %s.",app->devices[index].label,app->devices[index].mount);
}
static void cycle_storage(App *app,int step){
    int start=dpu_selected_storage();
    for(int i=1;i<=DPU_DEVICE_COUNT;i++){
        int candidate=(start+step*i+DPU_DEVICE_COUNT*2)%DPU_DEVICE_COUNT;
        if(app->devices[candidate].mounted){choose_storage(app,candidate);return;}
    }
}
static void select_action(App *app,int index){
    if(index<0||index>=CARD_COUNT)return;
    if(index!=app->selected&&app->armed){
        app->armed=0;app->status_error=0;
        snprintf(app->status,sizeof(app->status),"Confirmation cancelled. Choose an action.");
    }
    app->selected=index;
}
static void activate(App *app){
    int action=app->selected;
    Uint32 now=SDL_GetTicks();
    /* One physical press may yield both joystick and controller events. */
    if(app->last_activation&&now-app->last_activation<250)return;
    app->last_activation=now?now:1;
    if(!app->armed||app->armed_action!=action||now>app->arm_until){
        app->armed=1;app->armed_action=action;app->arm_until=now+10000;
        app->status_error=action==3;
        if(action==3)
            snprintf(app->status,sizeof(app->status),"Are you sure you want to %s? Same console only. Press again in 10s.",labels[action]);
        else
            snprintf(app->status,sizeof(app->status),"Are you sure you want to %s? Press again in 10s.",labels[action]);
        app->files[0]=0;return;
    }
    app->armed=0;app->status_error=0;app->files[0]=0;
    if(action==4){app->running=0;return;}
    dpu_discover(app->devices);
    if(!app->devices[dpu_selected_storage()].mounted){snprintf(app->status,sizeof(app->status),"Selected storage is not mounted.");app->status_error=1;return;}
    snprintf(app->status,sizeof(app->status),"Working...");render(app);
    int rc=0;
    if(action==0)rc=dpu_backup(&app->archive,app->status,sizeof(app->status));
    else if(action==1)rc=dpu_read(&app->archive,app->status,sizeof(app->status));
    else if(action==2)rc=dpu_verify(&app->archive,app->status,sizeof(app->status));
    else rc=dpu_restore(&app->archive,app->status,sizeof(app->status));
    app->status_error=rc!=0;
    if(!rc)set_files(app);
}
int main(int argc,char **argv){
    if(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_JOYSTICK|SDL_INIT_GAMECONTROLLER)!=0){fprintf(stderr,"SDL_Init: %s\n",SDL_GetError());return 1;}
    App app;memset(&app,0,sizeof(app));app.running=1;
    dpu_discover(app.devices);
    dpu_detect_firmware(&app.firmware);
    for(int i=0;i<DPU_DEVICE_COUNT;i++)if(app.devices[i].mounted){dpu_select_storage(i);break;}
    snprintf(app.status,sizeof(app.status),"Choose storage, then BACKUP, READ, VERIFY, or RESTORE.");
    app.window=SDL_CreateWindow("PS5-DPU",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,W,H,SDL_WINDOW_SHOWN|SDL_WINDOW_RESIZABLE);
    if(!app.window){fprintf(stderr,"SDL_CreateWindow: %s\n",SDL_GetError());SDL_Quit();return 1;}
    app.renderer=SDL_CreateRenderer(app.window,-1,SDL_RENDERER_ACCELERATED|SDL_RENDERER_PRESENTVSYNC);
    if(!app.renderer)app.renderer=SDL_CreateRenderer(app.window,-1,SDL_RENDERER_SOFTWARE);
    if(!app.renderer){fprintf(stderr,"SDL_CreateRenderer: %s\n",SDL_GetError());SDL_DestroyWindow(app.window);SDL_Quit();return 1;}
    SDL_RenderSetLogicalSize(app.renderer,W,H);
    app.font=make_font(app.renderer);
    if(!app.font){fprintf(stderr,"Font: %s\n",SDL_GetError());SDL_DestroyRenderer(app.renderer);SDL_DestroyWindow(app.window);SDL_Quit();return 1;}
    SDL_Joystick *joystick=NULL;
    if(SDL_NumJoysticks()>0)joystick=SDL_JoystickOpen(0);
    if(argc==3&&strcmp(argv[1],"--screenshot")==0){
        render(&app);
        SDL_Surface *shot=SDL_CreateRGBSurfaceWithFormat(0,W,H,32,SDL_PIXELFORMAT_RGBA32);
        if(shot){
            if(SDL_RenderReadPixels(app.renderer,NULL,shot->format->format,shot->pixels,shot->pitch)==0)
                SDL_SaveBMP(shot,argv[2]);
            SDL_FreeSurface(shot);
        }
        app.running=0;
    }
    while(app.running){
        if(SDL_GetTicks()>app.next_scan){dpu_discover(app.devices);app.next_scan=SDL_GetTicks()+3000;}
        if(app.armed&&SDL_GetTicks()>app.arm_until){app.armed=0;snprintf(app.status,sizeof(app.status),"Confirmation timed out.");app.status_error=0;}
        SDL_Event event;
        while(SDL_PollEvent(&event)){
            if(event.type==SDL_QUIT){select_action(&app,4);activate(&app);}
            if(event.type==SDL_KEYDOWN){
                SDL_Keycode key=event.key.keysym.sym;
                if(key==SDLK_LEFT)select_action(&app,(app.selected+CARD_COUNT-1)%CARD_COUNT);
                if(key==SDLK_RIGHT)select_action(&app,(app.selected+1)%CARD_COUNT);
                if(key==SDLK_PAGEUP)cycle_storage(&app,-1);
                if(key==SDLK_PAGEDOWN)cycle_storage(&app,1);
                if(key==SDLK_v){app.verbose=!app.verbose;set_files(&app);}
                if(!event.key.repeat&&(key==SDLK_RETURN||key==SDLK_SPACE))activate(&app);
                if(!event.key.repeat&&key==SDLK_ESCAPE){select_action(&app,4);activate(&app);}
            }
            if(event.type==SDL_JOYBUTTONDOWN){
                if(event.jbutton.button==0)activate(&app); /* Cross */
                if(event.jbutton.button==1){select_action(&app,4);activate(&app);} /* Circle */
                if(event.jbutton.button==13)select_action(&app,(app.selected+CARD_COUNT-1)%CARD_COUNT);
                if(event.jbutton.button==14)select_action(&app,(app.selected+1)%CARD_COUNT);
                if(event.jbutton.button==9)cycle_storage(&app,-1);
                if(event.jbutton.button==10)cycle_storage(&app,1);
                if(event.jbutton.button==3){app.verbose=!app.verbose;set_files(&app);}
            }
            if(event.type==SDL_CONTROLLERBUTTONDOWN){
                if(event.cbutton.button==SDL_CONTROLLER_BUTTON_A)activate(&app);
                if(event.cbutton.button==SDL_CONTROLLER_BUTTON_B){select_action(&app,4);activate(&app);}
                if(event.cbutton.button==SDL_CONTROLLER_BUTTON_DPAD_LEFT)select_action(&app,(app.selected+CARD_COUNT-1)%CARD_COUNT);
                if(event.cbutton.button==SDL_CONTROLLER_BUTTON_DPAD_RIGHT)select_action(&app,(app.selected+1)%CARD_COUNT);
                if(event.cbutton.button==SDL_CONTROLLER_BUTTON_LEFTSHOULDER)cycle_storage(&app,-1);
                if(event.cbutton.button==SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)cycle_storage(&app,1);
                if(event.cbutton.button==SDL_CONTROLLER_BUTTON_Y){app.verbose=!app.verbose;set_files(&app);}
            }
            if(event.type==SDL_MOUSEBUTTONDOWN&&event.button.button==SDL_BUTTON_LEFT){
                float fx,fy;SDL_RenderWindowToLogical(app.renderer,event.button.x,event.button.y,&fx,&fy);
                int x=(int)fx,y=(int)fy;
                if(y>=202&&y<241)for(int i=0;i<DPU_DEVICE_COUNT;i++)if(x>=76+i*132&&x<198+i*132){choose_storage(&app,i);break;}
                if(x>=1040&&y>=96&&y<145){app.verbose=!app.verbose;set_files(&app);}
                if(y>=255&&y<605)for(int i=0;i<CARD_COUNT;i++)if(x>=78+i*292&&x<354+i*292){select_action(&app,i);activate(&app);break;}
            }
        }
        render(&app);SDL_Delay(16);
    }
    if(joystick)SDL_JoystickClose(joystick);
    SDL_DestroyTexture(app.font);SDL_DestroyRenderer(app.renderer);SDL_DestroyWindow(app.window);SDL_Quit();return 0;
}
