#include "stage_pack.h"
#include "scd_resource.h"
#include "scd_import.h"
#include "sonic3_sound_themes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#ifdef _WIN32
#include <windows.h>
#endif

int s3_stage_pack_enabled,s3_stage_pack_sonic1,s3_stage_pack_sonic2;
int s3_stage_pack_megamix,s3_stage_pack_mighty;
int s3_stage_pack_shadow,s3_stage_pack_cd,s3_cd_ufo_practice;
int s3_pack_mighty_requested,s3_pack_shadow_requested;
char s3_megamix_rom_path[1024];
int s3_pack_requested[4],s3_pack_available[4];
char s3_pack_paths[4][1024],s3_stage_pack_path[1024],s3_cd_audio_path[1024];
static char s_settings[1024],s_error[256],s_status[4][256];
static int s_checked[4],s_verified[4],s_rom_verified;
static char s_rom_status[256],s_music_status[256];
static int s_music_checked,s_music_verified;
static char s_cd_disc_path[1024];
static S3ImportInputs s_cd_inputs;
static int s_cd_data_only;
static char s_rom_source[3][1024];
static unsigned long long s_source_tickets[4],s_revision=1,s_prepared_revision,s_prepared_host;
static char s_prepared_image[1024];
static int s_prepared,s_selection_dirty;
static const char *keys[]={"sonic1","sonic2","megamix","sonic_cd"};
static void read_path(char dst[1024],const char *src)
{
    if(dst==src)return;
    size_t n=strlen(src);
    if(n>=1024)dst[0]=0;else memcpy(dst,src,n+1);
}

