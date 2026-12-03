#include "sonic3_sound_themes.h"
#include "sonic3_sound_driver.h"
#include "scd_import.h"
#if RECOMP_LAUNCHER
#include "recomp_launcher.h"
#include <stdio.h>
#include <string.h>
#define COPY(d,s) snprintf(d,sizeof(d),"%s",s)
static const RecompLauncherCModProvider *base;
static unsigned long long selection_epoch=1;
static char provider_error[256];
#ifdef RECOMP_LAUNCHER_HAS_PREPARE_ONLY_MODS
static int media_prepared,using_prepare_worker;
static unsigned long long prepared_revision,prepared_outputs,prepared_image_revision;
static char prepared_image[1024];
#endif
static int selection_result(int ok)
{
    ++selection_epoch;provider_error[0]=0;
#ifdef RECOMP_LAUNCHER_HAS_PREPARE_ONLY_MODS
    media_prepared=0;
#endif
    return ok;
}
static const char package[]="sonic3.audio.event-themes";
static const char *const group_ids[]={"shared-themes","sonic3-campaign","sandk-campaign"};
static const char *const group_names[]={"Shared Themes","Sonic 3 Campaign","Sonic & Knuckles Campaign"};
static int combined(void){return s3_music_available(S3_MUSIC_AIZ1)&&s3_music_available(S3_MUSIC_MHZ1);}
static const char *group_name(int g){return g==S3_MUSIC_SONIC3&&combined()?"Sonic 3 & Knuckles Campaign":group_names[g];}
static const char *group_key(int g){return g==S3_MUSIC_SONIC3&&combined()?"sonic3k-campaign":group_ids[g];}
static int ours(const char *p){return p&&!strcmp(p,package);}
static int group_id(const char *id)
{if(id)for(int g=0;g<S3_MUSIC_GROUPS;g++)if((g==0 || (g==1?s3_music_available(S3_MUSIC_AIZ1):s3_music_available(S3_MUSIC_MHZ1)&&!combined()))&&!strcmp(id,group_key(g)))return g;return -1;}
static int track_id(const char *id){if(id)for(int t=0;t<S3_MUSIC_COUNT;t++)if(!strcmp(id,s3_theme_ids[t]))return t;return -1;}
static int visible_choice(unsigned t,unsigned c)
{
    const S3ThemeChoice *choice=s3_theme_choice(t,c);if(!choice)return 0;
    const char *id=choice->id;
    int s3=!s3_music_available(S3_MUSIC_MHZ1);
    const char *host=s3?"s3":"sk";
    int retail=0;
    switch(t){
    case S3_THEME_LIFE:case S3_THEME_CONTINUE:case S3_THEME_INVINCIBLE:
    case S3_MUSIC_DATA:retail=!strcmp(id,host);break;
    case S3_THEME_OVER:case S3_THEME_CLEAR:retail=!strcmp(id,"s3k");break;
    case S3_MUSIC_BOSS:case S3_MUSIC_COMPETITION:retail=!strcmp(id,"s3");break;
    case S3_MUSIC_FINAL:retail=!strcmp(id,"s3")||!strcmp(id,"sk");break;
    case S3_MUSIC_KNUCKLES:retail=!strcmp(id,host);break;
    case S3_MUSIC_TITLE:case S3_MUSIC_CREDITS:case S3_MUSIC_MINIBOSS:
        retail=!strcmp(id,host);break;
    default:break;
    }
    if(!retail)return 1;
    /* Keep an explicit saved override selectable. A full prototype
     * soundtrack also needs one retail restoration choice per track. */
    if(s3_themes[t].enabled && s3_themes[t].choice==(int)c)return 1;
    return s3_sound_prototype_selected() &&
        (t!=S3_MUSIC_FINAL || !strcmp(id,host));
}
static int choice_at(unsigned t,int index)
{for(unsigned c=0;c<(unsigned)s3_theme_choices(t);++c)if(visible_choice(t,c)&&index--==0)return (int)c;return -1;}
static int track_at(int group,int index)
{
    static const char *const common[]={"Events","Bosses","Menus","Other music"};
    static const char *const campaign[]={"Zones","Competition","Menus","Bonus stages"};
    const char *const *sections=group==S3_MUSIC_SHARED?common:campaign;
    for(unsigned s=0;s<4;s++)for(unsigned t=0;t<S3_MUSIC_COUNT;t++)
        if(s3_music_group(t)==(unsigned)group&&s3_music_available(t)&&
           !strcmp(sections[s],s3_music_section(t))&&index--==0)return (int)t;
    return -1;
}
static int group_at(int index)
{for(int g=0;g<S3_MUSIC_GROUPS;g++)if(track_at(g,0)>=0&&index--==0)return g;return -1;}
static int group_count(void){int count=0;while(group_at(count)>=0)++count;return count;}
static int selected(int group)
{for(unsigned t=0;t<S3_MUSIC_COUNT;t++)if(s3_music_available(t)&&s3_music_group(t)==(unsigned)group&&s3_themes[t].enabled)return 1;return 0;}
static int requirement(int group,int index,int *track)
{
    int seen[S3_DONOR_COUNT]={0};
    for(unsigned t=0;t<S3_MUSIC_COUNT;t++)if(s3_music_group(t)==(unsigned)group&&s3_music_available(t)&&s3_themes[t].enabled){
        int d=s3_theme_donor(t);if(d>=0&&(d==S3_DONOR_CUSTOM||!seen[d]++)&&index--==0){if(track)*track=(int)t;return d;}
    }
    return -1;
}
static int packages(void *c){(void)c;return (s3_sound_available()?1:0)+(base&&base->package_count?base->package_count(base->ctx):0);}
static int package_get(void *c,int i,RecompLauncherCModPackage *o)
{
    (void)c;if(!s3_sound_available())return base&&base->package_get&&base->package_get(base->ctx,i,o);
    if(i>0)return base&&base->package_get&&base->package_get(base->ctx,i-1,o);
    if(i<0||!o)return 0;memset(o,0,sizeof *o);
    COPY(o->id,package);COPY(o->name,"Music Customization");COPY(o->version,"0.2.0");
    COPY(o->author,"Sonic3AndKnucklesRecomp contributors");
    COPY(o->description,"Choose individual tracks in Shared Themes and this game's campaign section. Select your original cartridge or disc to prepare its music for matching choices and games. All tracks default to Stock. With Clone Driver enabled, press A+C at the title or level-select screen for the music player.");
    o->enabled=s3_themes_enabled();return 1;
}
static int features(void *c){(void)c;return group_count()+(base&&base->feature_count?base->feature_count(base->ctx):0);}
static int feature_get(void *c,int i,RecompLauncherCModFeature *o)
{
    (void)c;int count=group_count();if(i>=count)return base&&base->feature_get&&base->feature_get(base->ctx,i-count,o);
    int g=group_at(i);if(g<0||!o)return 0;memset(o,0,sizeof *o);
    COPY(o->id,group_key(g));COPY(o->package_id,package);COPY(o->package_name,"Music Customization");COPY(o->package_version,"0.2.0");
    COPY(o->name,group_name(g));COPY(o->group,"Sound");COPY(o->author,"Sonic3AndKnucklesRecomp contributors");
    COPY(o->description,"Choose each track independently. Stock leaves it unchanged. Required ROMs are shared automatically. Selecting a ready replacement or its original image enables this section and Clone Driver. Missing music uses Stock while keeping your choices. Disable to restore normal tracks without losing choices. Restart to apply. With Clone Driver enabled, press A+C at the title or level select for the music player. Local original campaigns only.");
    o->enabled=s3_music_group_enabled((unsigned)g);
    while(track_at(g,o->option_count)>=0)++o->option_count;
    int ready=1;for(unsigned t=0;t<S3_MUSIC_COUNT;t++)if(s3_music_group(t)==(unsigned)g&&s3_music_available(t)&&s3_themes[t].enabled&&!s3_theme_ready(t))ready=0;
    COPY(o->status,!ready?"Some selected music is unavailable; those tracks use Stock":o->enabled?"Enabled; changes apply after restart":selected(g)?"Ready; enable to use the selected replacements":"All tracks use Stock");
    COPY(o->source_name,"Donor ROM details and prototype sources");COPY(o->source_url,"https://github.com/mstan/Sonic3AndKnucklesRecomp/blob/main/docs/EVENT_MUSIC.md");
    return 1;
}
static int enable(void *c,const char *p,const char *f,int on)
{(void)c;s3_themes_clear_error();if(ours(p))return selection_result(group_id(f)>=0&&s3_music_group_enable((unsigned)group_id(f),on));return base&&base->feature_enable&&base->feature_enable(base->ctx,p,f,on);}
static int enable_package(void *c,const char *p,int on)
{
    (void)c;s3_themes_clear_error();if(!ours(p))return base&&base->set_enabled&&base->set_enabled(base->ctx,p,on);
    int any=0;for(int g=0;g<S3_MUSIC_GROUPS;g++)if(!on||selected(g)){any=1;if(!s3_music_group_enable((unsigned)g,on))return selection_result(0);}
    return selection_result(any?1:s3_music_group_enable(0,1));
}
static int option_get(void *c,const char *p,const char *f,int i,RecompLauncherCModOption *o)
{
    (void)c;if(!ours(p))return base&&base->feature_option_get&&base->feature_option_get(base->ctx,p,f,i,o);
    int t=track_at(group_id(f),i);if(t<0||!o)return 0;memset(o,0,sizeof *o);
    COPY(o->id,s3_theme_ids[t]);COPY(o->label,s3_theme_names[t]);COPY(o->group,s3_music_section((unsigned)t));
    COPY(o->description,t==S3_THEME_CONTINUE?"Changes both the Continue screen and 2P Results music. Stock keeps the current soundtrack. Matching donor ROMs are shared automatically.":"Stock keeps the current soundtrack. Matching donor ROMs are shared automatically.");
    COPY(o->value,s3_themes[t].enabled?s3_theme_choice((unsigned)t,(unsigned)s3_themes[t].choice)->id:"base");COPY(o->default_value,"base");
    o->type=RECOMP_MOD_OPTION_CHOICE;o->choice_count=1;while(choice_at((unsigned)t,o->choice_count-1)>=0)++o->choice_count;return 1;
}
static int choice_get(void *c,const char *p,const char *f,const char *opt,int i,RecompLauncherCModChoice *o)
{
    (void)c;if(!ours(p))return base&&base->feature_choice_get&&base->feature_choice_get(base->ctx,p,f,opt,i,o);
    int t=track_id(opt),g=group_id(f);if(t<0||g<0||s3_music_group((unsigned)t)!=(unsigned)g||!s3_music_available((unsigned)t)||!o)return 0;
    memset(o,0,sizeof *o);if(!i){COPY(o->value,"base");COPY(o->label,"Stock");return 1;}
    int selected_choice=choice_at((unsigned)t,i-1);const S3ThemeChoice *choice=selected_choice<0?NULL:s3_theme_choice((unsigned)t,(unsigned)selected_choice);if(!choice)return 0;COPY(o->value,choice->id);COPY(o->label,t==S3_MUSIC_SUPER&&!strcmp(choice->id,"s3-proto")?"Unused prototype theme":choice->label);return 1;
}
static int set_option(void *c,const char *p,const char *f,const char *opt,const char *v)
{
    (void)c;s3_themes_clear_error();if(!ours(p))return base&&base->feature_set_option&&base->feature_set_option(base->ctx,p,f,opt,v);
    int t=track_id(opt),g=group_id(f);return selection_result(t>=0&&g>=0&&s3_music_group((unsigned)t)==(unsigned)g&&s3_music_pick((unsigned)t,v));
}
static int resource_count(void *c,const char *p,const char *f)
{
    (void)c;if(!ours(p))return base&&base->feature_resource_count?base->feature_resource_count(base->ctx,p,f):0;
    if(!s3_sound_available())return 0;
    int count=0;while(requirement(group_id(f),count,NULL)>=0)++count;return count;
}
static int resource_get(void *c,const char *p,const char *f,int i,RecompLauncherCModResource *o)
{
    (void)c;if(!ours(p))return base&&base->feature_resource_get&&base->feature_resource_get(base->ctx,p,f,i,o);
    int t,d=requirement(group_id(f),i,&t);if(d<0||!o)return 0;memset(o,0,sizeof *o);
    if(d==S3_DONOR_CUSTOM){
        snprintf(o->id,sizeof o->id,"custom-%s",s3_theme_ids[t]);snprintf(o->label,sizeof o->label,"%s: custom music",s3_theme_names[t]);
        COPY(o->description,t==S3_THEME_LIFE?"Choose a finite S3 SMPS jingle that restores the previous music.":"Choose S3 Z80 SMPS data, Genesis VGM/VGZ or a PCM WAV recording. Your selection is saved for this game.");
        COPY(o->file_patterns,t==S3_THEME_LIFE?"*.bin,*.asm,*.ini":"*.bin,*.asm,*.vgm,*.vgz,*.wav,*.ini");COPY(o->file_description,"Custom music");COPY(o->path,s3_custom_path((unsigned)t));
        o->required=1;o->verified=s3_custom_ready((unsigned)t);o->import_on_select=1;
        COPY(o->status,o->verified?s3_custom_name((unsigned)t):"Choose a custom music file");return 1;
    }
    COPY(o->id,s3_donor_ids[d]);snprintf(o->label,sizeof o->label,"%s %s",s3_donor_names[d],d>=S3_DONOR_CD_US?"disc":"ROM");
    const S3ThemeChoice *choice=s3_theme_choice((unsigned)t,(unsigned)s3_themes[t].choice);
    COPY(o->description,!strcmp(choice->id,"s1-s2")?"Choose your original Sonic 1 (JUE rev 0) or Sonic 2 (World rev 1) cartridge as a ZIP or raw ROM. Its music is shared by every compatible choice.":"Choose your original cartridge as a ZIP or raw ROM. Its music is shared by every matching track and game.");
    COPY(o->file_patterns,d>=S3_DONOR_CD_US?"*.cue,*.bin,*.sgcd,*.zip":"*.zip,*.bin,*.md,*.gen,*.68k,*");
    COPY(o->file_description,d>=S3_DONOR_CD_US?"Sonic CD disc or ZIP":"Genesis ROM or ZIP");
    if(d>=S3_DONOR_CD_US)COPY(o->description,"Choose your original US disc as a CUE/BIN set, SGCD or ZIP with audio tracks. Its compatible event and boss music is prepared before Play when needed. Your original disc is remembered; unavailable tracks use Stock without losing your choices.");
    COPY(o->path,d>=S3_DONOR_CD_US&&*s3_theme_cd_source()?s3_theme_cd_source():s3_donor_verified((unsigned)d)?s3_donor_path((unsigned)d):"");
    o->required=1;o->verified=s3_donor_verified((unsigned)d);o->import_on_select=1;
    for(unsigned track=0;track<S3_MUSIC_COUNT;track++)
        if(s3_music_group(track)==(unsigned)group_id(f)&&s3_music_available(track)&&s3_themes[track].enabled&&s3_theme_donor(track)==d&&!s3_theme_ready(track))o->verified=0;
    COPY(o->status,o->verified?"Verified; shared with all matching tracks":
         d>=S3_DONOR_CD_US&&s3_theme_cd_preparation_failed()?"Selected CD music is unavailable; using Stock":
         d>=S3_DONOR_CD_US&&s3_theme_cd_source_available()?"Selected music will be prepared before Play":
         d>=S3_DONOR_CD_US?"Original disc unavailable; selected music uses Stock":"Select the original image for this music");return 1;
}
static int resource_import(void *c,const char *p,const char *f,const char *r,const char *path,const char *image,
                           void (*progress)(void *,float,const char *),void *user,char *error,size_t capacity)
{
    (void)c;s3_themes_clear_error();if(!ours(p))return base&&base->feature_resource_import&&base->feature_resource_import(base->ctx,p,f,r,path,image,progress,user,error,capacity);
    int ok=0,g=group_id(f);
    if(r&&!strncmp(r,"custom-",7)){
        int t=track_id(r+7);ok=t>=0&&s3_music_available((unsigned)t)&&s3_music_group((unsigned)t)==(unsigned)g&&s3_custom_import((unsigned)t,path,progress,user);
        if(ok&&s3_music_custom((unsigned)t))ok=s3_theme_enable((unsigned)t,1);
        if(!ok&&error&&capacity)snprintf(error,capacity,"%s",s3_themes_error());return selection_result(ok);
    }
    if(r)for(int i=0;;i++){
        int t,d=requirement(g,i,&t);if(d<0)break;
        if(!strcmp(r,s3_donor_ids[d])){ok=s3_theme_import((unsigned)t,path,progress,user);break;}
    }
    if(!ok&&error&&capacity)snprintf(error,capacity,"%s",s3_themes_error());return selection_result(ok);
}
static int resource_set(void *c,const char *p,const char *f,const char *r,const char *path)
{
    s3_themes_clear_error();
    if(ours(p)){
        if(r&&!strncmp(r,"custom-",7)){
            int t=track_id(r+7),g=group_id(f);
            return selection_result(t>=0&&g>=0&&s3_music_available((unsigned)t)&&s3_music_group((unsigned)t)==(unsigned)g&&s3_custom_import((unsigned)t,path,NULL,NULL));
        }
        /* Replay restores resources before the selected options. A verified
         * shared-library entry is valid even while this section is disabled. */
        if(group_id(f)>=0&&r&&path)for(unsigned d=0;d<S3_DONOR_COUNT;d++)
            if(!strcmp(r,s3_donor_ids[d])&&s3_donor_verified(d)&&
               (!strcmp(path,s3_donor_path(d))||(d==S3_DONOR_CD_US&&!strcmp(path,s3_theme_cd_source()))))return selection_result(1);
        return resource_import(c,p,f,r,path,"",NULL,NULL,NULL,0);
    }
    return base&&base->feature_resource_set_path&&base->feature_resource_set_path(base->ctx,p,f,r,path);
}
#ifdef RECOMP_LAUNCHER_HAS_PREPARE_ONLY_MODS
static unsigned long long preparation_revision(void *c)
{
    (void)c;unsigned long long revision=(selection_epoch^s3_themes_input_revision())*UINT64_C(1099511628211);
    if(base&&base->prepare_with_progress&&base->preparation_revision)
        revision=(revision^base->preparation_revision(base->ctx))*UINT64_C(1099511628211);
    return revision;
}
static int own_media_ready(const char *image)
{
    return media_prepared&&image&&!strcmp(image,prepared_image)&&
        prepared_image_revision==s3_import_source_revision(image)&&prepared_revision==preparation_revision(NULL)&&prepared_outputs==s3_themes_media_revision();
}
static int try_commit(void *c,const char *image)
{
    (void)c;if(!own_media_ready(image))return 0;
    /* Legacy base commits validate settings on the UI thread. Only an actual
     * delegated media preparer participates in this media-readiness ticket. */
    if(base&&base->prepare_with_progress){
        if(!base->try_commit||!base->preparation_revision)return 0;
        return base->try_commit(base->ctx,image);
    }
    return 1;
}
typedef struct MusicProgress {
    int (*report)(void *,float,const char *);void *user;int cancelled;
} MusicProgress;
static void music_progress(void *opaque,float fraction,const char *message)
{
    MusicProgress *progress=opaque;
    if(progress->report&&!progress->report(progress->user,fraction,message))progress->cancelled=1;
}
static int prepare_with_progress(void *c,const char *image,int (*report)(void *,float,const char *),void *user)
{
    (void)c;using_prepare_worker=1;media_prepared=0;provider_error[0]=0;
    unsigned long long epoch=selection_epoch;MusicProgress progress={report,user,0};
    if(!image||strlen(image)>=sizeof prepared_image){COPY(provider_error,"The selected game image path is too long.");return 0;}
    unsigned long long host=s3_import_source_revision(image);
    music_progress(&progress,-1,"Preparing selected music...");
    if(progress.cancelled)goto cancelled;
    if(!s3_themes_prepare(music_progress,&progress))return 0;
    if(progress.cancelled)goto cancelled;
    if(base&&base->prepare_with_progress&&!base->prepare_with_progress(base->ctx,image,report,user))return 0;
    music_progress(&progress,1,"Music ready");if(progress.cancelled)goto cancelled;
    if(epoch!=selection_epoch||host!=s3_import_source_revision(image)){COPY(provider_error,"Music choices or the selected image changed during preparation. Choose Play to try again.");return 0;}
    prepared_revision=preparation_revision(NULL);prepared_outputs=s3_themes_media_revision();
    COPY(prepared_image,image);prepared_image_revision=s3_import_source_revision(image);media_prepared=1;return 1;
cancelled:COPY(provider_error,"Preparation canceled. Your previous choices are unchanged.");return 0;
}
#endif
static int commit(void *c,const char *image)
{
    (void)c;provider_error[0]=0;
    /* The shared preboot gateway checks the media ticket before this UI
     * commit. In-session Resume saves next-restart choices without preparing
     * or refusing them. Older front ends keep their synchronous fallback. */
#ifdef RECOMP_LAUNCHER_HAS_PREPARE_ONLY_MODS
    if(!using_prepare_worker)
#endif
    if(!s3_themes_prepare(NULL,NULL))return 0;
    if(!s3_themes_validate())return 0;
    if(base&&base->commit&&!base->commit(base->ctx,image))return 0;
    return s3_themes_save();
}
static const char *last_error(void *c)
{(void)c;return *provider_error?provider_error:*s3_themes_error()?s3_themes_error():base&&base->last_error?base->last_error(base->ctx):"";}
const RecompLauncherCModProvider *s3_theme_mods(const RecompLauncherCModProvider *common)
{
    static RecompLauncherCModProvider p;base=common;if(base)p=*base;else memset(&p,0,sizeof p);
    ++selection_epoch;provider_error[0]=0;
#ifdef RECOMP_LAUNCHER_HAS_PREPARE_ONLY_MODS
    media_prepared=0; /* Keep the observed worker capability across provider rebuilds. */
#endif
    p.package_count=packages;p.package_get=package_get;p.set_enabled=enable_package;p.feature_count=features;p.feature_get=feature_get;p.feature_enable=enable;
    p.feature_option_get=option_get;p.feature_choice_get=choice_get;p.feature_set_option=set_option;
    p.feature_resource_count=resource_count;p.feature_resource_get=resource_get;p.feature_resource_set_path=resource_set;p.feature_resource_import=resource_import;
    p.try_commit=NULL;p.preparation_revision=NULL;p.commit_with_progress=NULL;p.commit_worker_safe=0;
#ifdef RECOMP_LAUNCHER_HAS_PREPARE_ONLY_MODS
    p.prepare_with_progress=prepare_with_progress;p.try_commit=try_commit;p.preparation_revision=preparation_revision;
#endif
    p.commit=commit;p.last_error=last_error;return &p;
}
#else
const struct RecompLauncherCModProvider *s3_theme_mods(const struct RecompLauncherCModProvider *base){return base;}
#endif
