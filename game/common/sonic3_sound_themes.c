#include "sonic3_sound_themes.h"
#include "sonic3_sound_driver.h"
#include "sonic3_cd_themes.h"
#include "scd_import.h"
#include "host_atomic_file.h"
#include "sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>

S3ThemeSelection s3_themes[S3_MUSIC_COUNT];
static uint64_t cd_available;
static int cd_preparation_failed;
static int group_on[S3_MUSIC_GROUPS]={1,1,1};
/* Data Select moved from the campaign to Shared. Retain its saved campaign
 * switch until the player deliberately changes the Shared section. */
static int data_group_on=1;
#define TRACK(symbol,id,...) id,
const char *const s3_theme_ids[]={
#include "sonic3_music_catalog.inc"
};
#undef TRACK
#define TRACK(symbol,id,label,...) label,
const char *const s3_theme_names[]={
#include "sonic3_music_catalog.inc"
};
#undef TRACK
typedef struct MusicRow {unsigned group,target;const char *section;unsigned choices;} MusicRow;
enum {LIFE,OVER,CONTINUE,CLEAR,INVINCIBLE,DROWN,BOSS,MINIBOSS,TITLE,PROTOTYPE,MENU,CREDITS,KNUCKLES,FINAL,SPECIAL,DATA,SKY,SUPER,EMERALD,DEATH_EGG,SLOTS};
#define TRACK(symbol,id,label,group,section,target,choices) {group,target,section,choices},
static const MusicRow rows[]={
#include "sonic3_music_catalog.inc"
};
#undef TRACK
const char *const s3_donor_ids[]={"s1","s2","s2-aug","s2-wai","s3-proto","s3","sk","cd-us"};
const char *const s3_donor_names[]={"Sonic 1","Sonic 2","Sonic 2 (Aug 21, 1992 prototype)","Sonic 2 (Simon Wai prototype)","Sonic 3 (Nov 3, 1993 prototype)","Sonic 3","Sonic & Knuckles","Sonic CD (US)"};
static const S3ThemeChoice choices[][8]={
    {{"s1-s2","Sonic 1 / Sonic 2",S3_DONOR_S1},{"s3-proto","Sonic 3 prototype",S3_DONOR_PROTO},{"s3","Sonic 3",S3_DONOR_S3},{"sk","Sonic & Knuckles",S3_DONOR_SK}},
    {{"s1-s2","Sonic 1 / Sonic 2",S3_DONOR_S1},{"s3k","Sonic 3 & Knuckles",-1},{"cd-us","Sonic CD (US)",S3_DONOR_CD_US}},
    {{"s1-s2","Sonic 1 / Sonic 2",S3_DONOR_S1},{"s3","Sonic 3",S3_DONOR_S3},{"sk","Sonic & Knuckles",S3_DONOR_SK},{"s2","Sonic 2 (2P Results)",S3_DONOR_S2},{"s2-wai","Sonic 2 Simon Wai prototype (2P Results)",S3_DONOR_WAI}},
    {{"s1-s2","Sonic 1 / Sonic 2",S3_DONOR_S1},{"s2-wai","Sonic 2 Simon Wai prototype",S3_DONOR_WAI},{"s3-proto","Sonic 3 prototype",S3_DONOR_PROTO},{"s3k","Sonic 3 & Knuckles",-1},{"cd-us","Sonic CD (US)",S3_DONOR_CD_US}},
    {{"s1","Sonic 1",S3_DONOR_S1},{"s2-aug","Sonic 2 Aug 21, 1992 prototype",S3_DONOR_AUG},{"s2","Sonic 2",S3_DONOR_S2},{"s3","Sonic 3",S3_DONOR_S3},{"sk","Sonic & Knuckles",S3_DONOR_SK},{"cd-us","Sonic CD (US)",S3_DONOR_CD_US},{"s3-proto","Unused November 1993 prototype theme",S3_DONOR_PROTO},{"s2-wai","Simon Wai prototype: Invincibility / Super Sonic",S3_DONOR_WAI}},
    {{"s1-s2","Sonic 1 / Sonic 2",S3_DONOR_S1},{"s3-proto","Sonic 3 prototype",S3_DONOR_PROTO},{"s2-wai","Simon Wai prototype (Level Select)",S3_DONOR_WAI},{"s2-aug","Aug 21 prototype (Death Egg)",S3_DONOR_AUG}},
    {{"s1","Sonic 1",S3_DONOR_S1},{"s2","Sonic 2",S3_DONOR_S2},{"s2-wai","Sonic 2 Simon Wai prototype",S3_DONOR_WAI},{"s3","Sonic 3 / Sonic & Knuckles",-1},{"s3-proto","Sonic 3 prototype",S3_DONOR_PROTO},{"cd-us","Sonic CD (US)",S3_DONOR_CD_US},{"s2-aug","Aug 21 prototype (Chemical Plant)",S3_DONOR_AUG}},
    {{"s1","Sonic 1",S3_DONOR_S1},{"s2","Sonic 2",S3_DONOR_S2},{"s2-wai","Sonic 2 Simon Wai prototype",S3_DONOR_WAI},{"s3","Sonic 3",S3_DONOR_S3},{"sk","Sonic & Knuckles",S3_DONOR_SK},{"s3-proto","Sonic 3 prototype",S3_DONOR_PROTO},{"cd-us","Sonic CD (US)",S3_DONOR_CD_US},{"s2-aug","Aug 21 prototype (Chemical Plant)",S3_DONOR_AUG}},
    {{"s3","Sonic 3",S3_DONOR_S3},{"sk","Sonic & Knuckles",S3_DONOR_SK},{"s3-proto","Sonic 3 prototype",S3_DONOR_PROTO}},
    {{"s3-proto","Sonic 3 prototype",S3_DONOR_PROTO}},
    {{"s3","Retail (Sonic 3)",S3_DONOR_S3},{"s3-proto","Prototype (November 3, 1993)",S3_DONOR_PROTO},{"s2","Sonic 2 Options",S3_DONOR_S2},{"s2-wai","Sonic 2 Simon Wai Level Select",S3_DONOR_WAI}},
    {{"s3","Sonic 3 (Retail)",S3_DONOR_S3},{"sk","Sonic & Knuckles (Retail)",S3_DONOR_SK},{"s3-proto","Sonic 3 Prototype",S3_DONOR_PROTO}},
    {{"s3","Sonic 3",S3_DONOR_S3},{"s3-proto","Sonic 3 prototype",S3_DONOR_PROTO},{"sk","Sonic & Knuckles",S3_DONOR_SK}},
    {{"s1","Sonic 1",S3_DONOR_S1},{"s2","Sonic 2",S3_DONOR_S2},{"s2-wai","Sonic 2 Simon Wai prototype",S3_DONOR_WAI},{"s3","Sonic 3",S3_DONOR_S3},{"sk","Sonic & Knuckles",S3_DONOR_SK},{"s3-proto","Sonic 3 prototype",S3_DONOR_PROTO},{"cd-us","Sonic CD (US)",S3_DONOR_CD_US}},
    {{"s3-proto","Sonic 3 prototype",S3_DONOR_PROTO},{"s2","Sonic 2",S3_DONOR_S2},{"s2-wai","Sonic 2 Simon Wai prototype",S3_DONOR_WAI},{"s1","Sonic 1",S3_DONOR_S1}},
    {{"s3-proto","Sonic 3 prototype",S3_DONOR_PROTO},{"s3","Sonic 3",S3_DONOR_S3},{"sk","Sonic & Knuckles",S3_DONOR_SK},{"s2","Sonic 2 Options",S3_DONOR_S2},{"s2-wai","Sonic 2 Simon Wai Level Select",S3_DONOR_WAI}},
    {{"s3-proto","Sonic 3 prototype",S3_DONOR_PROTO},{"s3","Sonic 3 (unused)",S3_DONOR_S3}},
    {{"s3-proto","Unused November 1993 prototype theme",S3_DONOR_PROTO},{"s2","Sonic 2 Super Sonic",S3_DONOR_S2},{"s2-wai","Simon Wai prototype: Invincibility / Super Sonic",S3_DONOR_WAI}},
    {{"s1-s2","Sonic 1 / Sonic 2",S3_DONOR_S1}},
    {{"s3-proto","Sonic 3 prototype",S3_DONOR_PROTO},{"s2-wai","Sonic 2 Simon Wai Death Egg",S3_DONOR_WAI},{"s2","Sonic 2 Death Egg",S3_DONOR_S2}},
    {{"s3-proto","Sonic 3 prototype",S3_DONOR_PROTO},{"s1","Sonic 1 Special Stage",S3_DONOR_S1}},
};
static const unsigned counts[]={4,3,5,5,8,4,7,8,3,1,4,3,3,7,4,5,2,3,1,3,2};
static const char *const hashes[]={
    "46160baa06362c711c9f1a5017cb7371026444936c8af5e93a78996cf32ff2a6",
    "193bc4064ce0daf27ea9e908ed246d87ec576cc294833badebb590b6ad8e8f6b",
    "cd1f37fb244f200531b5c93378115fcf2f665fa78ba41548a10bff0ee64f0473",
    "c2e63635703e4dac7b0a2bb383abe5a001c128ab8ab98d33519c31d75b59cc8d",
    "ace6af3187c1c2da4e71a1c24fb81f2529cb25057f093f5cb5389842a90d4abf",
    "d6404843c5ba32486f4c8c744acb7e1932069376960d886b1de37969787d3f9c",
    "6e12e6b33c26ebfcd0be433251d21cf6284eafe9f71b027bda3767ae59affec1"};