void s3_pack_refresh(void)
{
    memset(s_checked,0,sizeof s_checked);
    s_rom_verified=s3_megamix_rom_validate(s3_megamix_rom_path,s_rom_status,sizeof s_rom_status);
    for(int i=0;i<4;i++) {
        int requested=s3_pack_requested[i] || (i==2 && (s3_pack_mighty_requested || s3_pack_shadow_requested));
        s3_pack_available[i]=requested && (i!=2 || s_rom_verified) &&
            s3_pack_validate(s3_pack_paths[i],i+1,s_status[i],sizeof s_status[i]);
    }
    s3_stage_pack_sonic1=s3_pack_available[0];
    s3_stage_pack_sonic2=s3_pack_available[1];
    s3_stage_pack_megamix=s3_pack_requested[2] && s3_pack_available[2];
    s3_stage_pack_mighty=s3_pack_mighty_requested && s3_pack_available[2];
    s3_stage_pack_cd=s3_pack_available[3];
    s3_stage_pack_shadow=0; /* enrolled after the loaded bank's versioned graph */
    s3_stage_pack_enabled=s3_pack_available[0]||s3_pack_available[1]||s3_pack_available[2]||s3_pack_available[3];
}
void s3_stage_pack_load(const char *settings)
{
    memset(s3_pack_requested,0,sizeof s3_pack_requested);
    s3_pack_mighty_requested=s3_pack_shadow_requested=0;s3_megamix_rom_path[0]=0;
    s3_cd_audio_path[0]=s_cd_disc_path[0]=0;s_music_checked=0;s3_cd_ufo_practice=0;s_cd_data_only=0;
    memset(s_rom_source,0,sizeof s_rom_source);
    memset(&s_cd_inputs,0,sizeof s_cd_inputs);
    memset(s_source_tickets,0,sizeof s_source_tickets);s_prepared=s_selection_dirty=0;s_prepared_host=0;s_prepared_image[0]=0;++s_revision;
    memset(s3_pack_paths,0,sizeof s3_pack_paths);s3_stage_pack_path[0]=0;
    snprintf(s_settings,sizeof s_settings,"%s",settings?settings:"settings.ini");
    char *a=strrchr(s_settings,'/'),*b=strrchr(s_settings,'\\');
    char *name=a&&(!b||a>b)?a+1:b?b+1:s_settings;
    snprintf(name,sizeof s_settings-(size_t)(name-s_settings),"sonic3k-stage-pack.ini");
    FILE *f=fopen(s_settings,"rb");int v2=0,v3=0,legacy=0,mm=0,audio_path_set=0;
    char line[1200];
    while(f && fgets(line,sizeof line,f)) {
        line[strcspn(line,"\r\n")]=0;
        if(!strcmp(line,"format=2"))v2=1;
        if(!strcmp(line,"format=3"))v2=v3=1;
        if(!strncmp(line,"mighty=",7))s3_pack_mighty_requested=atoi(line+7)!=0;
        if(!strncmp(line,"shadow=",7))s3_pack_shadow_requested=atoi(line+7)!=0;
        if(!strncmp(line,"megamix_source=",15))read_path(s_rom_source[2],line+15);
        if(!strncmp(line,"megamix_rom=",12))read_path(s3_megamix_rom_path,line+12);
        if(!strncmp(line,"sonic_cd_audio=",15)){read_path(s3_cd_audio_path,line+15);audio_path_set=1;}
        if(!strncmp(line,"sonic_cd_disc=",14))read_path(s_cd_disc_path,line+14);
        if(!strncmp(line,"sonic_cd_input=",15) && s_cd_inputs.count<S3_IMPORT_INPUT_LIMIT) {
            char *end;unsigned long long revision=strtoull(line+15,&end,16);
            if(*end==':' && end[1] && strlen(end+1)<1024) {
                unsigned n=s_cd_inputs.count++;s_cd_inputs.revisions[n]=revision;
                read_path(s_cd_inputs.paths[n],end+1);
            }
        }
        if(!strcmp(line,"sonic_cd_data_only=1"))s_cd_data_only=1;
        if(!strncmp(line,"sonic_cd_ufo_practice=",22)) {
            int value=atoi(line+22);if(value>=0 && value<=8)s3_cd_ufo_practice=value;
        }
        if(!strcmp(line,"enabled=1"))legacy=1;
        if(!strcmp(line,"megamix=1"))mm=1;
        if(!strncmp(line,"bank=",5))read_path(s3_stage_pack_path,line+5);
        for(int i=0;i<4;i++) {
            char key[32];snprintf(key,sizeof key,"%s=",keys[i]);
            if(!strncmp(line,key,strlen(key)))s3_pack_requested[i]=atoi(line+strlen(key))!=0;
            snprintf(key,sizeof key,"%s_prepared=",keys[i]);
            if(!strncmp(line,key,strlen(key)))s_source_tickets[i]=strtoull(line+strlen(key),NULL,16);
            snprintf(key,sizeof key,"%s_bank=",keys[i]);
            if(!strncmp(line,key,strlen(key)))read_path(s3_pack_paths[i],line+strlen(key));
            if(i<2){snprintf(key,sizeof key,"%s_rom=",keys[i]);
                if(!strncmp(line,key,strlen(key)))read_path(s_rom_source[i],line+strlen(key));}
        }
    }
    if(f)fclose(f);
    if(!v2 && legacy) {
        s3_pack_requested[0]=s3_pack_requested[1]=1;s3_pack_requested[2]=mm;
        for(int i=0;i<3;i++)snprintf(s3_pack_paths[i],1024,"%s",s3_stage_pack_path);
    }
    if(!v3)s3_pack_mighty_requested=s3_pack_shadow_requested=s3_pack_requested[2];
    for(int i=0;i<4;i++) {
        if(!s3_pack_paths[i][0]) {
            if(i==3)snprintf(s3_pack_paths[i],1024,"mods/sonic-cd-stages.pak");
            else snprintf(s3_pack_paths[i],1024,"mods/%s-stages.pak",keys[i]);
        }
        if(s3_pack_paths[i][0]!='/' && s3_pack_paths[i][0]!='\\' && s3_pack_paths[i][1]!=':') {
            char relative[1024];memcpy(relative,s3_pack_paths[i],sizeof relative);
            size_t prefix=(size_t)(name-s_settings);
            if(prefix+strlen(relative)<1024) {
                memcpy(s3_pack_paths[i],s_settings,prefix);strcpy(s3_pack_paths[i]+prefix,relative);
            }
        }
    }
    if(s3_megamix_rom_path[0] && s3_megamix_rom_path[0]!='/' && s3_megamix_rom_path[0]!='\\' && s3_megamix_rom_path[1]!=':') {
        char relative[1024];snprintf(relative,sizeof relative,"%s",s3_megamix_rom_path);
        size_t prefix=(size_t)(name-s_settings);
        if(prefix+strlen(relative)<1024) {
            memcpy(s3_megamix_rom_path,s_settings,prefix);strcpy(s3_megamix_rom_path+prefix,relative);
        }
    }
    if(!s3_cd_audio_path[0]&&!audio_path_set)snprintf(s3_cd_audio_path,sizeof s3_cd_audio_path,"mods/sonic-cd-audio.pak");
    if(s3_cd_audio_path[0] && s3_cd_audio_path[0]!='/' && s3_cd_audio_path[0]!='\\' && s3_cd_audio_path[1]!=':') {
        char relative[1024];snprintf(relative,sizeof relative,"%s",s3_cd_audio_path);
        size_t prefix=(size_t)(name-s_settings);
        if(prefix+strlen(relative)<1024){memcpy(s3_cd_audio_path,s_settings,prefix);strcpy(s3_cd_audio_path+prefix,relative);}
    }
    /* Older settings retained an unmodified runtime copy of MeGaMix rather
     * than its archive path. That owned image remains a valid original input. */
    if(!*s_rom_source[2] && *s3_megamix_rom_path)read_path(s_rom_source[2],s3_megamix_rom_path);
    s3_themes_offer_cd_source(s_cd_disc_path);
    s3_pack_refresh();
}
const char *s3_stage_pack_state_reason(void)
{ return s3_stage_pack_enabled?"Experimental stages and characters use campaign saves; quickstates are unavailable.":NULL; }
const char *s3_stage_pack_sram(void) { return NULL; }