static const size_t sizes[]={0x80000,0x100000,0x100000,0x100000,0x200000,0x200000,0x200000};
static char file[1200],library_settings[1200],paths[S3_DONOR_COUNT][1024],error[256];
static int verified[S3_DONOR_COUNT],host_s3,host_combined;
static char prototype_alias[1024],cd_original[1024],cd_offered[1024];
static char cd_outputs[6][1200];
static int prototype_from_alias;
#include "sonic3_custom_music.inc"
const char *s3_themes_error(void){return error;}
void s3_themes_clear_error(void){*error=0;}
const char *s3_donor_path(unsigned d){return d==S3_DONOR_PROTO&&prototype_from_alias?prototype_alias:d<S3_DONOR_COUNT?paths[d]:"";}
int s3_donor_verified(unsigned d){return d<S3_DONOR_COUNT && verified[d];}
static void read_cd_original(void)
{
    FILE *f=fopen(paths[S3_DONOR_CD_US],"rb");if(!f)return;
    char line[1400],original[1024]="",outputs[6][1200]={{0}};
    unsigned lines=0,count=0;int format=0,donor=0,source=0,ok=1;
    while(fgets(line,sizeof line,f)){
        if(++lines>24){ok=0;break;}line[strcspn(line,"\r\n")]=0;
        if(!strcmp(line,"format=1"))format=1;
        if(!strcmp(line,"donor=cd-us"))donor=1;
        if(!strncmp(line,"source_path=",12)){
            const char *path=line+12;
            if(source++ || !*path || strlen(path)>=sizeof original){ok=0;break;}
            snprintf(original,sizeof original,"%s",path);
        }
        char *value=strchr(line,'=');int recording=0;
        static const unsigned cd_tracks[]={S3_THEME_OVER,S3_THEME_CLEAR,S3_THEME_INVINCIBLE,
            S3_MUSIC_BOSS,S3_MUSIC_MINIBOSS,S3_MUSIC_FINAL};
        if(value)for(unsigned i=0;i<6;i++){
            const char *id=s3_theme_ids[cd_tracks[i]];size_t length=strlen(id);
            if((size_t)(value-line)==length+5&&!strncmp(line,id,length)&&!strncmp(line+length,".path",5))recording=1;
        }
        if(recording&&count<6){
            const char *relative=value+1;
            /* Only retain names within the existing donor cache for cheap
             * output stamps. The full audio validator checks their hashes. */
            if(!strncmp(relative,"cd-us-",6)&&!strstr(relative,"..")&&!strchr(relative,'\\')){
                snprintf(outputs[count],sizeof outputs[count],"%s",paths[S3_DONOR_CD_US]);
                char *a=strrchr(outputs[count],'/'),*b=strrchr(outputs[count],'\\');if(!a||(b&&b>a))a=b;
                size_t prefix=a?(size_t)(a-outputs[count])+1:0;
                if(prefix+strlen(relative)<sizeof outputs[count]){
                    snprintf(outputs[count]+prefix,sizeof outputs[count]-prefix,"%s",relative);++count;
                }
            }
        }
    }
    if(ferror(f))ok=0;fclose(f);
    /* Keep remembered originals/output names if only disposable metadata went
     * missing. Legacy manifests still supply output names without a locator. */
    if(ok&&format&&donor){
        memcpy(cd_outputs,outputs,sizeof cd_outputs);
        if(source==1)snprintf(cd_original,sizeof cd_original,"%s",original);
    }
}
void s3_themes_offer_cd_source(const char *path)
{
    if(!path || strlen(path)>=sizeof cd_offered || strpbrk(path,"\r\n"))return;
    snprintf(cd_offered,sizeof cd_offered,"%s",path);
}
const char *s3_theme_cd_source(void)
{
    if(*cd_original&&s3_import_source_revision(cd_original))return cd_original;
    if(*cd_offered&&s3_import_source_revision(cd_offered))return cd_offered;
    return *cd_original?cd_original:cd_offered;
}
int s3_theme_cd_source_available(void){return s3_import_source_revision(s3_theme_cd_source())!=0;}
int s3_theme_cd_preparation_failed(void){return cd_preparation_failed;}
static unsigned long long music_stamp(unsigned long long hash,unsigned long long value)
{return (hash^value)*UINT64_C(1099511628211);}
unsigned long long s3_themes_input_revision(void)
{
    unsigned long long hash=UINT64_C(1469598103934665603);
    for(unsigned g=0;g<S3_MUSIC_GROUPS;g++)hash=music_stamp(hash,(unsigned)group_on[g]);
    hash=music_stamp(hash,(unsigned)data_group_on);
    hash=music_stamp(hash,s3_import_tool_revision());
    for(unsigned t=0;t<S3_MUSIC_COUNT;t++){
        hash=music_stamp(hash,(unsigned)s3_themes[t].enabled);
        hash=music_stamp(hash,(unsigned)s3_themes[t].choice);
        if(s3_music_available(t)&&s3_themes[t].enabled&&s3_theme_donor(t)==S3_DONOR_CD_US)
            hash=music_stamp(hash,s3_import_source_revision(s3_theme_cd_source()));
    }
    return hash;
}
unsigned long long s3_themes_media_revision(void)
{
    unsigned long long hash=s3_themes_input_revision();
    int cd=0;
    for(unsigned t=0;t<S3_MUSIC_COUNT;t++){
        hash=music_stamp(hash,(unsigned)s3_themes[t].enabled);
        hash=music_stamp(hash,(unsigned)s3_themes[t].choice);
        if(!s3_music_available(t)||!s3_themes[t].enabled)continue;
        if(s3_music_custom(t)){
            hash=music_stamp(hash,s3_import_source_revision(s3_custom_path(t)));
            hash=music_stamp(hash,s3_import_source_revision(s3_custom_data(t)));
        }else{
            int d=s3_theme_donor(t);
            if(d>=0&&d<S3_DONOR_COUNT)hash=music_stamp(hash,s3_import_source_revision(s3_donor_path((unsigned)d)));
            const S3ThemeChoice *choice=s3_theme_choice(t,(unsigned)s3_themes[t].choice);
            if(!strcmp(choice->id,"s1-s2"))for(unsigned source=S3_DONOR_S1;source<=S3_DONOR_S2;source++)
                hash=music_stamp(hash,s3_import_source_revision(s3_donor_path(source)));
            if(d==S3_DONOR_CD_US)cd=1;
        }
    }
    if(cd){
        hash=music_stamp(hash,s3_import_source_revision(s3_theme_cd_source()));
        for(unsigned i=0;i<6;i++)hash=music_stamp(hash,s3_import_source_revision(cd_outputs[i]));
    }
    return hash;
}
int s3_theme_choices(unsigned t){return t<S3_MUSIC_COUNT?(int)counts[rows[t].choices]+(t!=S3_MUSIC_EMERALD):0;}
const S3ThemeChoice *s3_theme_choice(unsigned t,unsigned c){static const S3ThemeChoice custom={"custom","Custom music",S3_DONOR_CUSTOM};return t>=S3_MUSIC_COUNT?NULL:c==counts[rows[t].choices]&&t!=S3_MUSIC_EMERALD?&custom:c<counts[rows[t].choices]?&choices[rows[t].choices][c]:NULL;}
unsigned s3_music_group(unsigned t)
{return t<S3_MUSIC_COUNT?(host_combined&&rows[t].group==S3_MUSIC_SANDK?S3_MUSIC_SONIC3:rows[t].group):S3_MUSIC_GROUPS;}
const char *s3_music_section(unsigned t){return t<S3_MUSIC_COUNT?rows[t].section:"";}
unsigned s3_music_target(unsigned t)
{
    if(t==S3_MUSIC_MINIBOSS && host_s3)return 0x2E;
    return (t==S3_MUSIC_CREDITS&&!host_s3)||t==S3_MUSIC_SUPER?0x33:t<S3_MUSIC_COUNT?rows[t].target:0;
}
int s3_music_available(unsigned t)
{return s3_sound_available()&&t<S3_MUSIC_COUNT&&((t!=S3_MUSIC_SUPER && t!=S3_MUSIC_MINIBOSS_ALT)||host_s3)&&(!rows[t].group||(rows[t].group==S3_MUSIC_SONIC3?(host_s3||host_combined):!host_s3));}
int s3_music_active(unsigned t)
{
    return s3_music_available(t) && (t==S3_MUSIC_DATA ? data_group_on : group_on[rows[t].group]) &&
        s3_themes[t].enabled && s3_theme_ready(t);
}
unsigned s3_music_source(unsigned t,unsigned donor)
{
    static const unsigned s1[]={7,14,15,13,6,17,11,11,9};
    static const unsigned s2[]={23,26,27,25,22,30,18,18,24};
    if(t>=S3_MUSIC_COUNT)return 0;
    /* The alternate slot has the same donor arrangements but a distinct host request. */
    if(t==S3_MUSIC_MINIBOSS_ALT)t=S3_MUSIC_MINIBOSS;
    if(t==S3_THEME_CONTINUE){
        /* The existing shared Continue song and the 2P Results songs use
         * different playlist entries on the same Sonic 2 cartridges. */
        const S3ThemeChoice *choice=s3_theme_choice(t,(unsigned)s3_themes[t].choice);
        if(choice && donor==S3_DONOR_S2 && !strcmp(choice->id,"s2"))return 0;
        if(choice && donor==S3_DONOR_WAI && !strcmp(choice->id,"s2-wai"))return 19;
    }
    if(donor<=S3_DONOR_WAI){
        /* Explicit arrangement choices use the zone/menu entries. The
         * prototypes' ordinary event slots contain different sequences. */
        if(t==S3_MUSIC_DROWN && (donor==S3_DONOR_WAI || donor==S3_DONOR_AUG))return 9;
        if((t==S3_MUSIC_BOSS || t==S3_MUSIC_MINIBOSS) && donor==S3_DONOR_AUG)return 13;
        if(t==S3_MUSIC_DEZ1 || t==S3_MUSIC_DEZ2)return donor==S3_DONOR_WAI?7:9;
        if(t==S3_MUSIC_EMERALD)return donor==S3_DONOR_S1?18:donor==S3_DONOR_S2?29:0;
        if(t==S3_MUSIC_SUPER)return donor==S3_DONOR_WAI?20:donor==S3_DONOR_S2?21:0;
        if((t==S3_MUSIC_SPECIAL || t==S3_MUSIC_SLOTS) && donor==S3_DONOR_S1)return 8;
        if(t==S3_MUSIC_SPECIAL && donor==S3_DONOR_S2)return 17;
        if((t==S3_MUSIC_DATA || t==S3_MUSIC_COMPETITION) && donor==S3_DONOR_S2)return 16;
        /* Simon Wai's own playlist: Special Stage $89, Level Select $8A.
         * These entries precede the retail revision's Options/SS slots. */
        if(t==S3_MUSIC_SPECIAL && donor==S3_DONOR_WAI)return 8;
        if((t==S3_MUSIC_DATA || t==S3_MUSIC_COMPETITION) && donor==S3_DONOR_WAI)return 9;
        /* Each revision's native playlist is authoritative: the Wai $93
         * entry is an early EHZ 2P song, while its boss is native $8E. */
        if(t==S3_MUSIC_FINAL)return donor==S3_DONOR_S1?12:donor==S3_DONOR_WAI?11:19;
        if(donor==S3_DONOR_WAI){
            if(t==S3_MUSIC_BOSS||t==S3_MUSIC_MINIBOSS)return 13;
            if(t==S3_THEME_INVINCIBLE)return 20;
        }
        return t<9?(donor==S3_DONOR_S1?s1[t]:s2[t]):0;
    }
    if(t==S3_MUSIC_MINIBOSS)return donor==S3_DONOR_S3?0x2E:0x18;
    if(t==S3_THEME_INVINCIBLE&&donor==S3_DONOR_PROTO)return 0x2E;
    if(t==S3_MUSIC_CREDITS)return donor==S3_DONOR_SK?0x33:0x26;
    if(t==S3_MUSIC_SUPER)return donor==S3_DONOR_PROTO?0x2E:0x32;
    return rows[t].target;
}
static int donor_identity(const uint8_t *rom,size_t size)
{
    uint8_t hash[32];char hex[65];recompui_sha256_compute(rom,size,hash);
    for(unsigned i=0;i<32;i++)snprintf(hex+2*i,3,"%02x",hash[i]);
    for(unsigned i=0;i<S3_ROM_DONOR_COUNT;i++)if(size==sizes[i]&&!strcmp(hex,hashes[i]))return (int)i;
    return -1;
}
uint8_t *s3_donor_read(unsigned d,size_t *size)
{
    if(d>=S3_ROM_DONOR_COUNT){if(d<S3_DONOR_COUNT){cd_available=s3_cd_donor_available(paths[d],d);verified[d]=cd_available!=0;}return NULL;}
    FILE *f=fopen(paths[d],"rb");int from_alias=0;
    if(!f && d==S3_DONOR_PROTO && *prototype_alias){f=fopen(prototype_alias,"rb");from_alias=1;}
    if(!f){verified[d]=0;return NULL;}
    uint8_t *rom=NULL;
    if(!fseek(f,0,SEEK_END) && ftell(f)==(long)sizes[d]){
        rewind(f);rom=malloc(sizes[d]);
        if(rom && fread(rom,1,sizes[d],f)!=sizes[d]){free(rom);rom=NULL;}
    }
    fclose(f);
    if(rom && donor_identity(rom,sizes[d])!=(int)d){free(rom);rom=NULL;}
    verified[d]=rom!=NULL;if(d==S3_DONOR_PROTO)prototype_from_alias=rom&&from_alias;
    if(rom&&size)*size=sizes[d];return rom;
}
void s3_theme_offer_prototype(const char *path)
{
    if(!path||!*path||strlen(path)>=sizeof prototype_alias||strpbrk(path,"\r\n"))return;
    memmove(prototype_alias,path,strlen(path)+1);size_t size;free(s3_donor_read(S3_DONOR_PROTO,&size));
}
static int host_has(int donor)
{return donor<0 || (donor==S3_DONOR_S3 && (host_s3||host_combined)) || (donor==S3_DONOR_SK && !host_s3);}
int s3_music_donor(unsigned t)
{
    if(t>=S3_MUSIC_COUNT)return -1;
    const S3ThemeChoice *c=s3_theme_choice(t,(unsigned)s3_themes[t].choice);if(!c)return -1;
    int d=c->donor;
    if(!strcmp(c->id,"s1-s2") && !verified[S3_DONOR_S1] && verified[S3_DONOR_S2])d=S3_DONOR_S2;
    return d<0?(host_s3?S3_DONOR_S3:S3_DONOR_SK):d;
}
static const char *choice_id(unsigned t,const char *id)
{
    if(!id)return id;
    if(t==S3_MUSIC_BOSS&&!strcmp(id,"sk"))return "s3";
    if(t==S3_MUSIC_MINIBOSS&&!strcmp(id,"sk-proto"))
        return host_has(S3_DONOR_SK)||verified[S3_DONOR_SK]?"sk":"s3-proto";
    return id;
}
int s3_theme_donor(unsigned t){int d=s3_music_donor(t);return host_has(d)?-1:d;}
int s3_theme_ready(unsigned t){int d=s3_theme_donor(t);if(d==S3_DONOR_CUSTOM)return s3_custom_ready(t);return t<S3_MUSIC_COUNT&&(d<0||(d==S3_DONOR_CD_US?!!(cd_available&(UINT64_C(1)<<t)):verified[d]));}
int s3_themes_enabled(void){for(unsigned t=0;t<S3_MUSIC_COUNT;t++)if(s3_music_active(t))return 1;return 0;}
int s3_theme_enable(unsigned t,int on)
{
    *error=0;if(t>=S3_MUSIC_COUNT)return 0;
    int d=s3_theme_donor(t);
    if(on && d>=0){size_t n;free(s3_donor_read((unsigned)d,&n));}
    if(on && !s3_theme_ready(t)){snprintf(error,sizeof error,"Select the original image or music file for this theme first.");return 0;}
    if(on && !s3_sound_select(1)){snprintf(error,sizeof error,"%s",s3_sound_error());return 0;}
    s3_themes[t].enabled=on!=0;if(on){group_on[rows[t].group]=1;if(t==S3_MUSIC_DATA)data_group_on=1;}return 1;
}
int s3_theme_choose(unsigned t,const char *id)
{
    *error=0;if(t>=S3_MUSIC_COUNT||!id)return 0;
    id=choice_id(t,id);
    for(unsigned c=0;c<(unsigned)s3_theme_choices(t);c++)if(!strcmp(id,s3_theme_choice(t,c)->id)){
        s3_themes[t].choice=(int)c;
        if(s3_theme_ready(t)){
            if(!s3_theme_enable(t,1))s3_themes[t].enabled=0;
        }else s3_themes[t].enabled=0;
        return 1;
    }
    snprintf(error,sizeof error,"Unknown theme choice");return 0;
}
int s3_music_group_enabled(unsigned group)
{for(unsigned t=0;t<S3_MUSIC_COUNT;t++)if(s3_music_group(t)==group&&s3_music_active(t))return 1;return 0;}
static void group_set(unsigned group,int on)
{
    /* Keep the two stored campaign switches intact on load. A deliberate
     * change to the combined campaign section controls both halves. */
    group_on[group]=on;
    if(group==S3_MUSIC_SHARED)data_group_on=on;
    if(host_combined&&group==S3_MUSIC_SONIC3)group_on[S3_MUSIC_SANDK]=on;
}
int s3_music_group_enable(unsigned group,int on)
{
    *error=0;if(group>=S3_MUSIC_GROUPS)return 0;
    if(!on){group_set(group,0);return 1;}
    unsigned selected=0,ready=0;int can_prepare=0,seen[S3_DONOR_COUNT]={0};
    for(unsigned t=0;t<S3_MUSIC_COUNT;t++)if(s3_music_group(t)==group&&s3_music_available(t)&&s3_themes[t].enabled){
        ++selected;int d=s3_theme_donor(t);if(d>=0&&d<S3_DONOR_COUNT&&!seen[d]++){size_t size;free(s3_donor_read((unsigned)d,&size));}
        if(s3_theme_ready(t))++ready;
        else if(d==S3_DONOR_CD_US&&s3_theme_cd_source_available())can_prepare=1;
    }
    if(!selected){snprintf(error,sizeof error,"Choose a replacement track first.");return 0;}
    if(!ready&&can_prepare){group_set(group,1);return 1;}
    if(!ready){snprintf(error,sizeof error,"Provide a matching image or music file for a selected track.");return 0;}
    if(!s3_sound_select(1)){snprintf(error,sizeof error,"%s",s3_sound_error());return 0;}
    group_set(group,1);return 1;
}
int s3_music_pick(unsigned t,const char *id)
{
    *error=0;if(!s3_music_available(t)||!id)return 0;
    id=choice_id(t,id);
    if(!strcmp(id,"base")){s3_themes[t].enabled=0;return 1;}
    for(unsigned c=0;c<(unsigned)s3_theme_choices(t);c++)if(!strcmp(id,s3_theme_choice(t,c)->id)){
        s3_themes[t].choice=(int)c;s3_themes[t].enabled=1;
        if(!s3_music_group_enable(s3_music_group(t),1))*error=0;
        return 1;
    }
    snprintf(error,sizeof error,"Unknown music choice");return 0;
}
void s3_themes_load(const char *settings,const char *mode)
{
    memset(s3_themes,0,sizeof s3_themes);memset(verified,0,sizeof verified);memset(cd_outputs,0,sizeof cd_outputs);cd_available=0;cd_preparation_failed=0;*error=0;*prototype_alias=*cd_original=*cd_offered=0;prototype_from_alias=0;
    for(unsigned g=0;g<S3_MUSIC_GROUPS;g++)group_on[g]=1;
    data_group_on=1;
    host_s3=!strcmp(mode,"sonic3");host_combined=!strcmp(mode,"sonic3k");
    snprintf(file,sizeof file,"%s",settings?settings:"settings.ini");
    char *a=strrchr(file,'/'),*b=strrchr(file,'\\');if(!a||(b&&b>a))a=b;
    size_t prefix=a?(size_t)(a-file)+1:0;
    snprintf(file+prefix,sizeof file-prefix,"%s-themes.ini",mode);custom_load();
    snprintf(library_settings,sizeof library_settings,"%s",settings?settings:"settings.ini");
    /* Explicit profile overrides isolate QA and portable installs. Ordinary
     * installs share one donor library across all three executables. */
    const char *shared=getenv("SONIC_SOUND_DONOR_LIBRARY");
    if(shared&&*shared&&strlen(shared)<1024&&!strpbrk(shared,"\r\n")){
        snprintf(library_settings,sizeof library_settings,"%s/settings.ini",shared);
    }else if(!getenv("GENESIS_USER_DIR")){
        char *root=SDL_GetPrefPath("GenesisRecomp","SonicSoundDonors");
        if(root){snprintf(library_settings,sizeof library_settings,"%ssettings.ini",root);SDL_free(root);}
    }
    a=strrchr(library_settings,'/');b=strrchr(library_settings,'\\');if(!a||(b&&b>a))a=b;
    prefix=a?(size_t)(a-library_settings)+1:0;
    for(unsigned d=0;d<S3_DONOR_COUNT;d++){
        snprintf(paths[d],sizeof paths[d],"%.*ssonic-sound-donors/%s.%s",(int)prefix,library_settings,s3_donor_ids[d],d<S3_ROM_DONOR_COUNT?"bin":"ini");
        size_t n;free(s3_donor_read(d,&n));
    }
    read_cd_original();
    s3_theme_offer_prototype(s3_sound_prototype_path());
    FILE *f=fopen(file,"rb");if(!f)return;
    char line[256];int invalid_choice[S3_MUSIC_COUNT]={0},data_group_explicit=0;
    while(fgets(line,sizeof line,f)){
        line[strcspn(line,"\r\n")]=0;
        char *value=strchr(line,'=');if(!value)continue;*value++=0;
        if(!strcmp(line,"data-select.group-enabled")){data_group_on=!strcmp(value,"1");data_group_explicit=1;}
        for(unsigned g=0;g<S3_MUSIC_GROUPS;g++){
            char key[64];snprintf(key,sizeof key,"group.%u.enabled",g);
            if(!strcmp(key,line))group_on[g]=!strcmp(value,"1");
        }
        for(unsigned t=0;t<S3_MUSIC_COUNT;t++){
            char key[80];snprintf(key,sizeof key,"%s.enabled",s3_theme_ids[t]);
            if(!strcmp(key,line))s3_themes[t].enabled=!strcmp(value,"1");
            snprintf(key,sizeof key,"%s.choice",s3_theme_ids[t]);
            if(!strcmp(key,line)){
                invalid_choice[t]=1;
                const char *id=choice_id(t,value);
                for(unsigned c=0;c<(unsigned)s3_theme_choices(t);c++)if(!strcmp(id,s3_theme_choice(t,c)->id)){
                    s3_themes[t].choice=(int)c;invalid_choice[t]=0;break;
                }
            }
        }
    }
    fclose(f);
    if(!data_group_explicit)data_group_on=group_on[S3_MUSIC_SONIC3];
    for(unsigned t=0;t<S3_MUSIC_COUNT;t++)if(invalid_choice[t])s3_themes[t].enabled=0;
}
int s3_themes_save(void)
{
    char text[S3_MUSIC_COUNT*160+256];size_t used=0;
    for(unsigned g=0;g<S3_MUSIC_GROUPS;g++)used+=(size_t)snprintf(text+used,sizeof text-used,"group.%u.enabled=%d\n",g,group_on[g]);
    used+=(size_t)snprintf(text+used,sizeof text-used,"data-select.group-enabled=%d\n",data_group_on);
    for(unsigned t=0;t<S3_MUSIC_COUNT;t++)used+=(size_t)snprintf(text+used,sizeof text-used,"%s.enabled=%d\n%s.choice=%s\n",s3_theme_ids[t],s3_themes[t].enabled,s3_theme_ids[t],s3_theme_choice(t,(unsigned)s3_themes[t].choice)->id);
    if(!genesis_atomic_file_store(file,text,used)){snprintf(error,sizeof error,"Unable to save sound themes");return 0;}
    return 1;
}
static void refresh_selected_music(void)
{
    /* Verify before asking which replacements are active. A missing or older
     * optional library uses Stock, without changing the saved track/group
     * choices or preventing the base game from starting. */
    int seen[S3_DONOR_COUNT]={0};
    for(unsigned t=0;t<S3_MUSIC_COUNT;t++)if(s3_music_available(t)&&s3_themes[t].enabled){
        if(s3_music_custom(t)){
            CustomMusic next={0};
            if(custom_read(custom_music[t].manifest,&next))custom_music[t]=next;
            else custom_music[t].ready=0;
        }else{
            const S3ThemeChoice *choice=s3_theme_choice(t,(unsigned)s3_themes[t].choice);
            int d=choice->donor;
            if(!strcmp(choice->id,"s1-s2")){
                for(unsigned source=S3_DONOR_S1;source<=S3_DONOR_S2;source++)if(!seen[source]++){
                    size_t size;free(s3_donor_read(source,&size));
                }
            }else if(d>=0&&d<S3_DONOR_COUNT&&!host_has(d)&&!seen[d]++){
                size_t size;free(s3_donor_read((unsigned)d,&size));
            }
        }
    }
}
int s3_themes_prepare(void (*progress)(void *,float,const char *),void *user)
{
    *error=0;cd_preparation_failed=0;if(!s3_sound_available())return 1;
    read_cd_original();refresh_selected_music();
    int needed=0;
    for(unsigned t=0;t<S3_MUSIC_COUNT;t++)if(s3_music_available(t)&&s3_themes[t].enabled&&
       (t==S3_MUSIC_DATA?data_group_on:group_on[rows[t].group])&&
       s3_theme_donor(t)==S3_DONOR_CD_US&&!s3_theme_ready(t))needed=1;
    if(!needed){*error=0;return 1;}
    const char *source=s3_theme_cd_source();
    /* The original can be offline after installation. Keep Stock and the raw
     * saved choice when both remembered original locations are unavailable. */
    if(!s3_import_source_revision(source)){*error=0;return 1;}
    char imported[1024],original[1024];snprintf(original,sizeof original,"%s",source);
    unsigned long long revision=s3_import_source_revision(original);
    if(!s3_sound_donor_import(original,s3_donor_ids[S3_DONOR_CD_US],library_settings,
                              imported,error,sizeof error,progress,user)){
        /* A CUE may still exist after its audio files went offline, or a
         * remembered campaign image may contain data only. Optional music
         * must not block the base game. Recheck any surviving recordings and
         * keep unready choices on Stock without changing the raw settings.
         * The provider wrapper separately propagates cooperative cancel. */
        size_t size;free(s3_donor_read(S3_DONOR_CD_US,&size));
        cd_preparation_failed=1;*error=0;return 1;
    }
    if(revision!=s3_import_source_revision(original)){
        cd_available=0;verified[S3_DONOR_CD_US]=0;
        cd_preparation_failed=1;*error=0;return 1;
    }
    size_t size;free(s3_donor_read(S3_DONOR_CD_US,&size));read_cd_original();
    for(unsigned t=0;t<S3_MUSIC_COUNT;t++)if(s3_music_available(t)&&s3_themes[t].enabled&&
       (t==S3_MUSIC_DATA?data_group_on:group_on[rows[t].group])&&
       s3_theme_donor(t)==S3_DONOR_CD_US&&!s3_theme_ready(t)){
        cd_preparation_failed=1;*error=0;return 1;
    }
    return 1;
}
int s3_themes_validate(void)
{
    *error=0;if(!s3_sound_available())return 1;
    /* The preparation worker validated/derived optional music already. This
     * UI-thread commit only applies effective ready selections; it never
     * starts a converter or asks for a remembered original again. */
    if(s3_themes_enabled()&&!s3_sound_select(1)){
        snprintf(error,sizeof error,"%s",s3_sound_error());return 0;
    }
    *error=0;return 1;
}
int s3_theme_import(unsigned t,const char *path,void (*progress)(void *,float,const char *),void *user)
{
    *error=0;if(t>=S3_MUSIC_COUNT||!path||!*path||strpbrk(path,"\r\n"))return 0;
    if(s3_music_custom(t)){
        if(!s3_custom_import(t,path,progress,user))return 0;
        s3_themes[t].enabled=1;
        if(!s3_music_group_enable(s3_music_group(t),1))*error=0;
        return 1;
    }
    int expected=s3_theme_donor(t);if(expected<0)return 0;
    char imported[1024];
    const S3ThemeChoice *choice=s3_theme_choice(t,(unsigned)s3_themes[t].choice);
    const char *expected_ids=!strcmp(choice->id,"s1-s2")?"s1,s2":s3_donor_ids[expected];
    if(!s3_sound_donor_import(path,expected_ids,library_settings,imported,error,sizeof error,progress,user))return 0;
    /* The helper identifies by digest; never adopt its path without verifying
     * the canonical donor again in the game. Other choices see it at once. */
    for(unsigned d=0;d<S3_DONOR_COUNT;d++){size_t size;free(s3_donor_read(d,&size));}
    read_cd_original();
    if(!s3_theme_ready(t)){snprintf(error,sizeof error,"This ROM belongs to another theme choice. Select %s.",s3_donor_names[expected]);return 0;}
    s3_themes[t].enabled=1;
    if(!s3_music_group_enable(s3_music_group(t),1))*error=0;
    return 1;
}