#if RECOMP_LAUNCHER
#include "recomp_launcher.h"
#include "diagnostic_replay.h"
#define COPY(dst,src) snprintf(dst,sizeof(dst),"%s",src)
enum { MOD_COUNT=6 };
static const char *ids[]={"sonic3.sonic1-stages","sonic3.sonic2-stages","sonic3.megamix","sonic3.sonic-cd","sonic3.mighty","sonic3.shadow"};
static const char *names[]={"Sonic 1 stages (Experimental)","Sonic 2 stages (Experimental)","Sonic Megamix stages (Experimental)","Sonic CD stages (Experimental)","Mighty (Experimental)","Shadow (Experimental)"};
static const char *descs[]={
    "Choose your Sonic 1 cartridge or ROM ZIP to add all 19 acts before Sonic 3 & Knuckles. Other campaign cartridges are optional.",
    "Choose your Sonic 2 cartridge or ROM ZIP to add all 20 acts before Sonic 3 & Knuckles, after Sonic 1 when installed.",
    "Choose your Megamix v3 cartridge or ROM ZIP to add all 19 acts after Sonic 3 & Knuckles. Your selection also prepares Mighty and Shadow, with independent switches.",
    "Play Sonic CD stages with S3K characters and abilities, between Sonic 2 and Sonic 3 & Knuckles. Select your owned US disc to prepare stages and music together. No Sega CD BIOS required.",
    "Add Mighty and Mighty & Tails to Data Select, independently of Megamix stages and Shadow. Choose your Megamix v3 cartridge or ROM ZIP to prepare the shared resources.",
    "Add Shadow and Shadow & Tails to Data Select, independently of Megamix stages and Mighty. Choose your Megamix v3 cartridge or ROM ZIP to prepare the shared resources."};
static const RecompLauncherCModProvider *base;
static int requested(int i) { return i==4?s3_pack_mighty_requested:i==5?s3_pack_shadow_requested:s3_pack_requested[i]; }
static int index_of(const char *p) { if(p)for(int i=0;i<MOD_COUNT;i++)if(!strcmp(p,ids[i]))return i;return -1; }
static int own(const char *p,const char *f) { return index_of(p)>=0 && f && !strcmp(f,"campaign"); }
static int packages(void *c) { (void)c;return MOD_COUNT+(base&&base->package_count?base->package_count(base->ctx):0); }
static int features(void *c) { (void)c;return MOD_COUNT+(base&&base->feature_count?base->feature_count(base->ctx):0); }
static int campaign_ready(int bank);
static const char *campaign_status(int bank);
static int inputs_available(const S3ImportInputs *inputs);
static unsigned long long inputs_revision(const S3ImportInputs *inputs);
static int package_get(void *c,int i,RecompLauncherCModPackage *o)
{
    (void)c;if(i>=MOD_COUNT)return base&&base->package_get&&base->package_get(base->ctx,i-MOD_COUNT,o);
    if(i<0||!o)return 0;
    memset(o,0,sizeof *o);COPY(o->id,ids[i]);COPY(o->name,names[i]);COPY(o->version,"0.2.0-experimental");
    COPY(o->author,(i==2 || i>=4)?"Team Megamix; Sonic3AndKnucklesRecomp contributors":"sonsegajp; Sonic3AndKnucklesRecomp contributors");
    COPY(o->description,descs[i]);COPY(o->license,"PolyForm Noncommercial 1.0.0");
    int bank=i<4?i:2;
    COPY(o->status,!requested(i)?"Disabled":campaign_status(bank));
    o->enabled=requested(i);return 1;
}
static int feature_get(void *c,int i,RecompLauncherCModFeature *o)
{
    if(i>=MOD_COUNT)return base&&base->feature_get&&base->feature_get(base->ctx,i-MOD_COUNT,o);
    RecompLauncherCModPackage p;if(i<0||!o||!package_get(c,i,&p))return 0;
    memset(o,0,sizeof *o);COPY(o->id,"campaign");COPY(o->package_id,p.id);COPY(o->package_name,p.name);
    COPY(o->name,names[i]);COPY(o->package_version,p.version);COPY(o->author,p.author);
    COPY(o->description,descs[i]);COPY(o->group,i>=4?"Additional characters":"Stages");COPY(o->status,p.status);
    COPY(o->source_name,(i==2 || i>=4)?"Team Megamix v3":"Sonic Anthology by sonsegajp");
    COPY(o->source_url,(i==2 || i>=4)?"https://www.headcannon.com/TeamMegamix/":"https://github.com/sonsegajp/SonicAnthology");
    o->enabled=requested(i);o->channel=RECOMP_MOD_CHANNEL_EXPERIMENTAL;o->option_count=i==3?1:0;return 1;
}
static int set_enabled(void *c,const char *p,int on)
{
    (void)c;int i=index_of(p);if(i<0){int ok=base&&base->set_enabled&&base->set_enabled(base->ctx,p,on);if(ok)++s_revision;return ok;}
    if(i==4)s3_pack_mighty_requested=on!=0;
    else if(i==5)s3_pack_shadow_requested=on!=0;
    else s3_pack_requested[i]=on!=0;
    s_selection_dirty=1;++s_revision;s3_pack_refresh();return 1;
}
static int feature_enable(void *c,const char *p,const char *f,int on)
{ if(index_of(p)>=0)return own(p,f)&&set_enabled(c,p,on);
  int ok=base&&base->feature_enable&&base->feature_enable(base->ctx,p,f,on);if(ok)++s_revision;return ok; }
static int resource_count(void *c,const char *p,const char *f)
{
    (void)c;int i=index_of(p);
    return i>=0?(own(p,f)?((i==3 || i==2 || i>=4)?3:2):0):
        base&&base->feature_resource_count?base->feature_resource_count(base->ctx,p,f):0;
}
static void check_music(void)
{
    if(s_music_checked)return;
    ScdResource music={0};s_music_verified=scd_resource_open(&music,s3_cd_audio_path,1,s_music_status,sizeof s_music_status);
    scd_resource_close(&music);s_music_checked=1;
}
static int campaign_ready(int bank)
{
    if(!s_checked[bank]) {
        s_verified[bank]=s3_pack_validate(s3_pack_paths[bank],bank+1,s_status[bank],sizeof s_status[bank]);s_checked[bank]=1;
    }
    if(!s_verified[bank] || (bank==2 && !s_rom_verified))return 0;
    if(bank==3 && !s_cd_data_only){check_music();if(!s_music_verified)return 0;}
    return 1;
}
static const char *campaign_status(int bank)
{
    if(campaign_ready(bank))return "Ready";
    const char *source=bank==3?s_cd_disc_path:s_rom_source[bank];
    int available=s3_import_source_revision(source)!=0 &&
        (bank!=3 || inputs_available(&s_cd_inputs));
    return available?"Will prepare automatically before Play":"Choose your original cartridge or disc";
}
static int resource_get(void *c,const char *p,const char *f,int n,RecompLauncherCModResource *o)
{
    (void)c;int i=index_of(p);
    if(i<0)return base&&base->feature_resource_get&&base->feature_resource_get(base->ctx,p,f,n,o);
    if(!own(p,f)||n<0||n>=resource_count(c,p,f)||!o)return 0;
    int bank=i<4?i:2;
    if(!s_checked[bank]) {
        s_verified[bank]=s3_pack_validate(s3_pack_paths[bank],bank+1,s_status[bank],sizeof s_status[bank]);s_checked[bank]=1;
    }
    memset(o,0,sizeof *o);
    if(n>0) {
        COPY(o->format,"managed");
        if(n==1){COPY(o->id,"stage-bank");COPY(o->path,s3_pack_paths[bank]);o->verified=s_verified[bank];}
        else if(bank==3){check_music();COPY(o->id,"cd-music");COPY(o->path,s3_cd_audio_path);o->verified=s_music_verified;o->required=!s_cd_data_only;}
        else {COPY(o->id,"megamix-rom");COPY(o->path,s3_megamix_rom_path);o->verified=s_rom_verified;}
        return 1;
    }
    COPY(o->id,bank==3?"cd-disc":"source-rom");
    COPY(o->path,bank==3?s_cd_disc_path:s_rom_source[bank]);o->import_on_select=1;
    o->verified=campaign_ready(bank);
    if(bank==3) {
        COPY(o->label,"Sonic CD (US) disc");COPY(o->file_description,"Sonic CD disc or ZIP");
        COPY(o->file_patterns,"*.cue,*.sgcd,*.iso,*.bin,*.img,*.zip");
        COPY(o->description,"Choose your original US disc image or ZIP. Stages and music are prepared automatically. A data-only image includes Past music and voices; other music needs the disc's audio tracks.");
    } else {
        COPY(o->label,bank==0?"Sonic the Hedgehog cartridge":bank==1?"Sonic the Hedgehog 2 cartridge":"Sonic MeGaMix v3 cartridge");
        COPY(o->file_description,"Original cartridge or ROM ZIP");COPY(o->file_patterns,"*.bin,*.md,*.gen,*.68k,*.68K,*.zip");
        COPY(o->description,bank==2?"Choose your MeGaMix v3 cartridge or ROM ZIP. Stages, Mighty and Shadow are prepared together, with their independent switches preserved.":"Choose your original cartridge or ROM ZIP. Its stages are prepared automatically; other game cartridges are optional.");
    }
    COPY(o->status,campaign_status(bank));
    if(bank==3 && o->verified) {
        check_music();
        if(s_cd_data_only)COPY(o->status,s_music_verified?"Ready; existing disc music retained":"Ready; data-only image has Past music and voices");
    }
    return 1;
}
static int resource_set(void *c,const char *p,const char *f,const char *r,const char *path)
{
    (void)c;int i=index_of(p);s_error[0]=0;
    if(i<0){int ok=base&&base->feature_resource_set_path&&base->feature_resource_set_path(base->ctx,p,f,r,path);if(ok)++s_revision;return ok;}
    if(!own(p,f)||!r||!path||strlen(path)>=1024||strchr(path,'\n')||strchr(path,'\r'))return 0;
    int bank=i<4?i:2;
    if(!strcmp(r,bank==3?"cd-disc":"source-rom")) {
        /* Replay carries separately verified managed outputs. Its recorded
         * original filename may not exist on the receiving computer. */
        if(genesis_replay_playing() && *path)return 1;
        if(*path){COPY(s_error,"Select your original game image to prepare it automatically.");return 0;}
        if(bank==3)s_cd_disc_path[0]=0;else s_rom_source[bank][0]=0;
        s_selection_dirty=1;++s_revision;return 1;
    }
    if(!strcmp(r,"stage-bank")) {
        if(*path&&!s3_pack_validate(path,bank+1,s_error,sizeof s_error))return 0;
        COPY(s3_pack_paths[bank],path);
        /* Replay restores the stage graph before its optional music. A full
         * recording's required music follows and must validate independently. */
        if(bank==3 && genesis_replay_playing()){s_cd_data_only=1;s3_cd_audio_path[0]=0;s_music_checked=0;}
    } else if(bank==3 && !strcmp(r,"cd-music")) {
        ScdResource music={0};
        if(*path&&!scd_resource_open(&music,path,1,s_error,sizeof s_error))return 0;
        scd_resource_close(&music);COPY(s3_cd_audio_path,path);s_cd_data_only=!*path;s_music_checked=0;
    } else if(bank==2 && !strcmp(r,"megamix-rom")) {
        if(*path&&!s3_megamix_rom_validate(path,s_error,sizeof s_error))return 0;
        COPY(s3_megamix_rom_path,path);
    } else return 0;
    /* Managed replay restoration never discards a remembered original. */
    s_selection_dirty=1;++s_revision;s3_pack_refresh();return 1;
}
static int option_get(void *c,const char *p,const char *f,int i,RecompLauncherCModOption *o)
{
    (void)c;if(index_of(p)<0)return base&&base->feature_option_get&&base->feature_option_get(base->ctx,p,f,i,o);
    if(index_of(p)!=3 || !own(p,f) || i || !o)return 0;
    memset(o,0,sizeof *o);COPY(o->id,"ufo-practice");COPY(o->label,"UFO practice");
    COPY(o->description,"Choose a UFO stage, then start No Save. Practice returns to Palmtree Panic and awards no Time Stones. Saved games keep their normal campaign.");
    snprintf(o->value,sizeof o->value,"%d",s3_cd_ufo_practice);COPY(o->default_value,"0");
    o->type=RECOMP_MOD_OPTION_CHOICE;o->choice_count=9;return 1;
}
static int choice_get(void *c,const char *p,const char *f,const char *o,int i,RecompLauncherCModChoice *v)
{
    (void)c;if(index_of(p)<0)return base&&base->feature_choice_get&&base->feature_choice_get(base->ctx,p,f,o,i,v);
    if(index_of(p)!=3 || !own(p,f) || !o || strcmp(o,"ufo-practice") || i<0 || i>8 || !v)return 0;
    memset(v,0,sizeof *v);snprintf(v->value,sizeof v->value,"%d",i);
    if(i)snprintf(v->label,sizeof v->label,i==8?"UFO stage 8 (secret)":"UFO stage %d",i);
    else COPY(v->label,"Normal campaign");return 1;
}
static int set_option(void *c,const char *p,const char *f,const char *o,const char *v)
{
    (void)c;if(index_of(p)<0){int ok=base&&base->feature_set_option&&base->feature_set_option(base->ctx,p,f,o,v);if(ok)++s_revision;return ok;}
    if(index_of(p)!=3 || !own(p,f) || !o || strcmp(o,"ufo-practice") || !v || v[0]<'0' || v[0]>'8' || v[1])return 0;
    s3_cd_ufo_practice=v[0]-'0';s_selection_dirty=1;++s_revision;return 1;
}
typedef struct CampaignSelection {
    char paths[4][1024],sources[3][1024],disc[1024],megamix[1024],music[1024];
    unsigned long long tickets[4];
    S3ImportInputs inputs;
    int data_only;
} CampaignSelection;
typedef struct PreparationProgress {
    int (*report)(void *,float,const char *);
    void (*notify)(void *,float,const char *);
    void *user;
    float start,scale;
    int cancelled;
} PreparationProgress;
static void read_selection(CampaignSelection *next)
{
    memcpy(next->paths,s3_pack_paths,sizeof next->paths);
    memcpy(next->sources,s_rom_source,sizeof next->sources);
    memcpy(next->tickets,s_source_tickets,sizeof next->tickets);next->inputs=s_cd_inputs;
    COPY(next->disc,s_cd_disc_path);COPY(next->megamix,s3_megamix_rom_path);
    COPY(next->music,s3_cd_audio_path);next->data_only=s_cd_data_only;
}
static int selection_unchanged(const CampaignSelection *next)
{
    if(memcmp(next->paths,s3_pack_paths,sizeof next->paths) ||
       memcmp(next->sources,s_rom_source,sizeof next->sources) ||
       memcmp(next->tickets,s_source_tickets,sizeof next->tickets) ||
       strcmp(next->disc,s_cd_disc_path) || strcmp(next->megamix,s3_megamix_rom_path) ||
       strcmp(next->music,s3_cd_audio_path) || next->data_only!=s_cd_data_only ||
       next->inputs.count!=s_cd_inputs.count || next->inputs.count>S3_IMPORT_INPUT_LIMIT)return 0;
    for(unsigned i=0;i<next->inputs.count;i++)
        if(next->inputs.revisions[i]!=s_cd_inputs.revisions[i] ||
           strcmp(next->inputs.paths[i],s_cd_inputs.paths[i]))return 0;
    return 1;
}
static unsigned long long mix_revision(unsigned long long hash,unsigned long long value)
{return (hash^value)*1099511628211ull;}
static int inputs_available(const S3ImportInputs *inputs)
{
    if(!inputs || inputs->count>S3_IMPORT_INPUT_LIMIT)return 0;
    /* Existence is separate from freshness: changed files can be prepared
     * again; only unavailable originals permit reusing already-valid data. */
    for(unsigned i=0;i<inputs->count;i++)
        if(!s3_import_source_revision(inputs->paths[i]))return 0;
    return 1;
}
static unsigned long long inputs_revision(const S3ImportInputs *inputs)
{
    if(!inputs || !inputs->count || inputs->count>S3_IMPORT_INPUT_LIMIT)return 0;
    unsigned long long hash=1469598103934665603ull;
    for(unsigned i=0;i<inputs->count;i++) {
        unsigned long long current=s3_import_source_revision(inputs->paths[i]);
        if(!current || current!=inputs->revisions[i])return 0;
        hash=mix_revision(hash,current);
    }
    return hash;
}
static unsigned long long source_ticket(unsigned kind,const char *source,const char *image,unsigned long long tool,const S3ImportInputs *inputs)
{
    unsigned long long media=s3_import_source_revision(source),host=s3_import_source_revision(image);
    if(!media || !host)return 0;
    if(inputs) {unsigned long long dependency=inputs_revision(inputs);if(!dependency)return 0;media=mix_revision(media,dependency);}
    return mix_revision(mix_revision(mix_revision(1469598103934665603ull,kind),media),host)^tool;
}
static unsigned long long stage_revision(void)
{
    unsigned long long hash=mix_revision(1469598103934665603ull,s_revision);
    for(int i=0;i<3;i++)hash=mix_revision(hash,s3_import_source_revision(s_rom_source[i]));
    hash=mix_revision(hash,s3_import_source_revision(s_cd_disc_path));
    hash=mix_revision(hash,inputs_revision(&s_cd_inputs));
    hash=mix_revision(hash,s3_import_tool_revision());
    return hash;
}
static unsigned long long preparation_revision(void *c)
{
    (void)c;unsigned long long hash=stage_revision();
    if(base && base->preparation_revision)hash=mix_revision(hash,base->preparation_revision(base->ctx));
    return hash;
}
static unsigned long long selected_outputs(void)
{
    unsigned long long hash=1469598103934665603ull;
    for(int i=0;i<4;i++)hash=mix_revision(hash,s3_import_source_revision(s3_pack_paths[i]));
    hash=mix_revision(hash,s3_import_source_revision(s3_megamix_rom_path));
    hash=mix_revision(hash,s3_import_source_revision(s3_cd_audio_path));
    return mix_revision(hash,inputs_revision(&s_cd_inputs));
}
static unsigned long long s_prepared_outputs;
static int report_preparation(PreparationProgress *progress,float fraction,const char *text)
{
    if(progress->cancelled)return 0;
    if(progress->notify)progress->notify(progress->user,fraction,text);
    if(progress->report && !progress->report(progress->user,fraction,text))progress->cancelled=1;
    return !progress->cancelled;
}
static void import_progress(void *user,float fraction,const char *text)
{
    PreparationProgress *progress=user;
    report_preparation(progress,fraction<0?-1:progress->start+fraction*progress->scale,text);
}
static int prepare_one(CampaignSelection *next,int bank,const char *path,const char *image,
                       PreparationProgress *progress,char *error,size_t capacity)
{
    if(!s3_import_source_revision(path)) {
        snprintf(error,capacity,"%s",bank==0?"Select your original Sonic the Hedgehog cartridge to continue.":
            bank==1?"Select your original Sonic the Hedgehog 2 cartridge to continue.":
            bank==2?"Select your MeGaMix v3 cartridge to continue.":"Select your original Sonic CD disc to continue.");return 0;
    }
    char content[1024],extra[1024];
    int ok=bank==3?s3_cd_import(path,image,s_settings,content,extra,&next->inputs,error,capacity,import_progress,progress):
        s3_rom_import((unsigned)bank+1,path,image,s_settings,content,extra,error,capacity,import_progress,progress);
    if(!ok || progress->cancelled)return 0;
    unsigned limit=capacity>UINT_MAX?UINT_MAX:(unsigned)capacity;
    if(!s3_pack_validate(content,bank+1,error,limit))return 0;
    if(bank==2 && !s3_megamix_rom_validate(extra,error,limit))return 0;
    if(bank==3) {
        ScdResource music={0};
        if(*extra && !scd_resource_open(&music,extra,1,error,limit))return 0;
        scd_resource_close(&music);next->data_only=!*extra;
        if(*extra)COPY(next->music,extra);
        else if(*next->music && !scd_resource_open(&music,next->music,1,error,limit))next->music[0]=0;
        scd_resource_close(&music);read_path(next->disc,path);
    } else {
        read_path(next->sources[bank],path);
        if(bank==2)COPY(next->megamix,extra);
    }
    COPY(next->paths[bank],content);return 1;
}
static int save_selection(const CampaignSelection *next)
{
    char tmp[1040];snprintf(tmp,sizeof tmp,"%s.tmp",s_settings);
    FILE *f=fopen(tmp,"wb");if(!f)goto fail;
    fprintf(f,"format=3\nmighty=%d\nshadow=%d\nmegamix_rom=%s\nmegamix_source=%s\n",
        s3_pack_mighty_requested,s3_pack_shadow_requested,next->megamix,next->sources[2]);
    for(int i=0;i<4;i++)fprintf(f,"%s=%d\n%s_bank=%s\n%s_prepared=%llx\n",
        keys[i],s3_pack_requested[i],keys[i],next->paths[i],keys[i],next->tickets[i]);
    for(int i=0;i<2;i++)fprintf(f,"%s_rom=%s\n",keys[i],next->sources[i]);
    fprintf(f,"sonic_cd_audio=%s\nsonic_cd_ufo_practice=%d\nsonic_cd_disc=%s\nsonic_cd_data_only=%d\n",
        next->music,s3_cd_ufo_practice,next->disc,next->data_only);
    for(unsigned i=0;i<next->inputs.count;i++)fprintf(f,"sonic_cd_input=%llx:%s\n",next->inputs.revisions[i],next->inputs.paths[i]);
    int ok=!ferror(f);if(fclose(f))ok=0;
#ifdef _WIN32
    if(ok)ok=MoveFileExA(tmp,s_settings,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
#else
    if(ok)ok=rename(tmp,s_settings)==0;
#endif
    if(ok){s_selection_dirty=0;return 1;}
fail:COPY(s_error,"Unable to save the selected games. Your previous selection is unchanged.");return 0;
}
static void publish_selection(const CampaignSelection *next)
{
    memcpy(s3_pack_paths,next->paths,sizeof s3_pack_paths);
    memcpy(s_rom_source,next->sources,sizeof s_rom_source);
    memcpy(s_source_tickets,next->tickets,sizeof s_source_tickets);s_cd_inputs=next->inputs;
    COPY(s_cd_disc_path,next->disc);COPY(s3_megamix_rom_path,next->megamix);
    s3_themes_offer_cd_source(s_cd_disc_path);
    COPY(s3_cd_audio_path,next->music);s_cd_data_only=next->data_only;
    s_music_checked=0;s3_pack_refresh();
}
static int prepare_impl(void *c,const char *image,int (*report)(void *,float,const char *),void *user)
{
    (void)c;s_error[0]=0;
    if(!image || !*image){COPY(s_error,"Select your original Sonic 3 & Knuckles cartridge first.");return 0;}
    s3_themes_offer_cd_source(s_cd_disc_path);
    PreparationProgress progress={report,NULL,user,0,1,0};
    unsigned long long revision=stage_revision(),tool=s3_import_tool_revision();
    unsigned long long host=s3_import_source_revision(image);
    CampaignSelection next;read_selection(&next);
    if(!report_preparation(&progress,-1,"Preparing your selected games..."))goto cancelled;
    unsigned count=0,done=0;
    for(int i=0;i<4;i++)if(s3_pack_requested[i] || (i==2 && (s3_pack_mighty_requested || s3_pack_shadow_requested)))count++;
    for(int i=0;i<4;i++) {
        if(!(s3_pack_requested[i] || (i==2 && (s3_pack_mighty_requested || s3_pack_shadow_requested))))continue;
        const char *source=i==3?next.disc:next.sources[i];
        unsigned long long ticket=source_ticket((unsigned)i+1,source,image,tool,i==3?&next.inputs:NULL);
        char detail[256];int valid=s3_pack_validate(next.paths[i],i+1,detail,sizeof detail);
        if(i==2 && !s3_megamix_rom_validate(next.megamix,detail,sizeof detail))valid=0;
        if(i==3 && !next.data_only) {
            ScdResource music={0};
            if(!scd_resource_open(&music,next.music,1,detail,sizeof detail))valid=0;
            scd_resource_close(&music);
        }
        /* Current replay outputs already carry verified source identity. They
         * never ask for another computer's original filename. */
        /* Current validated data remains usable without the original image,
         * including older settings that never remembered its filename. Ask
         * for it only when data really needs to be prepared. A remembered
         * CUE's missing referenced tracks count as an unavailable original. */
        int source_available=s3_import_source_revision(source)!=0 &&
            (i!=3 || inputs_available(&next.inputs));
        int fresh=genesis_replay_playing() || !source_available ||
            (ticket && next.tickets[i]==ticket);
        if(!valid || !fresh) {
            progress.start=count?(float)done/count:0;progress.scale=count?1.0f/count:1;
            if(!prepare_one(&next,i,source,image,&progress,s_error,sizeof s_error)) {
                if(progress.cancelled)goto cancelled;
                return 0;
            }
            next.tickets[i]=source_ticket((unsigned)i+1,source,image,tool,i==3?&next.inputs:NULL);
        }
        done++;
        if(!report_preparation(&progress,count?(float)done/count:1,"Preparing your selected games..."))goto cancelled;
    }
    unsigned long long cd_ticket=source_ticket(4,next.disc,image,tool,&next.inputs);
    if(revision!=stage_revision() || host!=s3_import_source_revision(image)){COPY(s_error,"The selected game image changed during preparation. Choose Play to try again.");return 0;}
    /* Only media work is delegated. Common settings and diagnostics belong
     * to the ordinary commit after the shared worker has joined. */
    s3_themes_offer_cd_source(next.disc);
#ifdef RECOMP_LAUNCHER_HAS_PREPARE_ONLY_MODS
    if(base && base->prepare_with_progress &&
       !base->prepare_with_progress(base->ctx,image,report,user))return 0;
#else
    if(!s3_themes_prepare(import_progress,&progress))return 0;
#endif
    if(!report_preparation(&progress,1,"Ready"))goto cancelled;
    if(revision!=stage_revision() || host!=s3_import_source_revision(image) ||
       (!genesis_replay_playing() && s3_pack_requested[3] &&
        cd_ticket!=source_ticket(4,next.disc,image,s3_import_tool_revision(),&next.inputs))) {
        COPY(s_error,"The selected game image changed during preparation. Your previous selection is unchanged.");return 0;
    }
    if((s_selection_dirty || !selection_unchanged(&next)) && !save_selection(&next))return 0;
    publish_selection(&next);
    s_prepared=1;s_prepared_revision=preparation_revision(NULL);s_prepared_host=host;
    COPY(s_prepared_image,image);s_prepared_outputs=selected_outputs();return 1;
cancelled:COPY(s_error,"Preparation canceled. Your previous selection is unchanged.");return 0;
}
static int s_prepare_worker_used;
static int prepare_with_progress(void *c,const char *image,int (*report)(void *,float,const char *),void *user)
{
    s_prepare_worker_used=1;
    return prepare_impl(c,image,report,user);
}
static int try_commit(void *c,const char *image);
static int commit(void *c,const char *image)
{
    s_error[0]=0;
    /* The shared preboot gateway validates the completed media ticket before
     * calling us. In-session Resume deliberately commits only preferences;
     * pending media changes are prepared on the next launcher start. */
    if(!s_prepare_worker_used && try_commit(c,image)!=1 &&
       !prepare_impl(c,image,NULL,NULL))return 0;
    int count=0;
    for(int i=0;i<4;i++)if(s3_pack_requested[i] || (i==2 && (s3_pack_mighty_requested || s3_pack_shadow_requested)))count++;
    int previous_enabled=s3_stage_pack_enabled;
    s3_stage_pack_enabled=count!=0;
    int ok=!base || !base->commit || base->commit(base->ctx,image);
    s3_stage_pack_enabled=previous_enabled;
    return ok;
}
static int try_commit(void *c,const char *image)
{
    (void)c;
    if(!s_prepared || !image || strcmp(s_prepared_image,image) ||
       s_prepared_host!=s3_import_source_revision(image) ||
       s_prepared_revision!=preparation_revision(NULL) || s_prepared_outputs!=selected_outputs())return 0;
    /* This ticket proves media readiness only. The shared UI always calls
     * the full ordinary commit on its own thread before actual Play. */
#ifdef RECOMP_LAUNCHER_HAS_PREPARE_ONLY_MODS
    if(base && base->prepare_with_progress) {
        if(!base->try_commit || !base->preparation_revision)return 0;
        return base->try_commit(base->ctx,image);
    }
#endif
    return 1;
}
static int commit_netplay(void *c,const char *image)
{
    (void)c;if(s3_stage_pack_enabled){COPY(s_error,"Disable experimental campaigns before netplay");return 0;}
    return !base||!base->commit_netplay||base->commit_netplay(base->ctx,image);
}
static const char *last_error(void *c)
{ (void)c;return *s_error?s_error:base&&base->last_error?base->last_error(base->ctx):""; }
static int resource_import(void *c,const char *p,const char *f,const char *r,
                           const char *path,const char *image,
                           void (*progress)(void *,float,const char *),void *user,
                           char *error,size_t capacity)
{
    (void)c;int i=index_of(p),bank=i<4?i:2;
    int ours=i>=0 && own(p,f) && r && !strcmp(r,bank==3?"cd-disc":"source-rom");
    if(!ours) {
        int ok=base&&base->feature_resource_import&&base->feature_resource_import(
            base->ctx,p,f,r,path,image,progress,user,error,capacity);
        if(ok)++s_revision;return ok;
    }
    if(!path || strlen(path)>=1024 || strchr(path,'\n') || strchr(path,'\r')) {
        if(error&&capacity)snprintf(error,capacity,"Invalid game image path.");return 0;
    }
    /* Picker work already runs on the shared joined resource worker. Keep
     * publication transactional and preserve every switch and original path. */
    CampaignSelection next;read_selection(&next);
    unsigned long long tool=s3_import_tool_revision();
    unsigned long long ticket=source_ticket((unsigned)bank+1,path,image,tool,NULL);
    PreparationProgress preparing={NULL,progress,user,0,1,0};
    if(!prepare_one(&next,bank,path,image,&preparing,error,capacity))return 0;
    if(!ticket || ticket!=source_ticket((unsigned)bank+1,path,image,s3_import_tool_revision(),NULL)) {
        if(error&&capacity)snprintf(error,capacity,"The selected game image changed during preparation. Your previous selection is unchanged.");return 0;
    }
    next.tickets[bank]=source_ticket((unsigned)bank+1,path,image,s3_import_tool_revision(),bank==3?&next.inputs:NULL);
    if(!next.tickets[bank]){if(error&&capacity)snprintf(error,capacity,"The selected disc files changed during preparation. Your previous selection is unchanged.");return 0;}
    if(!save_selection(&next)){if(error&&capacity)snprintf(error,capacity,"%s",s_error);return 0;}
    publish_selection(&next);++s_revision;return 1;
}
const RecompLauncherCModProvider *s3_stage_pack_mods(const RecompLauncherCModProvider *common)
{
    static RecompLauncherCModProvider p;base=common;if(common)p=*common;else memset(&p,0,sizeof p);
    p.package_count=packages;p.package_get=package_get;p.set_enabled=set_enabled;
    p.feature_count=features;p.feature_get=feature_get;p.feature_enable=feature_enable;
    p.feature_option_get=option_get;p.feature_choice_get=choice_get;p.feature_set_option=set_option;
    p.feature_resource_count=resource_count;p.feature_resource_get=resource_get;p.feature_resource_set_path=resource_set;
    p.feature_resource_import=resource_import;
    p.commit=commit;p.commit_netplay=commit_netplay;p.last_error=last_error;
    p.try_commit=try_commit;p.preparation_revision=preparation_revision;
    /* Preparation owns derived files only. Settings, controller-map reloads
     * and diagnostic capture changes stay in the UI-thread ordinary commit. */
    p.commit_with_progress=NULL;p.commit_worker_safe=0;
#ifdef RECOMP_LAUNCHER_HAS_PREPARE_ONLY_MODS
    p.prepare_with_progress=prepare_with_progress;
#endif
    return &p;
}
#else
const struct RecompLauncherCModProvider *s3_stage_pack_mods(const struct RecompLauncherCModProvider *base) { return base; }
#endif
