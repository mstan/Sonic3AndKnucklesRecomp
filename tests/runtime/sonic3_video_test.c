/* Test the actual renderer's row-pointer layout and host publication helpers. */
#include "../../game/common/sonic3_video.c"
uint8_t g_ram[65536],g_rom[0x400000];
uint8_t *g_rom_ext;
uint32_t g_rom_ext_size;
static int test_private_planes;
static const uint8_t *test_plane_color_tiles;
static uint16_t test_row_colors[2][GVDP_EXT_LINES*16];
static int test_time_private_palette;
static unsigned test_bonus_hud_renders;
int gvdp_render_scanline(GVDP *v,int line,uint8_t *out) {
    (void)line;++test_bonus_hud_renders;
    (void)v;
    memset(out,1,320);return 320;
}
int gvdp_ext_line(unsigned tile) {
    if(test_plane_color_tiles) {
        unsigned value=test_plane_color_tiles[tile&2047u];
        return value<=GVDP_EXT_LINES?(int)value:0;
    }
    return test_private_planes && tile>=1 && tile<=2?(int)tile:0;
}
const uint8_t *gvdp_ext_tiles(void) {
    static const uint8_t tiles[2048]={0,1,2};
    return test_plane_color_tiles?test_plane_color_tiles:test_private_planes?tiles:NULL;
}
static uint8_t test_atlas[128];
static int test_atlas_enabled;
const uint8_t *gvdp_sprite_patterns(unsigned flags,unsigned *bytes) {
    *bytes=test_atlas_enabled&&(flags&128)?sizeof test_atlas:0;
    return *bytes?test_atlas:NULL;
}
int gvdp_sprite_pattern_line(unsigned flags,unsigned tile) { (void)flags;return gvdp_ext_line(tile); }
int gvdp_sprite_palette_line(unsigned flags,unsigned tile,unsigned source) {
    if(test_time_private_palette && source==1 && (tile==0x6F2 || tile==0x6F3))return 2;
    return gvdp_sprite_pattern_line(flags,tile);
}
uint16_t gvdp_ext_color(int row,int line,int nib) {
    if(test_plane_color_tiles && line>=1 && line<=GVDP_EXT_LINES && nib>=0 && nib<16)
        return test_row_colors[row>=112][(line-1)*16+nib];
    if(test_time_private_palette && line==2 && (nib==1 || nib==15))
        return (uint16_t)(row<32?(nib==1?0xE:0xE00):(nib==1?0xE0:0xEEE));
    return test_private_planes && nib==1?(uint16_t)(line==1?(row>=80?0xE0:0xE):line==2?0xE00:0):0;
}
M68KState g_cpu;
void m68k_write8(uint32_t a,uint8_t v){g_ram[a&65535]=v;}
void m68k_write16(uint32_t a,uint16_t v){m68k_write8(a,v>>8);m68k_write8(a+1,v);}
void m68k_write32(uint32_t a,uint32_t v){m68k_write16(a,v>>16);m68k_write16(a+2,v);}
/* Host-side writes from the video adapter (glue_poke*, genesis_host_mem.h). */
void glue_poke8(uint32_t a,uint8_t v){m68k_write8(a,v);}
void glue_poke16(uint32_t a,uint16_t v){m68k_write16(a,v);}
void glue_poke32(uint32_t a,uint32_t v){m68k_write32(a,v);}
void cmd_send_response(const char *json){(void)json;}
#define CHECK(c) do{if(!(c)){fprintf(stderr,"line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
static void word(uint8_t *p,unsigned a,unsigned v){p[a]=(uint8_t)(v>>8);p[a+1]=(uint8_t)v;}
static void longword(uint8_t *p,unsigned a,unsigned v){word(p,a,v>>16);word(p,a+2,v);}
static unsigned native_row_calls;
static const uint32_t *test_native_row(void *row){++native_row_calls;return row;}
static void test_sprite_atlas(void)
{
    GVDP v={0};SceneFrame scene={0};uint32_t out[64],pal[64]={0};
    /* Distinct four tiles prove column ordering and both flips. VRAM has
     * different pixels so an accidental fallback cannot satisfy this. */
    for(unsigned t=0;t<4;t++){memset(test_atlas+t*32,(t+1)*17,32);pal[t+1]=0xFF000001+t;}
    memset(v.vram,0x55,128);pal[5]=0xFF000005;
    scene.scene=1;scene.count=1;scene.sprites[0]=(SceneSprite){8,0,0x8000,0x85,0};
    const SceneFrame *previous=s_display;s_display=&scene;test_atlas_enabled=1;s_camera=s_camera_y=0;
    for(unsigned flip=0;flip<4;flip++)for(int y=0;y<16;y++) {
        scene.sprites[0].attr=(uint16_t)(0x8000|((flip&1)?0x800:0)|((flip&2)?0x1000:0));
        memset(out,0,sizeof out);memset(s_priority,0,64);
        draw_scene_sprites(&v,y,out,64,0,pal);
        for(int x=0;x<16;x++) {
            int ix=(flip&1)?15-x:x,iy=(flip&2)?15-y:y;
            CHECK(out[8+x]==pal[1+ix/8*2+iy/8]);
        }
    }
    /* Miniature characters keep their own atlas, tile ordering and flips.
     * Sampling at half size must consume every second source pixel. */
    scene.sprites[0].zoom=128;
    for(unsigned flip=0;flip<4;flip++)for(int y=0;y<8;y++) {
        scene.sprites[0].attr=(uint16_t)(0x8000|((flip&1)?0x800:0)|((flip&2)?0x1000:0));
        memset(out,0,sizeof out);memset(s_priority,0,64);
        draw_scene_sprites(&v,y,out,64,0,pal);
        for(int x=0;x<8;x++) {
            int ix=(flip&1)?15-x*2:x*2,iy=(flip&2)?15-y*2:y*2;
            CHECK(out[8+x]==pal[1+ix/8*2+iy/8]);
        }
        CHECK(!out[7] && !out[16]);
    }
    memset(out,0,sizeof out);memset(s_priority,0,64);
    draw_scene_sprites(&v,8,out,64,0,pal);CHECK(!out[8]);
    /* Atlas bank 1 uses bit 6 too; it is not a margin-only current strip. */
    scene.sprites[0].size=0xC5;scene.sprites[0].zoom=256;scene.sprites[0].attr=0x8000;
    memset(out,0,sizeof out);memset(s_priority,0,64);
    draw_scene_sprites(&v,0,out,64,0,pal);CHECK(out[8]==pal[1]);
    scene.sprites[0].zoom=0;
    scene.sprites[0].size=5;scene.sprites[0].attr=0x8000;
    memset(s_priority,0,64);draw_scene_sprites(&v,0,out,64,0,pal);CHECK(out[8]==pal[5]);
    scene.sprites[0].size=0x85;scene.sprites[0].attr=0x8004;
    memset(out,0,sizeof out);memset(s_priority,0,64);
    draw_scene_sprites(&v,0,out,64,0,pal);CHECK(!out[8]); /* atlas bounds */
    test_atlas_enabled=0;s_display=previous;
}
static void test_aiz_monkey_owned_art(void)
{
    static GVDP v;static SceneFrame scene;uint32_t out[796],pal[64]={0};
    memset(&v,0,sizeof v);memset(&scene,0,sizeof scene);
    const SceneFrame *old=s_display;s_display=&scene;
    int level=s_frame_level;unsigned zone=s_frame_zone;
    s_frame_level=1;s_frame_zone=0;s_camera=s_camera_y=0;
    scene.scene=1;scene.count=2;
    scene.sprites[0]=(SceneSprite){-200,0,0x2548,0x10,0,256,1};
    scene.sprites[1]=(SceneSprite){100,0,0x2548,0,0,256,1};
    memset(s_aiz_monkey_art,0x12,sizeof s_aiz_monkey_art);
    s_aiz_monkey_ready=s_aiz_monkey_attempted=1;
    memset(v.vram+0x548*32,0x55,32);
    pal[17]=0xFF110000;pal[18]=0xFF220000;pal[21]=0xFF550000;
    memset(out,0,sizeof out);memset(s_priority,0,sizeof out/4);
    draw_scene_sprites(&v,0,out,796,238,pal);
    CHECK(out[38]==pal[17] && out[39]==pal[18]);
    CHECK(out[338]==pal[21]); /* native viewport retains the installed bank */
    /* Another actor can own these same tile numbers during the act2 ship.
     * Its edge pixels must use its installed art, never the monkey texture. */
    scene.sprites[0].size=0;
    memset(out,0,sizeof out);memset(s_priority,0,sizeof out/4);
    draw_scene_sprites(&v,0,out,796,238,pal);CHECK(out[38]==pal[21]);
    scene.sprites[0].size=0x10;

    scene.sprites[0].attr=0x2547;memset(v.vram+0x547*32,0x55,32);
    memset(out,0,sizeof out);memset(s_priority,0,sizeof out/4);
    draw_scene_sprites(&v,0,out,796,238,pal);CHECK(out[38]==pal[21]);
    scene.sprites[0].attr=0x2548;s_frame_zone=1;
    memset(out,0,sizeof out);memset(s_priority,0,sizeof out/4);
    draw_scene_sprites(&v,0,out,796,238,pal);CHECK(out[38]==pal[21]);
    /* Mapping capture establishes ownership before publication. A reuse
     * of the same tile range by a different mapping carries no such tag. */
    SceneFrame *previous_capture=s_capture_frame;s_capture_frame=&scene;
    scene.count=0;s_capture_slot=1;
    word(g_rom,S3_MONKEY_MAP,2);word(g_rom,S3_MONKEY_MAP+2,1);
    memset(g_rom+S3_MONKEY_MAP+4,0,6);
    add_mapping(S3_MONKEY_MAP,0,0x548,0,0,0,0,0,256);
    CHECK(scene.count==1 && (scene.sprites[0].size&0xD0)==SPRITE_MONKEY_ART);
    word(g_rom,0x1000,2);word(g_rom,0x1002,1);memset(g_rom+0x1004,0,6);
    add_mapping(0x1000,0,0x548,0,0,0,0,0,256);
    CHECK(scene.count==2 && !(scene.sprites[1].size&SPRITE_MONKEY_ART));
    s_capture_frame=previous_capture;
    s_display=old;s_frame_level=level;s_frame_zone=zone;
    s_aiz_monkey_ready=s_aiz_monkey_attempted=0;
}
static void test_hcz_turbo_spiker_art(void)
{
    static GVDP v;static SceneFrame scene;uint32_t out[796],pal[64]={0};
    memset(&v,0,sizeof v);memset(&scene,0,sizeof scene);
    const SceneFrame *old=s_display;s_display=&scene;
    int level=s_frame_level;unsigned zone=s_frame_zone;
    s_frame_level=1;s_frame_zone=1;s_camera=s_camera_y=0;
    scene.scene=1;scene.count=3;
    CHECK(native_art_owner(S3_ART_BANK+0x161212u)==SPRITE_TURBO_SPIKER);
    CHECK(!native_art_owner(S3_ART_BANK+0x55D26u)); /* hidden terrain cover */
    scene.sprites[0]=(SceneSprite){-64,0,0x2500,0,0,256,SPRITE_TURBO_SPIKER<<8|1};
    scene.sprites[1]=(SceneSprite){100,0,0x2500,0,0,256,SPRITE_TURBO_SPIKER<<8|2};
    scene.sprites[2]=(SceneSprite){400,0,0x2500,0,0,256,3}; /* water owns the live bank */
    memset(s_turbo_art,0x12,sizeof s_turbo_art);s_turbo_art_attempted=s_turbo_art_ready=1;
    memset(v.vram+0x500*32,0x55,32);
    pal[17]=0xFF110000;pal[18]=0xFF220000;pal[21]=0xFF550000;
    memset(out,0,sizeof out);memset(s_priority,0,796);draw_scene_sprites(&v,0,out,796,238,pal);
    CHECK(out[174]==pal[17] && out[175]==pal[18]);
    CHECK(out[338]==pal[21] && out[638]==pal[21]);
    s_frame_zone=0;memset(out,0,sizeof out);memset(s_priority,0,796);
    draw_scene_sprites(&v,0,out,796,238,pal);CHECK(out[174]==pal[21]);
    s_display=old;s_frame_level=level;s_frame_zone=zone;
    s_turbo_art_attempted=s_turbo_art_ready=0;
}
static unsigned zoom_fixture(unsigned object) { (void)object;return 128; }
static void test_hcz_surface_extent(void)
{
    static GVDP v;uint32_t out[796],pal[64]={0};
    CHECK(configure("32:9"));s_requested_width=796;g_ram[0xFE10]=1;
    memset(&s_build,0,sizeof s_build);s_build.scene=1;
    word(g_rom,S3_HCZ_SURFACE_MAP+2,0x10);unsigned p=S3_HCZ_SURFACE_MAP+0x10;
    word(g_rom,p,3);
    for(unsigned n=0;n<3;++n) {
        word(g_rom,p+2+n*6,0x000C);word(g_rom,p+4+n*6,0);
        word(g_rom,p+6+n*6,(unsigned)(-96+(int)n*64));
    }
    add_mapping(S3_HCZ_SURFACE_MAP,1,0x842E,4,96,100,0,0,256);
    add_mapping(S3_HCZ_SURFACE_MAP,1,0x842E,4,288,100,0,0,256);
    CHECK(s_build.count==6);
    extend_hcz_surface(S3_HCZ_SURFACE_MAP,1,0x842E,4,96,100,256);
    CHECK(s_build.count>6);
    for(unsigned n=6;n<s_build.count;++n)
        CHECK(s_build.sprites[n].x+32<=0 || s_build.sprites[n].x>=320);
    memset(&v,0,sizeof v);memset(v.vram+0x42E*32,0x11,128);pal[1]=0xFF123456;
    memset(out,0,sizeof out);memset(s_priority,0,sizeof out/4);
    const SceneFrame *old=s_display;s_display=&s_build;s_camera=s_camera_y=0;
    draw_scene_sprites(&v,100,out,796,238,pal);
    for(int x=0;x<796;++x)CHECK(out[x]==(((x-238)&63)<32?pal[1]:0));
    unsigned count=s_build.count;s_requested_width=320;
    extend_hcz_surface(S3_HCZ_SURFACE_MAP,1,0x842E,4,96,100,256);CHECK(s_build.count==count);
    s_requested_width=796;g_ram[0xFE10]=0;
    extend_hcz_surface(S3_HCZ_SURFACE_MAP,1,0x842E,4,96,100,256);CHECK(s_build.count==count);
    s_display=old;CHECK(configure("off"));
}
static void test_native_sprite_art_ownership(void)
{
    GVDP v={0};SceneFrame scene={0};uint32_t out[32],pal[64]={0};
    const SceneFrame *previous=s_display;int level=s_frame_level;
    CHECK(native_art_owner(S3_EXPLOSION_MAP)==1);
    CHECK(native_art_owner(S3_ART_BANK+0x161CB8u)==2);
    CHECK(native_art_owner(S3_ART_BANK+0x30502u)==3);
    CHECK(native_art_owner(S3_SPRING_MAP)==4);
    CHECK(native_art_owner(S3_SPRING_MAP+22u)==4);
    CHECK(native_art_owner(S3_CAPSULE_MAP)==5);
    CHECK(native_art_owner(S3_ART_BANK+0x163F22u)==5);
    CHECK(native_art_owner(S3_ART_BANK+0x164016u)==6);
    CHECK(!native_art_owner(0));
    scene.scene=1;scene.count=1;s_display=&scene;s_frame_level=1;s_camera=s_camera_y=0;
    pal[1]=0xFFFF0000;pal[2]=0xFF00FF00;
    for(unsigned owner=1;owner<=5;++owner) {
        const NativeArt *a=&s_native_art[owner-1];
        memset(s_native_art_cache[owner-1].pixels,0x11,a->bytes);
        s_native_art_cache[owner-1].pixels[0]=0x10;
        s_native_art_cache[owner-1].attempted=s_native_art_cache[owner-1].ready=1;
        memset(v.vram+a->tile*32,0x22,a->bytes+32);
        scene.sprites[0]=(SceneSprite){4,0,(uint16_t)a->tile,0,0,256,(uint16_t)(owner<<8)};
        memset(out,0,sizeof out);memset(s_priority,0,32);draw_scene_sprites(&v,0,out,32,0,pal);
        CHECK(out[4]==pal[1] && !out[5] && out[6]==pal[1]);
        scene.sprites[0].attr=(uint16_t)(a->tile+a->bytes/32);
        memset(out,0,sizeof out);memset(s_priority,0,32);draw_scene_sprites(&v,0,out,32,0,pal);
        CHECK(out[4]==pal[2]); /* unrelated tiles keep their live owner */
        scene.sprites[0].attr=(uint16_t)a->tile;scene.sprites[0].slot=0;
        memset(out,0,sizeof out);memset(s_priority,0,32);draw_scene_sprites(&v,0,out,32,0,pal);CHECK(out[4]==pal[2]);
    }
    /* Mapping capture publishes the identity with the immutable scene. */
    s_capture_frame=&s_build;memset(&s_build,0,sizeof s_build);
    word(g_rom,S3_EXPLOSION_MAP,2);word(g_rom,S3_EXPLOSION_MAP+2,1);
    memset(g_rom+S3_EXPLOSION_MAP+4,0,6);
    add_mapping(S3_EXPLOSION_MAP,0,0x5A0,4,4,0,0,0,256);
    CHECK(s_build.count==1 && (s_build.sprites[0].slot>>8)==1);
    CHECK(sprite_slot(&s_build.sprites[0])==s_capture_slot);
    /* Art identity must not obscure the object used by fractional motion. */
    SceneFrame *a=&ix_previous()->scene,*b=&ix_current()->scene;
    unsigned ac=a->code[7],bc=b->code[7];
    int16_t ax=a->ox[7],ay=a->oy[7],bx=b->ox[7],by=b->oy[7];
    double phase=s_interpolation_phase;s_interpolation_phase=.5;
    a->code[7]=b->code[7]=0x1234;a->ox[7]=100;b->ox[7]=108;a->oy[7]=50;b->oy[7]=54;
    SceneSprite moving={0,0,0,0,0,256,0x107};int dx=0,dy=0;
    presentation_object_delta(&moving,&dx,&dy);CHECK(dx==-4 && dy==-2);
    a->code[7]=ac;b->code[7]=bc;a->ox[7]=ax;a->oy[7]=ay;b->ox[7]=bx;b->oy[7]=by;
    s_interpolation_phase=phase;
    uint8_t pixel=99;CHECK(!native_art_pixel(65535,0,0,0,&pixel) && pixel==99);
    memset(s_native_art_cache,0,sizeof s_native_art_cache);s_display=previous;s_frame_level=level;
}
static void test_native_placement_residency(void)
{
    memset(g_ram,0,sizeof g_ram);s_placement_count=s_placement_base=0;s_loader_active=0;
    CHECK(configure("32:9"));width(796,224,320,224);
    g_ram[0xF600]=12;g_ram[0xF711]=1;write32(0xB000,1);
    word(g_ram,0xFE10,0x701);word(g_ram,0x8000,256);word(g_ram,0x8008,0x8100);
    write16(0xEE78,0x200);write16(0xEE7C,0x700);write16(0xB010,0x485);
    /* The real MHZ2 entry's placement fields, beyond the original preload
     * interval at this camera. The fixture supplies only its dispatch marker,
     * leaving native respawn and slot ownership observable. */
    longword(g_rom,S3_PLACEMENTS+7*8+4,0x100000);
    word(g_rom,0x100000,0x4E8);word(g_rom,0x100002,0x7EC);
    g_rom[0x100004]=0x82;g_rom[0x100005]=0x20;word(g_rom,0x100006,65535);
    write32(0xEF5A,0x110000);
    longword(g_rom,0x110000+0x82*4,0x123456);
    longword(g_rom,0x5CC96+0x82*4,0x123456);
    spawn_scene();
    CHECK(!scene_read32(0xFFB0DE) && scene_read32(0xFFB128)==0x123456);
    CHECK(ram16(0xB138)==0x4E8 && ram16(0xB13C)==0x7EC && g_ram[0xB154]==0x20);
    CHECK(ram16(0xB170)==0xEB00 && g_ram[0xEB00]==0x80);
    /* Independently reproduce the retail Clear_SpriteRingMem traversal:
     * its LEA precedes the test, so B0DE is never visited. Preserve lower
     * persistent bits while releasing only reservations of live actors. */
    g_ram[0xEB00]=0x85;
    unsigned native_slot=0xB0DE;
    for(unsigned n=0;n<90;++n) {
        native_slot+=0x4A;
        if(scene_read32(0xFF0000u+native_slot) && ram16(native_slot+0x48))
            g_ram[ram16(native_slot+0x48)]&=127;
    }
    CHECK(native_slot==0xCAE2 && g_ram[0xEB00]==5);
    write32(0xB128,0); /* The ensuing native bonus/act initialization clears actors. */
    spawn_scene();
    CHECK(scene_read32(0xFFB128)==0x123456 && g_ram[0xEB00]==0x85);
    /* A killed/collected actor can intentionally retain bit7 without a live
     * owner. It must not be resurrected by a generic orphan sweep. */
    write32(0xB128,0);spawn_scene();
    CHECK(!scene_read32(0xFFB128) && g_ram[0xEB00]==0x85);
    /* Clear native eligibility, as on MHZ's act handoff: an earlier host
     * allocation must not suppress it. The final native slot is usable too. */
    g_ram[0xEB00]=0;
    for(unsigned o=0xB128;o<0xCAE2;o+=0x4A)write32(o,1);
    spawn_scene();
    CHECK(!scene_read32(0xFFB0DE) && scene_read32(0xFFCAE2)==0x123456);
    CHECK(ram16(0xCB2A)==0xEB00 && g_ram[0xEB00]==0x80);
    g_ram[0xEB00]=0;spawn_scene();
    CHECK(s_pool_pressure==1 && !g_ram[0xEB00] && !scene_read32(0xFFB0DE));
    /* Within the original 128px-aligned preload interval, only the ROM
     * cursor may admit a placement. Fragment creation intentionally clears
     * its bit without moving that cursor; a stationary scan must not reload
     * the parent. Keep the native front/back pointers and coarse cells too. */
    memset(g_ram+0xB128,0,0xCAE2+0x4A-0xB128);
    write16(0xEE78,0x400);g_ram[0xF76C]=4;
    write16(0xF76E,0x400);write16(0xF770,0x700);
    write32(0xF772,0x100006);write32(0xF776,0x100000);
    write16(0xF77A,0xEB01);write16(0xF77C,0xEB00);
    write16(0xF7DA,0x380);write16(0xEF64,0x680);
    uint8_t cursor[18];memcpy(cursor,g_ram+0xF76C,sizeof cursor);
    for(unsigned tick=0;tick<128;++tick) {
        int handled=s3_video_hook(S3_LOAD_UPDATE);
        CHECK(!g_ram[0xEB00] && !scene_read32(0xFFB128));
        CHECK(!handled);
        CHECK(!memcmp(cursor,g_ram+0xF76C,sizeof cursor));
        CHECK(ram16(0xF7DA)==0x380 && ram16(0xEF64)==0x680);
    }
    CHECK(configure("off"));
}

#ifndef SONIC3_STANDALONE
static void test_incomplete_aiz_vine(void)
{
    memset(g_ram,0,sizeof g_ram);
    unsigned root=0xB128,first=root+0x4A,second=first+0x4A;
    write32(root,0x22442);
    write8(root+0x2C,9);
    write16(root+0x36,2);
    write16(root+0x3E,first);
    write16(root+0x48,0xEB3D);
    write8(0xEB3D,0x80);
    write32(first,0x2248A);
    write16(first+0x3C,root);
    write16(first+0x3E,second);
    write32(second,0x2251E);
    write16(second+0x3C,root);
    CHECK(!retry_incomplete_aiz_vines()); /* a slot owned by someone else */
    CHECK(scene_read32(0xFF0000u+second)==0x2251E);
    write16(second+0x3C,first);
    for(unsigned o=second+0x4A;o<=0xCAE2;o+=0x4A)write32(o,1);
    CHECK(!retry_incomplete_aiz_vines()); /* only the two owned slots would be free */
    for(unsigned o=second+0x4A;o<=0xCAE2;o+=0x4A)write32(o,0);
    CHECK(retry_incomplete_aiz_vines());
    CHECK(scene_read32(0xFF0000u+root)==0x2237E && !ram16(root+0x36) && !ram16(root+0x3E));
    CHECK(!scene_read32(0xFF0000u+first) && !scene_read32(0xFF0000u+second));
    CHECK(ram16(root+0x48)==0xEB3D && g_ram[0xEB3D]==0x80);
}
#endif
static void test_fbz_title_card_ownership(void)
{
#ifndef SONIC3_STANDALONE
    static GVDP v;static SceneFrame scene;static uint8_t before[65536];
    uint32_t out[796],pal[64]={0};const SceneFrame *previous=s_display;
    CHECK(configure("32:9"));width(796,224,320,224);
    memset(&v,0,sizeof v);memset(&scene,0,sizeof scene);
    scene.scene=1;scene.count=1;s_display=&scene;s_frame_level=1;s_frame_zone=4;
    s_camera=s_camera_y=0;pal[1]=0xFFFF0000;pal[2]=0xFF00FF00;
    for(unsigned n=0;n<2;++n) {
        const NativeArt *a=&s_fbz_art[n];unsigned owner=SPRITE_FBZ_BUTTON+n;
        memset(s_fbz_art_cache[n].pixels,0x11,a->bytes);
        s_fbz_art_cache[n].attempted=s_fbz_art_cache[n].ready=1;
        memset(v.vram+a->tile*32,0x22,a->bytes);
        scene.sprites[0]=(SceneSprite){4,0,(uint16_t)a->tile,0,0,256,(uint16_t)(owner<<8)};
        memset(out,0,sizeof out);memset(s_priority,0,796);
        draw_scene_sprites(&v,0,out,796,238,pal);CHECK(out[242]==pal[1]);
        /* A native-size render still consumes the installed VDP patterns. */
        memset(out,0,sizeof out);memset(s_priority,0,796);
        draw_scene_sprites(&v,0,out,320,0,pal);CHECK(out[4]==pal[2]);
    }
    memset(s_fbz_art_cache,0,sizeof s_fbz_art_cache);
    memset(g_ram,0,sizeof g_ram);s_capture_frame=&s_build;
    g_ram[0xF600]=12;g_ram[0xFE10]=4;g_ram[0xF711]=1;
    word(g_ram,0x8000,64);word(g_ram,0x8008,0x8100);word(g_ram,0xEEAA,0xFFF);
    write16(0xEE80,0x1000);write32(0xB000,S3_WAIT_ONSCREEN);
    write32(0xB034,0x89494);g_ram[0xB004]=6;g_ram[0xB006]=g_ram[0xB007]=32;
    write16(0xB010,0xF38);write16(0xB014,64);
    /* The native allocator can put the card in its final inclusive slot.
     * Its lifetime must still authorize the initial margin-only pose. */
    write32(0xCAE2,1);write32(0xCAEE,S3_TITLE_CARD_MAP);
    CHECK(level_title_card_active());
    word(g_ram,0xAC00,2);word(g_ram,0xAC02,0xB000);
    uint8_t saved_map[10];memcpy(saved_map,g_rom+0x8977C,sizeof saved_map);
    memset(g_rom+0x8977C,0,sizeof saved_map);word(g_rom,0x8977C,2);word(g_rom,0x8977E,1);
    memcpy(before,g_ram,sizeof before);capture_objects();
    unsigned found=0;
    for(unsigned n=0;n<s_build.count;++n)if((s_build.sprites[n].slot>>8)==SPRITE_FBZ_BLASTER) {
        CHECK(s_build.sprites[n].x==-200 && s_build.sprites[n].y==64);
        CHECK(s_build.sprites[n].attr==0xA506);++found;
    }
    CHECK(found==1 && !memcmp(before,g_ram,sizeof before));
    const SceneFrame *captured=s_display;s_display=&s_build;
    s_frame_level=1;s_frame_zone=4;s_camera=0x1000;s_camera_y=0;
    pal[18]=pal[2];
    memset(out,0,sizeof out);memset(s_priority,0,796);
    draw_scene_sprites(&v,64,out,796,238,pal);CHECK(out[38]==pal[18]);
    s_display=captured;
    publish_sprites();CHECK(!memcmp(before,g_ram,sizeof before));
    /* No preview starts the guest, leaks into native width or survives an
     * unrelated waiting callback. The existing card visibility gate stays. */
    s_requested_width=320;capture_objects();
    for(unsigned n=0;n<s_build.count;++n)CHECK((s_build.sprites[n].slot>>8)!=SPRITE_FBZ_BLASTER);
    s_requested_width=796;write32(0xB034,0x89496);capture_objects();
    for(unsigned n=0;n<s_build.count;++n)CHECK((s_build.sprites[n].slot>>8)!=SPRITE_FBZ_BLASTER);
    memcpy(g_rom+0x8977C,saved_map,sizeof saved_map);s_display=previous;CHECK(configure("off"));
#endif
}
#ifndef SONIC3_STANDALONE
static int fbz_boss_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)ram;
    *cell=(uint16_t)(background?2+((x>>4)&1):1);
    /* A mismatched physical scroll would sample a different world row. */
    if(y!=(background?0x28C:0x58C) && y!=(background?0x28D:0x58D))*cell=4;
    return 1;
}
#endif
static void test_fbz_boss_plane_ownership(void)
{
#ifndef SONIC3_STANDALONE
    static GVDP v;static uint8_t before[65536];uint32_t native[320]={0},out[796];
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    write32(0xB000,0x1234);g_ram[0xF600]=12;g_ram[0xF711]=1;
    word(g_ram,0xFE10,0x401);word(g_ram,0xEEC0,4);word(g_ram,0xEEC2,0x10);
    word(g_ram,0x8000,128);word(g_ram,0x8002,128);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE80,0x2B30);word(g_ram,0xEE84,0x58C);word(g_ram,0xEE90,0x28C);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    /* Actual FBZ2 event ownership: physical A scrolls with the clouds,
     * physical B with the stage. Poison both uploaded name tables. */
    v.vsram[0]=0x28C;v.vsram[1]=0x58C;
    word(v.vram,0xF000,(uint16_t)-0x530);word(v.vram,0xF002,(uint16_t)-0x2B30);
    for(unsigned i=0;i<64*32;++i){word(v.vram,0xC000+i*2,4);word(v.vram,0xE000+i*2,4);}
    for(unsigned y=0;y<8;++y)for(unsigned x=0;x<4;++x)v.vram[32+y*4+x]=x<2?0x11:0;
    memset(v.vram+64,0x22,32);memset(v.vram+96,0x33,32);memset(v.vram+128,0x44,32);
    v.cram[1]=0xE;v.cram[2]=0xE0;v.cram[3]=0xE00;v.cram[4]=0xEEE;
    memset(&s_build,0,sizeof s_build);s_build.scene=1;
    s_build.camera_x=0x2B30;s_build.camera_y=0x58C;publish_sprites();
    memcpy(v.vram+0xF800,g_ram+0xF800,640);s3_video_set_world_cell(fbz_boss_cell);
    for(unsigned priority=0;priority<4;++priority) {
        for(unsigned n=0;n<4;++n) {
            word(g_ram,0x9008+n*2,1|((priority&1)?0x8000:0));
            word(g_ram,0x9010+n*2,2|((priority&2)?0x8000:0));
            word(g_ram,0x9018+n*2,3|((priority&2)?0x8000:0));
            word(g_ram,0x9020+n*2,4);
        }
        memcpy(before,g_ram,sizeof before);GVDP untouched=v;
        for(unsigned line=0;line<2;++line) {
            scanline(&v,(int)line,native,320,out,796);
            for(int x=0;x<796;++x) {
                int nx=x-s_native_x;
                int fg=((nx+0x2B30)&7)<4 && (priority&1) && !(priority&2);
                uint32_t bg=((nx+0x530)>>4)&1?0xFF0000FFu:0xFF00FF00u;
                CHECK(out[x]==(fg?0xFFFF0000u:bg));
            }
        }
        CHECK(!memcmp(before,g_ram,sizeof before) && !memcmp(&untouched,&v,sizeof v));
    }
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
#endif
}
static void test_fbz_preboss_art_ownership(void)
{
#ifndef SONIC3_STANDALONE
    static GVDP v;static SceneFrame scene;uint32_t out[796],pal[64]={0};
    const SceneFrame *previous=s_display;int level=s_frame_level;
    unsigned zone=s_frame_zone,act=s_frame_act;
    memset(&v,0,sizeof v);memset(&scene,0,sizeof scene);
    CHECK(native_art_owner(0x53518)==SPRITE_FBZ_PREBOSS);
    s_display=&scene;scene.scene=1;scene.count=1;
    s_frame_level=1;s_frame_zone=4;s_frame_act=1;s_camera=s_camera_y=0;
    pal[1]=0xFFFF0000;pal[2]=0xFF00FF00;pal[5]=0xFF0000FF;
    for(unsigned bank=2;bank<4;++bank) {
        const NativeArt *a=&s_fbz_art[bank];
        memset(s_fbz_art_cache[bank].pixels,0x12,a->bytes);
        s_fbz_art_cache[bank].pixels[0]=0x10;
        s_fbz_art_cache[bank].attempted=s_fbz_art_cache[bank].ready=1;
        memset(v.vram+a->tile*32,0x55,a->bytes+32);
        scene.sprites[0]=(SceneSprite){-64,0,(uint16_t)a->tile,0,(uint8_t)(bank==2?2:0),256,SPRITE_FBZ_PREBOSS<<8};
        memset(out,0,sizeof out);memset(s_priority,0,796);
        draw_scene_sprites(&v,0,out,796,238,pal);
        CHECK(out[174]==pal[1] && !out[175] && out[176]==pal[1]);
        /* Native priority still hides a low-priority preview. */
        memset(out,0,sizeof out);memset(s_priority,1,796);
        draw_scene_sprites(&v,0,out,796,238,pal);CHECK(!out[174]);
        scene.sprites[0].attr|=0x8000;
        memset(out,0,sizeof out);memset(s_priority,1,796);
        draw_scene_sprites(&v,0,out,796,238,pal);CHECK(out[174]==pal[1]);
        /* Both the native viewport of a wide frame and a native-size
         * output keep installed VRAM, even before its PLC arrives. */
        scene.sprites[0].x=4;
        memset(out,0,sizeof out);memset(s_priority,0,796);
        draw_scene_sprites(&v,0,out,796,238,pal);CHECK(out[242]==pal[5]);
        memset(out,0,sizeof out);memset(s_priority,0,796);
        draw_scene_sprites(&v,0,out,320,0,pal);CHECK(out[4]==pal[5]);
        scene.sprites[0].x=-64;
        scene.sprites[0].attr=(uint16_t)(a->tile+a->bytes/32);
        if(bank==2)scene.sprites[0].attr=0x3A2; /* Immediately before cloud bank. */
        memset(v.vram+(scene.sprites[0].attr&2047u)*32,0x55,32);
        memset(out,0,sizeof out);memset(s_priority,0,796);
        draw_scene_sprites(&v,0,out,796,238,pal);CHECK(out[174]==pal[5]);
    }
    memset(s_fbz_art_cache,0,sizeof s_fbz_art_cache);
    s_display=previous;s_frame_level=level;s_frame_zone=zone;s_frame_act=act;
#endif
}
static void test_waiting_knuckles_palette(void)
{
    static GVDP v;static SceneFrame scene;uint32_t out[796],pal[64]={0};
    CHECK(configure("32:9"));width(796,224,320,224);
    memset(&v,0,sizeof v);memset(&scene,0,sizeof scene);
    v.cram[17]=0xEEE;memset(v.vram+32,0x22,32);
    word(g_rom,S3_KNUX_PREVIEW_PALETTE+4,0xE00);
    pal[18]=0xFFFF0000;scene.scene=1;scene.count=1;
    scene.sprites[0]=(SceneSprite){-230,0,0x2001,0,0,256,0x600};
    s_display=&scene;s_frame_level=1;s_camera=s_camera_y=0;
    GVDP original=v;static uint8_t ram[65536];memcpy(ram,g_ram,sizeof ram);
    memset(out,0,sizeof out);memset(s_priority,0,796);
    draw_scene_sprites(&v,0,out,796,238,pal);
    CHECK(out[8]==genesis_dac_cram_to_argb(0xE00,GENESIS_DAC_NORMAL));
    scene.sprites[0].x=8;memset(out,0,sizeof out);memset(s_priority,0,796);
    draw_scene_sprites(&v,0,out,796,238,pal);
    CHECK(out[246]==pal[18]);
    CHECK(!memcmp(&v,&original,sizeof v) && !memcmp(ram,g_ram,sizeof ram));
    s_display=NULL;CHECK(configure("off"));
}
static void test_hcz_rush_extent(void)
{
    static GVDP v;uint32_t out[1603],pal[64]={0};
    CHECK(configure("32:9"));g_ram[0xFE10]=1;g_ram[0xFE11]=0;
    word(g_ram,0xEE78,0x680);
    memset(&v,0,sizeof v);memset(v.vram+0x392*32,0x11,16*32);
    memset(v.vram+0x3AA*32,0x22,16*32);pal[33]=0xFF123456;pal[34]=0xFF654321;
    const SceneFrame *old=s_display;s_display=&s_build;
    unsigned old_level=s_frame_level,old_zone=s_frame_zone,old_act=s_frame_act;
    s_frame_level=1;s_frame_zone=1;s_frame_act=0;
    for(unsigned frame=0;frame<4;++frame) {
        unsigned p=S3_HCZ_RUSH_MAP+0x10+frame*16;
        word(g_rom,S3_HCZ_RUSH_MAP+frame*2,p-S3_HCZ_RUSH_MAP);word(g_rom,p,2);
        word(g_rom,p+2,0xE00F);word(g_rom,p+4,0x18);word(g_rom,p+6,frame<2?0x50:0x30);
        word(g_rom,p+8,0x000F);word(g_rom,p+10,0x30);word(g_rom,p+12,frame<2?0x60:0x20);
        for(unsigned width=796;width<=1603;width+=807) {
            s_requested_width=(int)width;memset(&s_build,0,sizeof s_build);
            s_build.scene=1;s_build.camera_x=s_camera=0x680;s_camera_y=0;
            extend_hcz_rush(S3_HCZ_RUSH_MAP,frame,0x437A,4,0x40,80,256);
            CHECK(s_build.count>0);
            int origin=((int)width-320)/2;
            for(unsigned row=0;row<2;++row) {
                memset(out,0,sizeof out);memset(s_priority,HCZ_RUSH_BACKING|((row+1)<<4),width);
                draw_scene_sprites(&v,row?80:48,out,(int)width,origin,pal);
                for(int x=0;x<(int)width;++x) {
                    int nx=x-origin;
                    int first=0x40+(frame<2?(row?0x60:0x50):(row?0x20:0x30))+32;
                    CHECK(out[x]==(nx>=first && nx<0x300?pal[33+row]:0));
                }
            }
        }
    }
    /* The closed current uses its authored two-row vertical extent. Its
     * higher opening must remain dry before the water starts moving. */
    memset(out,0,sizeof out);memset(s_priority,HCZ_RUSH_BACKING|0x10,1603);
    draw_scene_sprites(&v,16,out,1603,641,pal);
    CHECK(!out[641+350]);
    /* Moving water still fills the raised opening, clipped by real roof. */
    memset(&s_build,0,sizeof s_build);s_build.scene=1;
    s_build.camera_x=s_camera=0x680;s_camera_y=0;
    extend_hcz_rush(S3_HCZ_RUSH_MAP,0,0x437A,4,0x40,80,256);
    memset(out,0,sizeof out);memset(s_priority,HCZ_RUSH_BACKING|0x10,1603);
    s_priority[641+400]=0;
    draw_scene_sprites(&v,16,out,1603,641,pal);
    CHECK(out[641+200]==pal[33] && out[641+350]==pal[33] && !out[641+400]);
    unsigned count=s_build.count;s_requested_width=320;
    extend_hcz_rush(S3_HCZ_RUSH_MAP,0,0x437A,4,0x40,80,256);CHECK(s_build.count==count);
    s_requested_width=796;g_ram[0xFE11]=1;
    extend_hcz_rush(S3_HCZ_RUSH_MAP,0,0x437A,4,0x40,80,256);CHECK(s_build.count==count);
    g_ram[0xFE11]=0;
    extend_hcz_rush(S3_HCZ_RUSH_MAP,0,0x437A,5,0x40,80,256);CHECK(s_build.count==count);
    s_frame_level=old_level;s_frame_zone=old_zone;s_frame_act=old_act;
    s_display=old;CHECK(configure("off"));
}
static void test_icz_exit_snow_extent(void)
{
    static GVDP v;uint32_t out[1603],pal[64]={0};uint8_t before[65536];
    CHECK(configure("32:9"));memset(g_ram,0,sizeof g_ram);g_ram[0xF600]=12;
    word(g_ram,0xFE10,0x501);word(g_ram,0xEE84,0x660);
    unsigned map=S3_ART_BANK+0x163C44u,p=map+0x60;
    word(g_rom,map+0x22*2,0x60);word(g_rom,p,2);
    word(g_rom,p+2,0xF00F);word(g_rom,p+4,0x10);word(g_rom,p+6,0xFFF0);
    word(g_rom,p+8,0x100C);word(g_rom,p+10,0x20);word(g_rom,p+12,0xFFF0);
    memset(&v,0,sizeof v);memset(v.vram+0x10*32,0x11,20*32);pal[33]=0xFFFFFFFF;
    const SceneFrame *old=s_display;s_display=&s_build;
    for(unsigned width=796;width<=1603;width+=807)for(unsigned cam=0x4760;cam<=0x47A0;cam+=0x40){
        s_requested_width=(int)width;word(g_ram,0xEE80,cam);
        memset(&s_build,0,sizeof s_build);s_build.scene=1;
        s_build.camera_x=s_camera=(int)cam;s_build.camera_y=s_camera_y=0x660;
        s_capture_slot=1;memcpy(before,g_ram,sizeof before);
        extend_icz_snow(map,0x22,0x4000,4,0x4894-(int)cam,0x70,256);
        CHECK(s_build.count>0&&!memcmp(before,g_ram,sizeof before));
        int origin=((int)width-320)/2;
        for(unsigned row=0;row<2;++row){
            memset(out,0,sizeof out);memset(s_priority,0,width);
            draw_scene_sprites(&v,row?0x80:0x60,out,(int)width,origin,pal);
            for(int x=0;x<(int)width;++x){
                int nx=x-origin;
                CHECK(out[x]==(nx>=0x48A4-(int)cam?pal[33]:0));
            }
        }
    }
    unsigned count=s_build.count;s_requested_width=320;
    extend_icz_snow(map,0x22,0x4000,4,0xF4,0x70,256);CHECK(s_build.count==count);
    s_requested_width=796;word(g_ram,0xFE10,0x500);
    extend_icz_snow(map,0x22,0x4000,4,0xF4,0x70,256);CHECK(s_build.count==count);
    word(g_ram,0xFE10,0x501);
    extend_icz_snow(map,0x21,0x4000,4,0xF4,0x70,256);CHECK(s_build.count==count);
    extend_icz_snow(map,0x22,0x4000,4,0xD4,0x70,256);CHECK(s_build.count==count);
    s_display=old;CHECK(configure("off"));
}
static void test_hcz_brick_palette(void)
{
    static GVDP v;uint32_t out[796],palette[64]={0};
    memset(&v,0,sizeof v);memset(v.vram+0x392*32,0x99,16*32);
    palette[41]=0xFF2468AC;palette[57]=0xFF135724;
    const SceneFrame *old=s_display;s_display=&s_build;
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.count=1;
    s_build.sprites[0].attr=0x4392;s_build.sprites[0].zoom=256;
    unsigned old_zone=s_frame_zone,old_act=s_frame_act;
    s_frame_zone=1;s_frame_act=0;s_camera=s_camera_y=0;
    const unsigned pieces[]={0x2F,0x17,0x6F,0x7F};
    for(unsigned n=0;n<4;n++){
        s_build.sprites[0].size=(uint8_t)pieces[n];
        memset(out,0,sizeof out);memset(s_priority,0,796);
        draw_scene_sprites(&v,0,out,796,0,palette);
        int sample=(pieces[n]&0x40)?400:0;
        if(pieces[n]&0x40){
            s_build.sprites[0].x=400;
            memset(out,0,sizeof out);memset(s_priority,0,796);
            draw_scene_sprites(&v,0,out,796,0,palette);
        }
        /* The original current recolors the backing with palette 2. The
         * widened continuation must carry exactly the same active colors. */
        CHECK(out[sample]==palette[41]);
        s_build.sprites[0].x=0;
    }
    /* Native width, other areas and the actual water front keep their art. */
    for(unsigned n=0;n<4;n++){
        s_frame_zone=n==1?0:1;s_frame_act=n==2;
        s_build.sprites[0].size=n==3?15:0x2F;
        memset(out,0,sizeof out);memset(s_priority,0,796);
        draw_scene_sprites(&v,0,out,n?796:320,0,palette);
        CHECK(out[0]==palette[41]);
    }
    s_frame_zone=old_zone;s_frame_act=old_act;s_display=old;
}
static void test_hcz_world_brick_colors(void)
{
    GVDP v={0};uint32_t out[796]={0},palette[64]={0};
    CHECK(hcz_rush_backing_tag(0x60B2,57,0x500)==(HCZ_RUSH_BACKING|0x90));
    CHECK(!hcz_rush_backing_tag(0xC009,57,0x500));
    CHECK(!hcz_rush_backing_tag(0x60B2,41,0x500));
    CHECK(!hcz_rush_backing_tag(0x60B2,57,0x980));
    const SceneFrame *old=s_display;s_display=&s_build;
    unsigned old_level=s_frame_level,old_zone=s_frame_zone,old_act=s_frame_act,old_menu=s_frame_menu;
    s_frame_level=1;s_frame_zone=1;s_frame_act=0;s_frame_menu=MENU_NONE;
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.count=1;
    s_build.camera_x=s_camera=0x400;s_build.camera_y=s_camera_y=0;
    s_build.sprites[0]=(SceneSprite){.x=100,.y=0,.attr=0x4392,.size=0x2F,.zoom=256,.slot=SPRITE_HCZ_RUSH_BRICK<<8};
    for(unsigned i=0;i<16;++i)palette[32+i]=0xFF123400u+i;
    memset(s_priority,0,796);for(unsigned n=0;n<32;++n)s_priority[338+n]=(uint8_t)(HCZ_RUSH_BACKING|((n%15+1)<<4));
    s_priority[343]=0; /* actual solid roof, not wall backing */
    draw_scene_sprites(&v,0,out,796,238,palette);
    for(unsigned i=0;i<32;++i)CHECK(out[338+i]==(i==5?0:palette[32+i%15+1]));
    s_frame_level=old_level;s_frame_zone=old_zone;s_frame_act=old_act;s_frame_menu=old_menu;s_display=old;
}
static void test_hcz_brick_fractional_phase(void)
{
    static GVDP v;uint32_t out[796],palette[64]={0};
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    memset(&v,0,sizeof v);memset(&s_build,0,sizeof s_build);
    for(unsigned col=0;col<4;col++)for(unsigned row=0;row<4;row++)
        memset(v.vram+(1+col*4+row)*32,(int)((col+1)*17),32);
    for(unsigned n=1;n<=4;n++)palette[n]=0xFF000000u+n;
    s_build.scene=1;s_build.count=1;s_build.sprites[0].x=320;
    s_build.sprites[0].y=0;s_build.sprites[0].size=0x2F;
    s_build.sprites[0].attr=1;s_build.sprites[0].zoom=256;s_build.sprites[0].slot=1;
    const SceneFrame *old=s_display;s_display=&s_build;
    memset(&ix_previous()->scene,0,sizeof ix_previous()->scene);
    memset(&ix_current()->scene,0,sizeof ix_current()->scene);
    memset(ix_current()->pattern_bytes,0,sizeof ix_current()->pattern_bytes);
    memset(ix_current()->sprite_lines,0,sizeof ix_current()->sprite_lines);
    ix_previous()->scene.code[1]=ix_current()->scene.code[1]=1;
    ix_previous()->scene.ox[1]=0;ix_current()->scene.ox[1]=32;
    s_camera=s_camera_y=0;s_interpolating=1;
    for(unsigned phase=1;phase<4;phase++) {
        s_interpolation_phase=phase*.25;
        memset(out,0,sizeof out);memset(s_priority,0,796);
        draw_scene_sprites(&v,0,out,796,238,palette);
        /* Advancing a32px repeating brick field must not slide its texture
         * by8/16/24px between native frames. Its leading edge still moves. */
        CHECK(out[558]==palette[1]);
    }
    s_interpolating=0;s_display=old;CHECK(configure("off"));
}
static void test_object_zoom(void)
{
    memset(g_ram,0,sizeof g_ram);CHECK(configure("off"));
    s3_video_set_object_zoom(zoom_fixture);
    CHECK(enabled() && width(2560,720,320,224)==320);
    CHECK(s3_video_main_cpu_divisor()==1); /* no widescreen CPU policy */
    word(g_rom,0x6000,2);word(g_rom,0x6002,1);
    word(g_rom,0x6004,0xF005);word(g_rom,0x6006,0);word(g_rom,0x6008,0xFFF0);
    s_build.count=0;add_mapping(0x6000,0,0,0,32,32,0,0,128);
    CHECK(s_build.count==1 && s_build.sprites[0].x==24 && s_build.sprites[0].y==24);
    CHECK(s_build.sprites[0].zoom==128);
    s3_video_set_object_zoom(NULL);CHECK(!enabled());
}
static void test_level_select_word_edges(void)
{
    static GVDP v;uint32_t native[320],out[1603];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("32:9"));g_ram[0xF600]=0x28;
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    for(unsigned t=0;t<6;++t) {
        memset(v.vram+t*32,(int)(t+1)*17,32);v.cram[49+t]=(uint16_t)(t*0x222);
    }
    for(unsigned y=0;y<32;++y)for(unsigned x=0;x<64;++x)
        word(v.vram,0xE000+(y*64+x)*2,0x6000+(x<40?(x+1)%6:5));
    for(unsigned x=0;x<320;++x)native[x]=0xFF123456;
    memset(&s_build,0,sizeof s_build);publish_sprites();
    const int canvases[]={320,398,523,796,1603};
    for(unsigned c=0;c<5;++c)for(int scroll=0;scroll<48;scroll+=7) {
        word(v.vram,0xF002,(unsigned)-scroll);
        scanline(&v,0,native,320,out,canvases[c]);int origin=(canvases[c]-320)/2;
        for(int x=0;x<canvases[c];++x) {
            int nx=x-origin,bx=(nx+scroll)%48;if(bx<0)bx+=48;
            uint32_t expected=genesis_dac_cram_to_argb(v.cram[49+(bx/8+1)%6],GENESIS_DAC_NORMAL);
            if(out[x]!=(nx>=0 && nx<320?native[nx]:expected))
                fprintf(stderr,"level-select width%d scroll%d x%d actual%08x expected%08x layout%d level%d\n",canvases[c],scroll,x,out[x],expected,level_select_layout(&v),s_frame_level);
            CHECK(out[x]==(nx>=0 && nx<320?native[nx]:expected));
        }
    }
    /* Native mode/zone assignments happen before the outgoing menu fades.
     * Neither title reflection nor a bonus renderer owns those old planes. */
    const unsigned destinations[][2]={{4,0},{0x8C,0x1300},{0x8C,0x1400},{0x8C,0x1500}};
    word(v.vram,0xF002,0);
    for(unsigned scroll_mode=0;scroll_mode<2;++scroll_mode)
    for(unsigned d=0;d<sizeof destinations/sizeof *destinations;++d) {
        v.reg[11]=scroll_mode?3:0;
        g_ram[0xF600]=(uint8_t)destinations[d][0];word(g_ram,0xFE10,destinations[d][1]);
        scanline(&v,0,native,320,out,796);
        for(int x=0;x<796;++x) {
            int nx=x-238,bx=nx%48;if(bx<0)bx+=48;
            uint32_t expected=genesis_dac_cram_to_argb(v.cram[49+(bx/8+1)%6],GENESIS_DAC_NORMAL);
            CHECK(out[x]==(nx>=0 && nx<320?native[nx]:expected));
        }
        CHECK(!s_frame_bonus);
    }
    CHECK(configure("off"));
}
static void test_bonus_hud_position(void)
{
#ifndef SONIC3_STANDALONE
    static GVDP v,before;uint32_t native[320],out[796],palette[64],shadow[64];
    memset(&v,0,sizeof v);v.reg[1]=64;v.reg[5]=0x78;
    v.cram[1]=0xE;v.cram[2]=0xE0;
    for(unsigned i=0;i<64;++i){palette[i]=genesis_dac_cram_to_argb(v.cram[i],GENESIS_DAC_NORMAL);shadow[i]=palette[i];}
    word(v.vram,0xF000,136);v.vram[0xF003]=1;
    word(v.vram,0xF004,0x86D2);word(v.vram,0xF006,144);
    word(v.vram,0xF008,136);word(v.vram,0xF00C,0x8123);word(v.vram,0xF00E,328);
    memset(v.vram+0x6D2*32,0x22,32);memcpy(&before,&v,sizeof v);
    for(int x=0;x<320;++x)native[x]=0xFF778899u;
    test_bonus_hud_renders=0;
    CHECK(bonus_without_layers(&v,0,native,320,palette,shadow,1,0)==native);
    const uint32_t *clean=bonus_without_layers(&v,8,native,320,palette,shadow,1,0);
    CHECK(clean!=native && test_bonus_hud_renders==1 && clean[16]==palette[1]);
    CHECK(!vram16(&s_bonus_hud_free,0xF000));
    CHECK(vram16(&s_bonus_hud_free,0xF008)==136);
    memset(s_world_frame,0,65536);
    bonus_scanline(&v,8,0x14,clean,320,out,796,palette,shadow,NULL);
    bonus_draw_hud(&v,8,out,796,palette);
    CHECK(out[16]==palette[2] && out[238+16]==palette[1]);
    CHECK(!memcmp(&before,&v,sizeof v));
    CHECK(bonus_without_layers(&v,40,native,320,palette,shadow,1,0)==native);
#endif
}
static void test_native_bonus(void)
{
    static GVDP v;uint32_t native[320],out[796];
    static uint8_t before[65536];
#ifdef SONIC3_STANDALONE
    const unsigned last=0x13;
#else
    const unsigned last=0x15;
#endif
    CHECK(configure("off"));CHECK(configure("32:9"));
    for(unsigned zone=0x13;zone<=last;zone++) {
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        v.reg[1]=64;v.cram[1]=0xE;
        g_ram[0xF600]=12;g_ram[0xFE10]=(uint8_t)zone;g_ram[0xF711]=1;
        write32(0xB000,0x123456);word(g_ram,0x8000,16);word(g_ram,0x8008,0x8100);
        CHECK(bonus_stage() && !gameplay() && !level_ready());
        CHECK(s3_video_main_cpu_divisor()==1);
        g_cpu.D[0]=0x12345678;g_cpu.A[1]=0x87654321;g_cpu.A[4]=0x76543210;
        s3_video_hook(S3_RING_RANGE);s3_video_hook(S3_RING_STATUS);s3_video_hook(0x1A8D2);
        CHECK(g_cpu.D[0]==0x12345678 && g_cpu.A[1]==0x87654321 && g_cpu.A[4]==0x76543210);
        capture_objects();CHECK(s_build.scene==3 && !s_build.count);publish_sprites();
        memcpy(before,g_ram,sizeof before);
        for(int y=0;y<224;y++) {
            for(int x=0;x<320;x++)native[x]=0xFF000000u|((unsigned)y<<16)|(unsigned)x;
            native_row_calls=0;scanline_lazy(&v,y,320,out,796,test_native_row,native,NULL);
            CHECK(native_row_calls==1);
            for(int x=0;x<796;x++)CHECK(out[x]==(x>=238 && x<558?native[x-238]:0xFF000000u));
        }
        CHECK(!memcmp(before,g_ram,sizeof before));
        /* The installed bonus survives an early mode/zone assignment, then
         * retires at the completed native fade, including full white. */
        g_ram[0xFE10]=0;g_ram[0xF600]=0x0C;
        scanline(&v,0,native,320,out,796);CHECK(s_frame_bonus && !s_frame_level);
        g_ram[0xF600]=0x8C;
        scanline(&v,0,native,320,out,796);CHECK(s_frame_bonus && !s_frame_level);
        for(unsigned i=0;i<64;i++)v.cram[i]=0xEEE;
        scanline(&v,0,native,320,out,796);
        CHECK(!s_frame_bonus);
        for(unsigned x=0;x<796;x++)CHECK(out[x]==genesis_dac_cram_to_argb(0xEEE,GENESIS_DAC_NORMAL));
    }
    CHECK(configure("off"));
}
static void test_bonus_margins(void)
{
    static GVDP v;uint32_t native[320],out[796],palette[64],shadow[64];
    memset(&v,0,sizeof v);v.reg[1]=64;v.reg[4]=7;v.reg[16]=1;v.reg[13]=0x3F;v.reg[11]=3;
    v.cram[1]=0xE;v.cram[2]=0xE00;
    for(unsigned n=0;n<64;n++) {
        palette[n]=genesis_dac_cram_to_argb(v.cram[n],GENESIS_DAC_NORMAL);
        shadow[n]=genesis_dac_cram_to_argb(v.cram[n],GENESIS_DAC_SHADOW);
    }
    memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);
    for(unsigned n=0;n<64*32;n++)word(v.vram,0xE000+n*2,1);
    word(v.vram,0xE000+63*2,2);
    for(unsigned n=0;n<320;n++)native[n]=0xFF123400u+n;
    s_world_frame[0xF711]=1;
    bonus_scanline(&v,0,0x15,native,320,out,796,palette,shadow,NULL);
    CHECK(out[237]==palette[2] && out[558]==palette[1]);
    for(unsigned n=0;n<320;n++)CHECK(out[238+n]==native[n]);
    /* Use the installed per-row scroll, not a stretched finite native image. */
    word(v.vram,0xFC00+8*4+2,8);
    bonus_scanline(&v,8,0x14,native,320,out,796,palette,shadow,NULL);
    CHECK(out[237]==palette[1]);
    test_private_planes=1;
    bonus_scanline(&v,80,0x14,native,320,out,796,palette,shadow,NULL);
    CHECK(out[558]==genesis_dac_cram_to_argb(0xE0,GENESIS_DAC_NORMAL));
    v.reg[12]=8;
    bonus_scanline(&v,80,0x14,native,320,out,796,palette,shadow,NULL);
    CHECK(out[558]==genesis_dac_cram_to_argb(0xE0,GENESIS_DAC_SHADOW));
    test_private_planes=0;
    /* A selected bonus ID cannot turn the previous menu's RAM into a
     * level layout while the native loading card is still on screen. */
    s_world_frame[0xF711]=0;
    bonus_scanline(&v,0,0x15,native,320,out,796,palette,shadow,NULL);
    for(int x=0;x<796;++x)CHECK(out[x]==(x>=238 && x<558?native[x-238]:palette[0]));
}
static void test_gumball_authored_extent(void)
{
    static GVDP v;uint32_t native[320],out[796],palette[64],shadow[64];
    memset(&v,0,sizeof v);memset(s_world_frame,0,sizeof s_world_frame);s_world_frame[0xF711]=1;
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[13]=0x3C;v.reg[16]=1;v.reg[11]=7;
    v.cram[1]=0xE;v.cram[2]=0xE00;v.cram[3]=0xE0;
    for(unsigned i=0;i<64;++i)palette[i]=shadow[i]=genesis_dac_cram_to_argb(v.cram[i],GENESIS_DAC_NORMAL);
    for(unsigned i=1;i<4;++i)memset(v.vram+i*32,(int)(i*17),32);
    for(unsigned i=0;i<64*32;++i)word(v.vram,0xE000+i*2,2);
    word(v.vram,0xF000,(unsigned)-96);
    word(s_world_frame,0x8000,4);word(s_world_frame,0x8002,4);
    word(s_world_frame,0x8008,0x8100);word(s_world_frame,0x8028,0x8140);
    memset(s_world_frame+0x8100,1,4);memset(s_world_frame+0x8140,2,4);
    for(unsigned i=0;i<64;++i){word(s_world_frame,128+i*2,1);word(s_world_frame,256+i*2,3);}
    for(unsigned i=0;i<4;++i){word(s_world_frame,0x9008+i*2,1);word(s_world_frame,0x9018+i*2,3);}
    s_frame_fg_x=96;s_frame_fg_y=1024;s_frame_bg_y=0;
    for(unsigned i=0;i<320;++i)native[i]=0xFF123400u+i;
    bonus_scanline(&v,0,0x13,native,320,out,796,palette,shadow,NULL);
    for(int x=0;x<796;++x) {
        int nx=x-238,wx=nx+96;
        CHECK(out[x]==(nx>=0 && nx<320?native[nx]:wx>=0 && wx<512?palette[1]:palette[2]));
    }
    /* The authored outer walls wrap their eight layout rows. The entire
     * native chamber, including its independent machine column, is intact. */
}
static int bonus_world_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)ram;(void)y;CHECK(x>=0 && x<(background?768:640));
    *cell=background?(x>=512?3:2):1;return 1;
}
static void test_bonus_authored_planes(void)
{
    static GVDP v;uint32_t native[320],out[796],palette[64],shadow[64];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    memset(s_world_frame,0,sizeof s_world_frame);s_world_frame[0xF711]=1;
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[16]=1;v.reg[13]=0x3C;
    v.cram[1]=0xE;v.cram[2]=0xE00;v.cram[3]=0xE0;
    for(unsigned i=0;i<64;i++)palette[i]=shadow[i]=genesis_dac_cram_to_argb(v.cram[i],GENESIS_DAC_NORMAL);
    for(unsigned n=1;n<4;n++)memset(v.vram+n*32,(int)(n*17),32);
    for(unsigned n=0;n<64*32;n++)word(v.vram,0xE000+n*2,2);
    word(v.vram,0xF000,(unsigned)-160);word(v.vram,0xF002,(unsigned)-96);
    word(s_world_frame,0x8000,5);word(s_world_frame,0x8002,6);
    for(unsigned n=1;n<4;n++)for(unsigned i=0;i<4;i++)word(s_world_frame,0x9000+n*8+i*2,n);
    s_frame_fg_x=160;s_frame_fg_y=0;s_frame_bg_y=0;
    for(unsigned n=0;n<320;n++)native[n]=0xFF123400u+n;
    s3_video_set_world_cell(bonus_world_cell);
    bonus_scanline(&v,0,0x14,native,320,out,796,palette,shadow,NULL);
    /* Finite foreground crosses the native edge; decorative B wraps its
     * authored768px map instead of the partially installed512px cache. */
    CHECK(out[237]==palette[1]);
    CHECK(out[0]==palette[3] && out[795]==palette[3]);
    for(unsigned n=0;n<320;n++)CHECK(out[238+n]==native[n]);
    /* Glowing Sphere reaches camera B=-4 at its left wall. A 16-bit
     * unsigned reference adds 65536, which changes the phase of its 768px
     * authored map by 256px and selects an unrelated strip in the margin. */
    word(s_world_frame,0x8000,0);word(s_world_frame,0xEE8C,0xFFFC);
    word(v.vram,0xF002,4);
    bonus_scanline(&v,0,0x14,native,320,out,796,palette,shadow,NULL);
    CHECK(out[0]==palette[3]);
    for(unsigned n=0;n<320;n++)CHECK(out[238+n]==native[n]);
    s3_video_set_world_cell(NULL);
}
static void test_glowing_ring_ownership(void)
{
#ifndef SONIC3_STANDALONE
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    memset(g_ram,0,sizeof g_ram);g_ram[0xF600]=12;word(g_ram,0xFE10,0x1400);
    write32(0xB000,0x1234);word(g_ram,0xEE80,160);word(g_ram,0xEEAA,0xFFF);
    const unsigned pointer=S3_RINGS+0x14*8,table=0x180000;
    uint8_t old_pointer[4],old_map[8],old_table[20];
    memcpy(old_pointer,g_rom+pointer,4);memcpy(old_map,g_rom+S3_RING_MAP,8);
    memcpy(old_table,g_rom+table,20);s3_video_set_ring_layout(NULL);
    longword(g_rom,pointer,table);
    const unsigned xs[]={64,400,600,800};
    for(unsigned i=0;i<4;++i){word(g_rom,table+i*4,xs[i]);word(g_rom,table+i*4+2,100);}
    longword(g_rom,table+16,0xFFFFFFFFu);
    word(g_rom,S3_RING_MAP,0);word(g_rom,S3_RING_MAP+2,0);
    word(g_rom,S3_RING_MAP+4,1);word(g_rom,S3_RING_MAP+6,0);
    /* The vertically sorted bonus list has no leading sentinel and owns
     * its separate status table. Do not invent rings after collection. */
    word(g_ram,0x8604,0x8000);uint8_t before[65536];memcpy(before,g_ram,sizeof before);
    capture_objects();CHECK(s_build.scene==3 && s_build.count==2);
    CHECK(s_build.sprites[0].x==-96 && s_build.sprites[1].x==240);
    CHECK(!s_build.sprites[0].slot && !s_build.sprites[0].hud);
    CHECK(!memcmp(before,g_ram,sizeof before));
    word(g_ram,0x8600,0x8000);capture_objects();
    CHECK(s_build.count==1 && s_build.sprites[0].x==240);
    memcpy(g_rom+pointer,old_pointer,4);memcpy(g_rom+S3_RING_MAP,old_map,8);
    memcpy(g_rom+table,old_table,20);CHECK(configure("off"));
#endif
}
static void test_slots_complete_board(void)
{
#ifndef SONIC3_STANDALONE
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&s_build,0,sizeof s_build);
    word(g_rom,0x1D64,0);word(g_rom,0x1D64+128,256);
    word(g_ram,0xEE78,960);word(g_ram,0xEE7C,960);
    for(unsigned y=0;y<16;y++)for(unsigned x=0;x<16;x++) {
        word(g_ram,0x7800+(y*16+x)*4,(unsigned)((int)x*24-180));
        word(g_ram,0x7802+(y*16+x)*4,(unsigned)((int)y*24-180));
    }
    g_ram[0x3000+43*128+32]=g_ram[0x3000+43*128+63]=1;
    write32(0x7008,0x10000);word(g_ram,0x700C,0);word(g_ram,0x700E,1);
    word(g_rom,0x10000,0x10);g_rom[0x10010]=1;
    g_rom[0x10011]=0xF4;g_rom[0x10012]=0xA;word(g_rom,0x10013,0);g_rom[0x10015]=0xF4;
    s_build.scene=3;capture_slots_board();
    CHECK(s_build.count==2);
    CHECK(s_build.sprites[0].x==-224 && s_build.sprites[1].x==520);
    CHECK(s_build.sprites[0].y==-8 && s_build.sprites[1].y==-8);
    CHECK(s_build.sprites[0].attr==1 && s_build.sprites[1].attr==1);
    /* A partially initialized matrix cannot publish a different board pose. */
    s_build.count=0;word(g_ram,0xEE78,961);capture_slots_board();CHECK(!s_build.count);
    word(g_ram,0xEE78,960);g_ram[0xF600]=12;g_ram[0xFE10]=0x15;g_ram[0xF62A]=8;
    g_ram[0xF806]=0x55;capture_slots_vblank();
    CHECK(s_build.count==0 && s_history[s_serial%3].count==2);
    CHECK(s_history[s_serial%3].sat[6]==0x55);
    capture_slots_vblank();
    CHECK(s_build.count==0 && s_history[s_serial%3].count==2);
    CHECK(configure("off"));
#endif
}
static void test_bonus_entry_publication(void)
{
    GVDP v={0};v.reg[5]=0x7C;
    memset(g_ram,0,sizeof g_ram);CHECK(configure("off"));CHECK(configure("32:9"));
    g_ram[0xF600]=12;g_ram[0xFE10]=1;
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.count=1;
    s_build.sprites[0].x=10;publish_sprites();
    memcpy(v.vram+0xF800,g_ram+0xF800,640);select_scene(&v,0);
    CHECK(s_display && s_display->sprites[0].x==10);
    /* The last level SAT can finish DMA after the bonus zone is assigned.
     * Retain its matching publication, not the earlier displayed pose. */
    s_build.sprites[0].x=20;g_ram[0xF806]=1;publish_sprites();
    memcpy(v.vram+0xF800,g_ram+0xF800,640);g_ram[0xFE10]=0x13;
    select_scene(&v,1);CHECK(s_display && s_display->scene==1 && s_display->sprites[0].x==20);
    /* A premature bonus tag with the same installed SAT contains no level
     * mappings. It must not replace the outgoing level during its fade. */
    s_build.scene=3;s_build.count=0;publish_sprites();
    select_scene(&v,1);CHECK(s_display && s_display->scene==1 && s_display->sprites[0].x==20);
    v.vram[0xF806]^=2;select_scene(&v,1);
    CHECK(s_display && s_display->scene==1 && s_display->sprites[0].x==20);
    CHECK(configure("off"));
}
static void test_native_demo_publication(void)
{
    GVDP v={0};v.reg[5]=0x7C;
    memset(g_ram,0,sizeof g_ram);CHECK(configure("off"));CHECK(configure("32:9"));
    g_ram[0xF600]=12;g_ram[0xFE10]=1;
    write32(0xB000,1);word(g_ram,0x8000,16);word(g_ram,0x8008,0x8100);
    s_loader_active=0;
    word(g_ram,S3_DEMO,1);
    g_ram[0xF711]=1;g_ram[0xF600]=8;CHECK(s3_video_main_cpu_divisor()==1);
    /* Wide drawing must not alter the native demo's loader, ring interval,
     * cull result or simulated render-visible flag. */
    g_cpu.D[0]=0x12345678u;g_cpu.A[1]=0x1234;g_cpu.A[2]=0x5678;g_cpu.A[4]=0x9ABC;
    CHECK(!s3_video_hook(S3_LOAD_UPDATE));CHECK(!s_loader_active);
    s3_video_hook(S3_RING_RANGE);s3_video_hook(S3_RING_STATUS);s3_video_hook(S3_SWING_PLATFORM_CULL);
    CHECK(g_cpu.D[0]==0x12345678u && g_cpu.A[1]==0x1234 &&
          g_cpu.A[2]==0x5678 && g_cpu.A[4]==0x9ABC);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.count=1;
    s_visible_count=1;s_visible_objects[0]=0xB000;g_ram[0xB004]=4;
    s_build.sprites[0].x=10;publish_sprites();CHECK(g_ram[0xB004]==4);
    memcpy(v.vram+0xF800,g_ram+0xF800,640);select_scene(&v,0);
    CHECK(s_display && s_display->sprites[0].x==10);
    /* A real Start changes the mode before the last outgoing level SAT is
     * queued. Prefer that newly installed pose, then hold it during fade. */
    s_frame_level=1;s_frame_zone=1;s_frame_act=0;g_ram[0xF600]=4;
    capture_objects();CHECK(s_build.scene==1 && !s_build.title);
    s_build.count=1;s_build.sprites[0].x=20;g_ram[0xF806]=1;publish_sprites();
    memcpy(v.vram+0xF800,g_ram+0xF800,640);select_scene(&v,1);
    CHECK(s_display && s_display->scene==1 && s_display->sprites[0].x==20);
    v.vram[0xF806]^=2;select_scene(&v,1);
    CHECK(s_display && s_display->sprites[0].x==20);
    word(g_ram,S3_DEMO,0);g_ram[0xF600]=12;
    CHECK(s3_video_main_cpu_divisor()==8);
    s_visible_count=1;s_visible_objects[0]=0xB000;publish_sprites();
    CHECK(g_ram[0xB004]==132); /* Ordinary gameplay retains wide visibility. */
    /* A margin-only waiting enemy must not upload over a returning card.
     * Native SAT visibility still starts it; wide visibility resumes when
     * the card has retired. */
    write32(0xB000,S3_WAIT_ONSCREEN);g_ram[0xB004]=4;
    write32(0xB0DE,1);write32(0xB0EA,S3_TITLE_CARD_MAP);
    publish_sprites();CHECK(g_ram[0xB004]==4);
    g_ram[0xB004]=132;publish_sprites();CHECK(g_ram[0xB004]==132);
    write32(0xB0DE,0);g_ram[0xB004]=4;
    publish_sprites();CHECK(g_ram[0xB004]==132);
    /* LBZ's walking cutscene ends on native SAT visibility. Drawing him in
     * a wider margin must not prolong the walk or hold the player's input. */
    write32(0xB000,S3_LBZ_KNUX);g_ram[0xB005]=14;g_ram[0xB004]=4;
    s_build.count=1;s_build.sprites[0].x=350;
    publish_sprites();CHECK(g_ram[0xB004]==4 && s_build.count==1);
    g_ram[0xB004]=132;publish_sprites();CHECK(g_ram[0xB004]==132);
    g_ram[0xB005]=12;g_ram[0xB004]=4;
    publish_sprites();CHECK(g_ram[0xB004]==132);
    CHECK(configure("off"));
}
static void test_title_card_edges(void)
{
    GVDP v={0};uint32_t native[320],out[1603];
    memset(g_ram,0,sizeof g_ram);CHECK(configure("off"));CHECK(configure("32:9"));
    g_ram[0xF600]=0x88;g_ram[0xFE10]=2;
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.cram[1]=14;
    memset(v.vram+32,0x11,32);
    for(unsigned n=0;n<320;++n)native[n]=0xFF123456u;
    unsigned o=0xB172;write32(o,0x9000);write32(o+0xC,S3_TITLE_CARD_MAP);
    write16(o+0x10,448);write16(o+0x14,128);
    word(g_ram,0xAC00,2);word(g_ram,0xAC02,(uint16_t)o);
    unsigned p=S3_TITLE_CARD_MAP+0x40;
    word(g_rom,p,1);g_rom[p+2]=g_rom[p+3]=0;
    word(g_rom,p+4,1);word(g_rom,p+6,0);
    const unsigned frames[]={6,3,2,1},targets[]={0x120,0x17C,0x184,0xC0};
    for(unsigned n=0;n<4;++n) {
        word(g_rom,S3_TITLE_CARD_MAP+frames[n]*2,0x40);
        g_ram[o+0x22]=(uint8_t)frames[n];write16(o+0x46,(uint16_t)targets[n]);
        capture_objects();CHECK(s_build.count==1 && s_build.sprites[0].hud==6+n);
    }
    g_ram[o+0x22]=6;write16(o+0x46,0x120);
    capture_objects();publish_sprites();memcpy(v.vram+0xF800,g_ram+0xF800,640);
    /* A mapping whose native left reaches320 must reach the requested right
     * edge. This uses finite8px art, including odd adaptive canvas widths. */
    const int canvases[]={320,398,796,1603};
    for(unsigned n=0;n<4;++n) {
        scanline(&v,0,native,320,out,canvases[n]);CHECK(s_frame_menu==MENU_TITLE_CARD);
        for(int x=0;x<canvases[n];++x)CHECK(out[x]==0xFF000000u);
    }
    /* The next entering pixel is already at the expanded edge, rather than
     * first appearing at the old320px clip. No native clipped copy remains. */
    write16(o+0x10,447);capture_objects();publish_sprites();
    scanline(&v,0,native,320,out,796);
    for(int x=0;x<796;++x)CHECK(out[x]==(x>=793?0xFFFF0000u:0xFF000000u));
    write16(o+0x10,0x120);capture_objects();publish_sprites();
    scanline(&v,0,native,320,out,796);
    for(int x=0;x<796;++x)CHECK(out[x]==(x>=398 && x<406?0xFFFF0000u:0xFF000000u));
    /* Native SAT lists the name before the red banner, so its opaque text
     * stays in front where they overlap. Preserve that first-sprite rule. */
    s_display_frame.count=2;s_display_frame.sprites[1]=s_display_frame.sprites[0];
    s_display_frame.sprites[1].hud=9;s_display_frame.sprites[1].slot=7;
    s_display_frame.sprites[1].attr=2;memset(v.vram+64,0x22,32);v.cram[2]=0xE00;
    uint32_t colors[64];for(unsigned i=0;i<64;++i)colors[i]=genesis_dac_cram_to_argb(v.cram[i],GENESIS_DAC_NORMAL);
    memset(s_priority,0,796);for(int x=0;x<796;++x)out[x]=0xFF000000u;
    draw_scene_sprites(&v,0,out,796,238,colors);
    for(int x=0;x<796;++x)CHECK(out[x]==(x>=398 && x<406?0xFFFF0000u:0xFF000000u));
    size_t bytes=presentation_state_save(NULL,0);uint8_t *blob=(uint8_t*)malloc(bytes);CHECK(blob);
    CHECK(presentation_state_save(blob,bytes)==bytes);
    s_frame_menu=MENU_NONE;s_display_frame.sprites[0].hud=0;s_display=NULL;
    CHECK(presentation_state_load(blob,bytes,1));free(blob);
    CHECK(s_frame_menu==MENU_TITLE_CARD && s_display==&s_display_frame);
    CHECK(s_display->sprites[0].hud==6 && s_display->sprites[1].hud==9);
    memset(s_priority,0,796);for(int x=0;x<796;++x)out[x]=0xFF000000u;
    draw_scene_sprites(&v,0,out,796,238,colors);
    for(int x=0;x<796;++x)CHECK(out[x]==(x>=398 && x<406?0xFFFF0000u:0xFF000000u));
    CHECK(title_card_black(&v));
    /* Incoming level name tables may be installed before its fade begins. */
    word(v.vram,0xC000,1);v.cram[47]=14;s_display_frame.scene=1;
    CHECK(title_card_black(&v));
    s_display_frame.count=3;s_display_frame.sprites[2]=s_display_frame.sprites[0];
    s_display_frame.sprites[2].hud=0;s_display_frame.sprites[2].x=10;
    memset(s_priority,0,796);for(int x=0;x<796;++x)out[x]=0xFF000000u;
    draw_scene_sprites(&v,0,out,796,238,colors);
    CHECK(out[248]==0xFF000000u);
    v.cram[17]=0x200;CHECK(!title_card_black(&v));
    s_display_frame.scene=0;s_display_frame.count=2;
    CHECK(!title_card_black(&v));word(v.vram,0xC000,0);
    v.vram[0]=1;CHECK(!title_card_black(&v));v.vram[0]=0;
    v.cram[17]=v.cram[47]=0;
    /* A bonus card with a different authored target keeps its native layout. */
    write16(o+0x46,0xC8);capture_objects();CHECK(s_build.sprites[0].hud==2);
    /* Gumball's loading card owns its complete words on both hosts. */
    g_ram[0xF600]=8;g_ram[0xFE10]=0x13;g_ram[0xF711]=0;
    g_ram[o+0x22]=19;write16(o+0x46,0xC8);
    word(g_rom,S3_TITLE_CARD_MAP+19*2,0x40);
    word(g_rom,S3_TITLE_CARD_MAP+20*2,0x40);
    unsigned stale=o+0x4A;write32(stale,0x9000);
    write32(stale+0xC,S3_TITLE_CARD_MAP);g_ram[stale+0x22]=6;
    write16(stale+0x10,240);write16(stale+0x14,135);
    word(g_ram,0xAC00,4);word(g_ram,0xAC04,(uint16_t)stale);
    capture_objects();
    CHECK(s_build.bonus_card_valid && s_build.count==2);
    CHECK(s_build.sprites[0].y==0 && s_build.sprites[1].x-s_build.sprites[0].x==96);
    CHECK(s_build.sprites[0].hud==SCENE_BONUS_CARD && s_build.sprites[1].hud==SCENE_BONUS_CARD);
    CHECK(configure("off"));
}
static void test_file_select(void)
{
    static GVDP v;
    GVDPRasterRow raster={0};raster.width=raster.count=320;raster.display=1;
    static uint8_t before[65536];
    uint32_t native[320],out[1792];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("fit"));
    g_ram[0xF600]=0x4C;v.reg[1]=64;v.reg[2]=0x38;v.reg[4]=6;
    v.reg[3]=0x38;v.reg[18]=0x80;
    v.reg[5]=0x7C;v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=3;
    v.cram[1]=0xE;v.cram[2]=0xE0;v.cram[3]=0xE00;v.cram[4]=0xEEE;
    for(unsigned tile=1;tile<=4;++tile)memset(v.vram+tile*32,tile*17,32);
    memset(v.vram+0x29F*32,0x33,32);
    for(unsigned row=0;row<2;++row) {
        for(unsigned col=0;col<40;++col)word(v.vram,0xE000+row*128+col*2,col<20?1:2);
        word(v.vram,0xC000+row*256+2,0x829F);
        word(v.vram,0xC000+row*256+252,0x829F);
    }
    for(unsigned n=0;n<40*28;++n)s_menu_map[n]=(n%40)<20?1:2;
    s_menu_map_ready=1;
    word(v.vram,0xE000+128+10*2,0x829F);
    for(unsigned x=0;x<320;++x)native[x]=0xFF123456;
    /* Capture a native-queued multi-sprite crossing the right edge and its
     * offscreen child; no SAT wrapping and no extra writes to guest state. */
    write32(0xB172,0x1234);write32(0xB17E,S3_FILE_SELECT_MAP);g_ram[0xB176]=64;
    word(g_ram,0xB182,128+316);word(g_ram,0xB186,128);g_ram[0xB194]=1;
    word(g_ram,0xB188,1);word(g_ram,0xB18A,128+330);word(g_ram,0xB18C,128);g_ram[0xB18F]=1;
    word(g_ram,0xAC00,2);word(g_ram,0xAC02,0xB172);
    word(g_rom,S3_FILE_SELECT_MAP+2,4);word(g_rom,S3_FILE_SELECT_MAP+4,1);word(g_rom,S3_FILE_SELECT_MAP+6,0);
    word(g_rom,S3_FILE_SELECT_MAP+8,0x8004);word(g_rom,S3_FILE_SELECT_MAP+10,0);
    memcpy(before,g_ram,sizeof before);capture_objects();
    CHECK(s_build.count==2 && s_build.sprites[0].hud==4 && s_build.sprites[1].x==330);
    publish_sprites();CHECK(!memcmp(before,g_ram,sizeof before));
    memcpy(v.vram+0xF800,g_ram+0xF800,640);
    /* Native exit changes mode before fading this same installed screen. */
    g_ram[0xF600]=4;before[0xF600]=4;
    const int widths[]={320,398,523,796,1792};
    for(unsigned w=0;w<sizeof widths/sizeof widths[0];++w)for(int scroll=0;scroll<=704;scroll+=352) {
        int canvas=widths[w],origin=(canvas-320)/2;
        word(v.vram,0xF002,(unsigned)-scroll);
        memset(raster.plane_a,0,sizeof raster.plane_a);
        memset(raster.opaque,0,sizeof raster.opaque);
        for(unsigned x=316;x<320;x++){raster.opaque[x]=raster.high[x]=1;raster.sprite[x]=4;}
        native_row_calls=0;
        scanline_lazy(&v,0,320,out,canvas,test_native_row,native,&raster);
        CHECK(!native_row_calls && s_frame_menu==MENU_SAVE && menu_raster_enabled(&v));
        for(int x=0;x<canvas;++x) {
            int nx=x-origin;
            if((nx>=320 && nx<324)||(nx>=330 && nx<338))CHECK(out[x]==0xFFFFFFFF);
        }
        memset(raster.opaque,0,sizeof raster.opaque);
        for(unsigned x=0;x<320;x++)raster.plane_a[x]=(uint8_t)(64+(x<160?1:2));
        for(unsigned x=80;x<88;x++)raster.plane_a[x]=0xC3;
        scanline_lazy(&v,8,320,out,canvas,test_native_row,native,&raster);
        for(int x=0;x<canvas;++x) {
            int nx=x-origin,card=nx+scroll;
            /* Stretch only unobscured scenery. The eight-pixel portrait and
             * every carousel card remain eight pixels at every canvas size. */
            uint32_t bg=(int64_t)x*320/canvas<160?0xFFFF0000:0xFF00FF00;
            uint32_t expected=(nx>=80 && nx<88)||(card>=8 && card<16)||
                (card>=1008 && card<1016)?0xFF0000FF:bg;
            CHECK(out[x]==expected);
        }
    }
    CHECK(!memcmp(before,g_ram,sizeof before));
    s_menu_map_ready=0;
}
static void test_competition_character_palette(void)
{
    static GVDP v;static SceneFrame scene;uint32_t out[796],pal[64]={0};
    memset(&v,0,sizeof v);memset(&scene,0,sizeof scene);
    const SceneFrame *old=s_display;s_display=&scene;s_frame_menu=MENU_COMPETITION;
    scene.count=1;scene.sprites[0]=(SceneSprite){-40,0,0x4001,0,SCENE_COMPETITION_CHARACTER,256,1};
    memset(v.vram+32,0x22,32);word(g_rom,S3_ART_BANK+0xA55E + (34-16)*2,0x84E);
    v.cram[34]=0xE22;pal[34]=genesis_dac_cram_to_argb(v.cram[34],GENESIS_DAC_NORMAL);
    /* Full, incoming and outgoing native white steps. The source portrait
     * remains red when the live bank is replaced by a blue stage palette. */
    const unsigned white[]={0xEEE,0x400,0xE20,0xEE,0xE,0};
    const unsigned expected[]={0x84E,0x400,0x844,0xC,0,0};
    for(unsigned phase=0;phase<sizeof white/sizeof white[0];phase++) {
        v.cram[17]=(uint16_t)white[phase];memset(out,0,sizeof out);memset(s_priority,0,796);
        draw_scene_sprites(&v,0,out,796,238,pal);
        CHECK(out[198]==genesis_dac_cram_to_argb((uint16_t)expected[phase],GENESIS_DAC_NORMAL));
        CHECK(out[237]==0 && out[238]==0);
    }
    /* Low-priority characters retain native shadow/highlight dimming after
     * their card leaves the hardware viewport. The selected sprite stays lit. */
    v.cram[17]=0xEEE;v.reg[12]=8;
    memset(out,0,sizeof out);memset(s_priority,0,796);
    draw_scene_sprites(&v,0,out,796,238,pal);
    CHECK(out[198]==genesis_dac_cram_to_argb(0x84E,GENESIS_DAC_SHADOW));
    scene.sprites[0].attr|=0x8000;memset(out,0,sizeof out);memset(s_priority,0,796);
    draw_scene_sprites(&v,0,out,796,238,pal);
    CHECK(out[198]==genesis_dac_cram_to_argb(0x84E,GENESIS_DAC_NORMAL));
    scene.sprites[0].attr&=~0x8000;v.reg[12]=0;
    /* An identical tile in unrelated mappings keeps its installed palette. */
    scene.sprites[0].hud=3;memset(out,0,sizeof out);memset(s_priority,0,796);
    draw_scene_sprites(&v,0,out,796,238,pal);CHECK(out[198]==pal[34]);
    /* Private atlases retain their own palette instead of borrowing retail colours. */
    scene.sprites[0].hud=SCENE_COMPETITION_CHARACTER;test_private_planes=1;
    memset(v.vram+32,0x11,32);memset(out,0,sizeof out);memset(s_priority,0,796);
    draw_scene_sprites(&v,0,out,796,238,pal);
    CHECK(out[198]==genesis_dac_cram_to_argb(0xE,GENESIS_DAC_NORMAL));
    test_private_planes=0;s_display=old;s_frame_menu=MENU_NONE;
}
static void test_competition_race(void)
{
    static GVDP v,before;uint32_t native[320],out[796];static uint8_t ram[65536];
    CHECK(configure("off"));CHECK(configure("32:9"));width(1,1,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);presentation_reset();
    s3_video_set_world_cell(NULL);s3_video_set_world_publish(NULL);
    g_ram[0xF600]=12;g_ram[0xF711]=1;g_ram[0xFE10]=14;
    word(g_ram,S3_COMPETITION,1);word(g_ram,0xEEAE,12);
    word(g_ram,0x8000,8);word(g_ram,0x8002,8);
    for(unsigned row=0;row<4;++row) {
        word(g_ram,0x8008+row*4,0x8100+row*8);
        word(g_ram,0x800A+row*4,0x8200+row*8);
        memset(g_ram+0x8200+row*8,(int)(row%3)+1,8);
    }
    for(unsigned n=1;n<=3;++n) {
        for(unsigned i=0;i<128;i+=2)word(g_ram,n*128+i,n);
        for(unsigned i=0;i<8;i+=2)word(g_ram,0x9000+n*8+i,n);
        memset(v.vram+n*32,(int)(n*17),32);
    }
    v.reg[1]=64;v.reg[2]=0x20;v.reg[4]=5;v.reg[5]=0x7C;
    v.reg[11]=3;v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=3;
    v.cram[1]=14;v.cram[2]=0xE0;v.cram[3]=0xE00;
    for(unsigned i=0;i<320;++i)native[i]=0xFF010203u+i;
    memcpy(ram,g_ram,sizeof ram);before=v;
    scanline(&v,0,native,320,out,796);
    CHECK(out[0]==0xFFFF0000u && !memcmp(out+238,native,sizeof native));
    CHECK(!memcmp(g_ram,ram,sizeof ram) && !memcmp(&v,&before,sizeof v));
    /* The second view installs a different VSRAM during the same frame.
     * It must not reuse line zero's background or a guessed split row. */
    v.vsram[1]=128;scanline(&v,1,native,320,out,796);
    CHECK(out[0]==0xFF00FF00u && !memcmp(out+238,native,sizeof native));
    v.vsram[1]=16;scanline(&v,112,native,320,out,796);
    CHECK(out[0]==0xFF00FF00u && !memcmp(out+238,native,sizeof native));
    /* Competition's short row mask wraps its map; ordinary levels keep
     * their existing 4096px mask. Foreground terrain extends in each view. */
    CHECK(world_attr_blocks_mask(g_ram,g_ram+0x9000,0,512,1,12)==1);
    CHECK(world_attr(g_ram,0,512,1)==0);
    memset(g_ram+0x8100,3,8);v.vsram[1]=0;
    scanline(&v,0,native,320,out,796);CHECK(out[558]==0xFF0000FFu);
    for(unsigned i=0;i<8;i+=2)word(g_ram,0x9008+i,0x8001);
    scanline(&v,0,native,320,out,796);CHECK(out[558]==0xFFFF0000u);
    for(unsigned i=0;i<8;i+=2)word(g_ram,0x9018+i,0x8003);
    scanline(&v,0,native,320,out,796);CHECK(out[558]==0xFF0000FFu);
    /* Keep a native SAT piece whole when it crosses the viewport edge.
     * Its original ordering/priority applies only to the added pixels. */
    memset(g_ram+0x8100,0,8);word(v.vram,0xF800,128);
    word(v.vram,0xF804,0x8003);word(v.vram,0xF806,128+318);
    scanline(&v,0,native,320,out,796);
    CHECK(out[557]==native[319] && out[558]==0xFF0000FFu && out[564]==0xFFFF0000u);
    /* Both race results and Time Attack results select their destination
     * before Pal_FadeToBlack clears Competition_mode. Their live HBlank
     * scroll/colour changes still belong to the outgoing paired canvas. */
    const unsigned exits[]={0xC0,0x28,4,0x44,0x50};
    for(unsigned i=0;i<sizeof exits/sizeof *exits;i++){
        g_ram[0xF600]=(uint8_t)exits[i];memcpy(ram,g_ram,sizeof ram);
        scanline(&v,0,native,320,out,796);
        CHECK(competition_world_ready() && out[558]==0xFF0000FFu);
        CHECK(!memcmp(out+238,native,sizeof native) && !memcmp(g_ram,ram,sizeof ram));
        v.vsram[1]=128;v.cram[2]=0x60;
        before=v;scanline(&v,112,native,320,out,796);
        CHECK(out[0]==genesis_dac_cram_to_argb(0x60,GENESIS_DAC_NORMAL));
        CHECK(!memcmp(out+238,native,sizeof native) && !memcmp(g_ram,ram,sizeof ram));
        CHECK(!memcmp(&v,&before,sizeof v));
        v.vsram[1]=0;v.cram[2]=0xE0;
    }
    word(g_ram,S3_COMPETITION,0);scanline(&v,0,native,320,out,796);
    CHECK(!competition_world_ready());
    CHECK(configure("off"));
}
static void test_competition_pre_cull(void)
{
    static GVDP v;static uint8_t before[65536];uint32_t native[320],out[796];
    CHECK(configure("off"));CHECK(configure("32:9"));width(1,1,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);presentation_reset();
    g_ram[0xF600]=12;g_ram[0xF711]=1;g_ram[0xFE10]=14;
    word(g_ram,S3_COMPETITION,1);word(g_ram,0xEEA8,1023);word(g_ram,0xEEAA,511);word(g_ram,0xEEAE,12);
    word(g_ram,0x8000,8);word(g_ram,0x8002,8);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE80,400);word(g_ram,0xEE6C,16);word(g_ram,0xEF3C,65535);
    word(g_ram,0xAC00,4);word(g_ram,0xAC02,0xB000);word(g_ram,0xAC04,0xB094);
    for(unsigned n=0;n<2;++n) {
        unsigned o=0xB000+n*0x94,map=0x1000+n*16;
        longword(g_ram,o,0x1234);g_ram[o+4]=(uint8_t)(4+(n?8:0));g_ram[o+6]=16;
        longword(g_ram,o+12,map);word(g_ram,o+10,0x8000);word(g_ram,o+16,n?730:350);word(g_ram,o+20,n?24:32);
        word(g_rom,map,2);word(g_rom,map+2,1);word(g_rom,map+4,0);word(g_rom,map+6,n?2:3);word(g_rom,map+8,0);
    }
    g_ram[0x7880+600]=42;g_ram[0x7D80+600]=92;g_ram[0xEF3E]=255;
    CHECK(competition_object_x(-864,12,1023)==160);
    CHECK(competition_object_x(-162,12,511)==-162 && competition_object_x(350,12,511)==350);
    CHECK(competition_object_x(-504,8,1023)==520);
    CHECK(competition_object_x(-512,8,1023)==512);
    CHECK(competition_object_x(-520,8,1023)==504);
    memcpy(before,g_ram,sizeof before);s3_video_hook(S3_CAPTURE);
    CHECK(s_build.scene==4 && s_build.count==3 && !memcmp(g_ram,before,sizeof before));
    s3_video_hook(S3_COMP_PUBLISH);s3_video_vblank();
    CHECK(!memcmp(g_ram,before,sizeof before) && s_history[s_serial%3].competition_sat[600]==92);
    v.reg[1]=64;v.reg[2]=0x20;v.reg[4]=5;v.reg[5]=0x7C;
    v.reg[11]=3;v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=3;
    v.cram[1]=14;v.cram[2]=0xE0;v.cram[3]=0xE00;
    memset(v.vram+64,0x22,32);memset(v.vram+96,0x33,32);
    memcpy(v.vram+0xF800,g_ram+0x7880,640);
    for(unsigned y=0;y<224;++y)word(v.vram,0xF000+y*4,(uint16_t)-400);
    for(unsigned x=0;x<320;++x)native[x]=0xFF010203u+x;
    scanline(&v,0,native,320,out,796);scanline(&v,32,native,320,out,796);
    CHECK(out[188]==0xFF0000FFu && !memcmp(out+238,native,sizeof native));
    scanline(&v,24,native,320,out,796);CHECK(out[568]==0xFF00FF00u);
    memcpy(v.vram+0xF800,g_ram+0x7D80,640);v.vsram[0]=(16-112)&1023;
    word(v.vram,0xF000+128*4,0);scanline(&v,128,native,320,out,796);
    CHECK(out[588]==0xFF0000FFu && !memcmp(out+238,native,sizeof native));
    /* The pre-cull publications, paired upload and lower camera must also
     * survive a local rewind snapshot while the race is paused. */
    size_t bytes=presentation_state_save(NULL,0);uint8_t *blob=(uint8_t*)malloc(bytes);CHECK(blob);
    CHECK(presentation_state_save(blob,bytes)==bytes);
    memset(&s_display_frame,0,sizeof s_display_frame);s_display=NULL;
    CHECK(presentation_state_load(blob,bytes,1));
    size_t page_offset=sizeof(unsigned)+sizeof(int)+sizeof(double)+offsetof(SceneFrame,competition_page)-offsetof(SceneFrame,count);
    unsigned bad_page=2;memcpy(blob+page_offset,&bad_page,sizeof bad_page);
    CHECK(!presentation_state_load(blob,bytes,0));free(blob);
    scanline(&v,128,native,320,out,796);CHECK(out[588]==0xFF0000FFu);
    CHECK(!memcmp(g_ram,before,sizeof before));
    CHECK(configure("off"));
}
static void test_competition_margin_sprites(void)
{
    static GVDP v;GVDPRasterRow raster={0};uint32_t native[320]={0},out[796];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("fit"));
    g_ram[0xF600]=0x40;
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=9;v.reg[16]=0x11;v.cram[4]=0xEEE;
    memset(v.vram+4*32,0x44,32);
    word(v.vram,0xC000+50*2,0x8004);
    write32(0xB172,0x1234);write32(0xB17E,0x1000);g_ram[0xB176]=64;
    word(g_ram,0xB182,128+316);word(g_ram,0xB186,128);g_ram[0xB194]=1;
    word(g_ram,0xB188,1);word(g_ram,0xB18A,128+330);word(g_ram,0xB18C,128);g_ram[0xB18F]=1;
    word(g_ram,0xAC00,2);word(g_ram,0xAC02,0xB172);
    word(g_rom,0x1002,4);word(g_rom,0x1004,1);word(g_rom,0x1006,0);
    word(g_rom,0x1008,0x8004);word(g_rom,0x100A,0);
    capture_objects();CHECK(s_build.count==2 && s_build.sprites[0].hud==3);
    publish_sprites();memcpy(v.vram+0xF800,g_ram+0xF800,640);
    raster.width=raster.count=320;raster.display=1;
    scanline_lazy(&v,0,320,out,796,test_native_row,native,&raster);
    for(unsigned x=330;x<338;x++)CHECK(out[238+x]==0xFFFFFFFFu);
    for(unsigned x=400;x<408;x++)CHECK(out[238+x]==0xFFFFFFFFu);
}
static void test_results_margin_sprites(void)
{
    static GVDP v;SceneFrame scene={0};uint32_t out[796],pal[64]={0};
    const SceneFrame *previous=s_display;
    unsigned saved_mode=s_world_frame[0xF600];
    memset(&v,0,sizeof v);memset(v.vram+32,0x11,32);pal[1]=0xFFFF0000;
    scene.scene=0;scene.count=3;
    scene.sprites[0]=(SceneSprite){-200,0,0x8001,0,2};
    scene.sprites[1]=(SceneSprite){520,0,0x8001,0,2};
    scene.sprites[2]=(SceneSprite){100,0,0x8001,0,2};
    s_display=&scene;
    for(unsigned phase=0;phase<3;phase++) {
        /* A live mode change must not alter a restored/published result.
         * Both signed off-native anchors retain eight-pixel glyphs. */
        s_world_frame[0xF600]=(uint8_t)(phase==1?4:0x48);
        memset(out,0,sizeof out);memset(s_priority,0,sizeof out/sizeof *out);
        draw_scene_sprites(&v,0,out,796,238,pal);
        for(int x=0;x<796;x++) {
            int glyph=(x>=38&&x<46)||(x>=758&&x<766);
            CHECK(out[x]==(phase!=1&&glyph?pal[1]:0));
        }
    }
    memset(out,0,sizeof out);memset(s_priority,0,320);
    draw_scene_sprites(&v,0,out,320,0,pal);
    for(int x=0;x<320;x++)CHECK(!out[x]); /* native composition stays owned */
    /* Exercise the complete composition caller, not only its sprite helper.
     * The native row owns the center while queued signed pieces can already
     * be visible on either side of it. */
    CHECK(configure("off"));CHECK(configure("fit"));
    memset(g_ram,0,sizeof g_ram);g_ram[0xF600]=0x48;
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.cram[1]=0xE;
    s_build=scene;s_visible_count=0;publish_sprites();
    memcpy(v.vram+0xF800,g_ram+0xF800,640);
    uint32_t native[320]={0};
    scanline(&v,0,native,320,out,796);
    for(int x=0;x<796;x++) {
        int glyph=(x>=38&&x<46)||(x>=758&&x<766);
        CHECK(out[x]==(glyph?pal[1]:x>=238&&x<558?0:0xFF000000u));
    }
    s_display=previous;s_world_frame[0xF600]=(uint8_t)saved_mode;
}
static void test_menu_layers(void)
{
    static GVDP v;static uint8_t before[65536];
    GVDPRasterRow raster={0},saved;uint32_t out[1792],native[320]={0};
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("fit"));
    g_ram[0xF600]=4;word(g_ram,0xFFBE,12);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[11]=3;v.reg[12]=1;v.reg[16]=S3_TITLE_PLANE_SIZE;
    v.cram[1]=0xE;v.cram[2]=0xE0;v.cram[3]=0xE00;v.cram[4]=0xEEE;
    memset(&s_build,0,sizeof s_build);s_build.title=1;publish_sprites();
    raster.width=raster.count=320;raster.display=1;
    for(unsigned x=0;x<320;x++)raster.plane_b[x]=(uint8_t)(64+(x<160?1:2));
    for(unsigned x=80;x<88;x++)raster.plane_a[x]=0xC3;
    /* Red foreground over red native scenery is still opaque when the
     * widened scenery under it becomes green. Final-color equality is not
     * an opacity mask. All foreground/sprite spans retain eight pixels. */
    for(unsigned x=280;x<288;x++)raster.plane_a[x]=0xC1;
    for(unsigned x=200;x<208;x++) {
        raster.sprite[x]=4;raster.opaque[x]=raster.high[x]=1;
    }
    saved=raster;memcpy(before,g_ram,sizeof before);
    const int widths[]={320,398,523,796,1792};
    for(unsigned i=0;i<sizeof widths/sizeof widths[0];i++) {
        int canvas=widths[i],origin=(canvas-320)/2;
        for(unsigned phase=0;phase<3;phase++) {
            /* A new mode is selected before the outgoing title fades. The
             * installed planes/SAT retain composition, including all edges. */
            g_ram[0xF600]=(uint8_t)(phase?0x4C:4);
            v.cram[1]=(uint16_t)(phase==2?6:14);
            native_row_calls=0;
            scanline_lazy(&v,0,320,out,canvas,test_native_row,native,&raster);
            CHECK(!native_row_calls && s_frame_menu==MENU_TITLE);
            for(int x=0;x<canvas;x++) {
                int nx=x-origin,sx=(int)((int64_t)x*320/canvas);
                unsigned p=nx>=80&&nx<88?3:nx>=280&&nx<288?1:
                    nx>=200&&nx<208?4:sx<160?1:2;
                CHECK(out[x]==genesis_dac_cram_to_argb(v.cram[p],GENESIS_DAC_NORMAL));
            }
        }
        /* Early title B is the other page of Sonic's animation. Keep both
         * actor planes centered so neither page repeats into the margins. */
        g_ram[0xF600]=4;word(g_ram,0xFFBE,1);v.cram[1]=14;
        scanline_lazy(&v,0,320,out,canvas,test_native_row,native,&raster);
        CHECK(s_frame_menu==MENU_TITLE_ANIMATION);
        for(int x=0;x<canvas;x++) {
            int nx=x-origin;
            unsigned p=nx<0||nx>=320?0:nx>=80&&nx<88?3:nx>=280&&nx<288?1:
                nx>=200&&nx<208?4:nx<160?1:2;
            CHECK(out[x]==genesis_dac_cram_to_argb(v.cram[p],GENESIS_DAC_NORMAL));
        }
        word(g_ram,0xFFBE,12);
        /* Every native page-flip pairing is still finite actor art, even
         * when the next frame counter has already advanced to twelve. */
        for(unsigned table=0;table<2;table++) {
            v.reg[2]=(uint8_t)(table?0x38:0x30);v.reg[4]=(uint8_t)(table?7:6);
            scanline_lazy(&v,0,320,out,canvas,test_native_row,native,&raster);
            CHECK(s_frame_menu==MENU_TITLE_ANIMATION && menu_raster_enabled(&v));
            if(canvas>320)CHECK(out[0]==0xFF000000u && out[canvas-1]==0xFF000000u);
        }
        v.reg[2]=0x30;v.reg[4]=7;
        /* Competition's native shadow/highlight is composed for the whole
         * canvas. High-priority UI and actors retain normal brightness. */
        g_ram[0xF600]=0x40;v.reg[11]=0;v.reg[12]=9;v.reg[16]=0x11;raster.shadow_mode=1;
        scanline_lazy(&v,0,320,out,canvas,test_native_row,native,&raster);
        CHECK(s_frame_menu==MENU_COMPETITION);
        for(int x=0;x<canvas;x++) {
            int nx=x-origin,sx=(int)((int64_t)x*320/canvas);
            int ui=(nx>=80&&nx<88)||(nx>=280&&nx<288)||(nx>=200&&nx<208);
            unsigned p=nx>=80&&nx<88?3:nx>=280&&nx<288?1:nx>=200&&nx<208?4:sx<160?1:2;
            CHECK(out[x]==genesis_dac_cram_to_argb(v.cram[p],(ui || nx<0 || nx>=512)?GENESIS_DAC_NORMAL:GENESIS_DAC_SHADOW));
        }
        for(unsigned x=0;x<320;x++)raster.plane_a[x]|=128;
        for(unsigned col=0;col<64;col++)word(v.vram,0xC000+col*2,0x8000);
        scanline_lazy(&v,0,320,out,canvas,test_native_row,native,&raster);
        for(int x=0;x<canvas;x++) {
            int nx=x-origin,sx=(int)((int64_t)x*320/canvas);
            unsigned p=nx>=80&&nx<88?3:nx>=280&&nx<288?1:nx>=200&&nx<208?4:sx<160?1:2;
            CHECK(out[x]==genesis_dac_cram_to_argb(v.cram[p],GENESIS_DAC_NORMAL));
        }
        memset(v.vram+0xC000,0,128);
        memcpy(raster.plane_a,saved.plane_a,sizeof raster.plane_a);
        v.reg[11]=3;v.reg[12]=1;v.reg[16]=S3_TITLE_PLANE_SIZE;raster.shadow_mode=0;
    }
    g_ram[0xF600]=4;
    CHECK(!memcmp(before,g_ram,sizeof before) && !memcmp(&saved,&raster,sizeof raster));
    raster.sprite[200]=GVDP_HOST_PALETTE_BASE+1;raster.host_palette[1]=0xFF123456u;
    scanline_lazy(&v,0,320,out,796,test_native_row,native,&raster);
    CHECK(out[238+200]==0xFF123456u); /* private menu art/color stays native size */
    /* A loading level may share title register geometry and publish an
     * empty scene. Only an actual title publication can retain title mode. */
    memset(&s_build,0,sizeof s_build);publish_sprites();g_ram[0xF600]=0x8C;
    scanline_lazy(&v,0,320,out,796,test_native_row,native,&raster);
    CHECK(s_frame_menu==MENU_NONE);
    CHECK(configure("off"));
}
static int extended_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    if(ram[0xFE10]!=0x34)return 0;
    CHECK(x==4096 && y==128 && background==1);
    *cell=0xC03;
    return 1;
}
static unsigned snapshot_calls;
static int snapshot_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)x;(void)y;
    /* These addresses are outside the old, truncated terrain-only copy.
     * Check a distinct byte near its far end as well as the stage identity. */
    CHECK(ram[0xFE10]==0x34 && ram[0xFFF0]==0xA5);
    ++snapshot_calls;*cell=background?1:0;return 1;
}
static void test_world_snapshot(void)
{
    static GVDP v;uint32_t native[320]={0},out[398];
    CHECK(configure("off"));CHECK(configure("fit"));width(398,224,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    write32(0xB000,0x123456);g_ram[0xF600]=12;g_ram[0xF711]=1;
    g_ram[0xFE10]=0x34;g_ram[0xFFF0]=0xA5;
    word(g_ram,0x8000,16);word(g_ram,0x8002,4);
    word(g_ram,0x8008,0x8100);word(g_ram,0x800A,0x8140);
    for(unsigned i=0;i<4;i++)word(g_ram,0x9008+i*2,1);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.cram[1]=0xE;
    memset(v.vram+32,0x11,32);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.world_tag=0x3401;publish_sprites();
    CHECK(s_history[s_serial%3].world_tag==0x3401);
    s3_video_set_world_cell(snapshot_cell);snapshot_calls=0;
    scanline(&v,0,native,320,out,398);
    CHECK(snapshot_calls && out[0]==0xFFFF0000);
    /* Incoming zone assignment can precede its world/SAT publication even
     * with the stale HUD-ready byte set. Keep the outgoing immutable world. */
    /* A later scanline uses the same published RAM, even if live RAM moves
     * into another act while that frame is being displayed. */
    g_ram[0xFE10]=0x20;g_ram[0xFFF0]=0;
    scanline(&v,1,native,320,out,398);CHECK(out[0]==0xFFFF0000);
    uint32_t lazy[398];native_row_calls=0;
    scanline_lazy(&v,1,320,lazy,398,test_native_row,native,NULL);
    CHECK(!native_row_calls && !memcmp(out,lazy,sizeof out));
    g_ram[0xF600]=0x8C;g_ram[0xF711]=1;
    scanline(&v,0,native,320,lazy,398);
    CHECK(s_frame_level && s_frame_zone==0x34 && s_world_frame[0xFFF0]==0xA5);
    CHECK(!memcmp(out,lazy,sizeof out));
    /* Title entry resets the live zone before fading the old SAT. Keep the
     * published world and its camera across that transition, using live CRAM. */
    g_ram[0xF600]=4;g_ram[0xFE10]=0;word(g_ram,0xEE80,0x1234);
    /* The producer can tag the same still-installed SAT as title before
     * its outgoing palette fade. Its previous level publication survives. */
    memset(&s_build,0,sizeof s_build);s_build.title=1;publish_sprites();
    uint8_t published[65536];memcpy(published,s_world_frame,sizeof published);
    scanline(&v,0,native,320,lazy,398);
    CHECK(s_frame_level && s_frame_zone==0x34 && !memcmp(published,s_world_frame,sizeof published));
    CHECK(!memcmp(out,lazy,sizeof out));
    /* A giant ring selects SpecialStage while the outgoing world still
     * fades to white. Retire the wide world only once native SHI is installed. */
    g_ram[0xF600]=0x34;native_row_calls=0;
    scanline_lazy(&v,0,320,lazy,398,test_native_row,native,NULL);
    CHECK(s_frame_level && !s_frame_special && !native_row_calls && !memcmp(out,lazy,sizeof out));
    for(unsigned i=0;i<64;i++)v.cram[i]=0xEEE;
    scanline_lazy(&v,0,320,lazy,398,test_native_row,native,NULL);
    for(unsigned i=0;i<398;i++)CHECK(lazy[i]==0xFFFFFFFFu);
    v.reg[12]=9;native_row_calls=0;
    scanline_lazy(&v,0,320,lazy,398,test_native_row,native,NULL);
    CHECK(s_frame_special && native_row_calls==1);
    memset(v.cram,0,sizeof v.cram);v.cram[1]=14;g_ram[0xF600]=4;
    /* An unsupported mode must fetch the original row exactly once and
     * produce the same centered image as the eager entry point. */
    v.reg[12]=7;scanline(&v,0,native,320,out,398);native_row_calls=0;
    scanline_lazy(&v,0,320,lazy,398,test_native_row,native,NULL);
    CHECK(native_row_calls==1 && !memcmp(out,lazy,sizeof out));
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
}
static unsigned hud_fixture(void) { return 0x3000; }
static int hud_object_fixture(unsigned object) { return object==0xB0DE; }
static void test_hud_object_anchor(void)
{
    static GVDP v;uint32_t out[398],pal[64]={0};
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("fit"));
    write32(0xB0DE,0x1234);write32(0xB0DE + 0xC,0x6000);
    word(g_ram,0xB0DE + 0x10,128+68);word(g_ram,0xB0DE + 0x14,128+210);
    word(g_ram,0xAC00,2);word(g_ram,0xAC02,0xB0DE);
    word(g_rom,0x6000,2);word(g_rom,0x6002,1);word(g_rom,0x6004,0);
    word(g_rom,0x6006,0);word(g_rom,0x6008,0);
    s3_video_set_hud_object(hud_object_fixture);capture_objects();
    CHECK(s_build.count==1 && s_build.sprites[0].hud==1);
    const SceneFrame *old=s_display;s_display=&s_build;s_build.scene=1;
    memset(v.vram,0x11,32);pal[1]=0xFFFFFFFFu;
    memset(out,0,sizeof out);memset(s_priority,0,sizeof out/sizeof *out);
    draw_scene_sprites(&v,210,out,398,39,pal);
    CHECK(out[68]==pal[1] && !out[68+39]);
    s_display=old;s3_video_set_hud_object(NULL);capture_objects();
    CHECK(s_build.count==1 && s_build.sprites[0].hud==2);
    CHECK(configure("off"));
}
static int deformed_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)ram;(void)x;(void)y;*cell=background?0:1;return 1;
}
static void test_screen_actor_priority(void)
{
    static GVDP v;SceneFrame scene={0};uint32_t out[398],pal[64]={0};
    const SceneFrame *previous=s_display;
    memset(&v,0,sizeof v);memset(v.vram+32,0x11,32);pal[1]=0xFFFF0000u;
    scene.scene=1;scene.count=1;scene.sprites[0]=(SceneSprite){20,0,1,0,2};s_display=&scene;
    for(unsigned phase=0;phase<3;phase++) {
        for(unsigned x=0;x<398;x++){out[x]=0xFF00FF00u;s_priority[x]=(uint8_t)(phase!=0 && x!=61);}
        scene.sprites[0].attr=(uint16_t)(phase==2?0x8001:1);
        draw_scene_sprites(&v,0,out,398,39,pal);
        for(unsigned x=0;x<398;x++) {
            int visible=x>=59 && x<67 && (phase!=1 || x==61);
            CHECK(out[x]==(visible?0xFFFF0000u:0xFF00FF00u));
        }
    }
    s_display=previous;
}
static void test_deformation_keeps_actors_still(void)
{
    static GVDP v;uint32_t native[320]={0},out[398],plane[2];
    CHECK(configure("off"));CHECK(configure("fit"));width(398,224,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    write32(0xB000,0x123456);g_ram[0xF600]=12;g_ram[0xFE10]=1;
    word(g_ram,0x8000,16);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE80,64);word(g_ram,0xEE84,100);
    for(unsigned i=0;i<4;i++)word(g_ram,0x9008+i*2,2);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xEEE;v.cram[2]=0xE;v.cram[3]=0xE0;
    memset(v.vram+32,0x11,32);
    for(unsigned y=0;y<8;y++)for(unsigned x=0;x<4;x++)v.vram[64+y*4+x]=x<2?0x22:0x33;
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.count=1;
    s_build.camera_x=64;s_build.camera_y=100;
    s_build.sprites[0]=(SceneSprite){40,20,0x8001,0,0};s_visible_count=0;
    publish_sprites();s3_video_set_world_cell(deformed_cell);
    for(unsigned phase=0;phase<2;phase++) {
        word(v.vram,0xF000,(unsigned)(-64+(int)phase*4));v.vsram[0]=100+phase*3;
        scanline(&v,0,native,320,out,398);
        for(int y=19;y<=28;y++) {
            scanline(&v,y,native,320,out,398);
            for(int x=78;x<=87;x++)
                CHECK((out[x]==0xFFFFFFFFu)==(y>=20 && y<28 && x>=79 && x<87));
        }
        plane[phase]=out[0];
    }
    CHECK(plane[0]!=plane[1]); /* plane deformation is still visible */
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
}
static void test_s1_undeformed_installed_camera(void)
{
    static GVDP v;uint32_t native[320]={0},out[398];
    const unsigned cases[][2]={{0x20,0},{0x24,0},{0,4},{0,8}};
    for(unsigned z=0;z<sizeof cases/sizeof *cases;++z) {
        CHECK(configure("off"));CHECK(configure("fit"));width(398,224,320,224);
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        write32(0xB000,0x123456);g_ram[0xF600]=12;g_ram[0xFE10]=(uint8_t)cases[z][0];
        word(g_ram,0xEEC2,cases[z][1]);
        word(g_ram,0x8000,16);word(g_ram,0x8008,0x8100);
        for(unsigned i=0;i<4;i++)word(g_ram,0x9008+i*2,2);
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
        v.cram[1]=0xEEE;v.cram[2]=0xE;
        memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);
        memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.count=1;
        s_build.camera_x=64;s_build.camera_y=100;
        s_build.sprites[0]=(SceneSprite){40,20,0x8001,0,0};s_visible_count=0;
        publish_sprites();s3_video_set_world_cell(deformed_cell);
        for(int phase=0;phase<3;phase++) {
            /* The game is preparing a newer copy; only the installed scroll
             * has reached this displayed frame's foreground and SAT. */
            word(g_ram,0xEE80,(unsigned)(66+phase));
            word(g_ram,0xEE84,(unsigned)(97+phase));
            word(v.vram,0xF000,(unsigned)(-64-phase));
            v.vsram[0]=(uint16_t)(100+phase);
            scanline(&v,0,native,320,out,398);
            CHECK(s_camera==64+phase && s_camera_y==100+phase);
            for(int y=16;y<=28;y++) {
                scanline(&v,y,native,320,out,398);
                for(int x=74;x<=89;x++) {
                    int actor=x>=79-phase && x<87-phase && y>=20-phase && y<28-phase;
                    CHECK((out[x]==0xFFFFFFFFu)==actor);
                }
            }
        }
        s3_video_set_world_cell(NULL);CHECK(configure("off"));
    }
}
static void test_imported_pylon_wrap(void)
{
    static GVDP v;uint32_t native[320]={0},out[796],locked[796];
    const int cameras[]={0,64,128,176,768,800,978,1000,1100,1216};
    CHECK(configure("off"));CHECK(configure("32:9"));width(3200,900,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    write32(0xB000,0x123456);g_ram[0xF600]=12;g_ram[0xFE10]=0x23;
    word(g_ram,0x8000,12);word(g_ram,0x8008,0x8100);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xE00;memset(v.vram+32,0x11,32);
    write32(0xB172,0x7E0170);write32(0xB17E,0x100000);
    word(g_ram,0xB17C,0x8000);word(g_ram,0xB186,136);
    word(g_rom,0x100000,2);word(g_rom,0x100002,1);
    word(g_rom,0x100004,0);word(g_rom,0x100006,1);word(g_rom,0x100008,0);
    word(g_ram,0xAC00,2);word(g_ram,0xAC02,0xB172);
    uint8_t before[65536];
    for(unsigned n=0;n<sizeof cameras/sizeof *cameras;++n) {
        int camera=cameras[n];word(g_ram,0xEE80,camera);word(g_ram,0xEE78,camera);
        word(g_ram,0xB182,-2*camera);word(v.vram,0xF000,-camera);
        memcpy(before,g_ram,sizeof before);capture_objects();publish_sprites();s3_video_vblank();
        CHECK(!memcmp(before,g_ram,sizeof before));
        memcpy(v.vram+0xF800,g_ram+0xF800,640);
        scanline(&v,0,native,320,out,796);scanline(&v,8,native,320,out,796);
        const int phases[]={146,146,146,146,110,46,202,202,202,202};
        int phase=phases[n];
        for(int x=0;x<796;++x)if((out[x]==0xFF0000FFu)!=(((x-phase+512)%512)<8)) {fprintf(stderr,"pylon camera%d x%d phase%d color%x count%u first%d hud%d\n",camera,x,phase,out[x],s_build.count,s_build.sprites[0].x,s_build.sprites[0].hud);CHECK(0);}
        if(n==0 || n==6)memcpy(locked,out,sizeof locked);
        if((n>0 && n<4)||n>6)CHECK(!memcmp(locked,out,sizeof locked));
    }
    /* Real renderer publications must take the short wrapped path and
     * keep both clamped foreground views stationary at fractional phases. */
    const int pairs[][3]={{248,264,110},{0,176,146},{978,1216,202}};
    static uint32_t image[796*224];
    for(unsigned n=0;n<3;++n) {
        interpolation_configure(1);
        for(unsigned tick=0;tick<2;++tick) {
            int camera=pairs[n][tick];word(g_ram,0xFE04,tick+1);
            word(g_ram,0xEE80,camera);word(g_ram,0xEE78,camera);
            word(g_ram,0xB182,-2*camera);word(v.vram,0xF000,-camera);
            capture_objects();publish_sprites();s3_video_vblank();
            memcpy(v.vram+0xF800,g_ram+0xF800,640);
            for(int y=0;y<224;++y) {
                scanline(&v,y,native,320,out,796);
                interpolation_capture(&v,y,out,796,320,NULL);
            }
        }
        CHECK(interpolate(.5,image,796,224));
        for(int x=0;x<796;++x)
            CHECK((image[8*796+x]==0xFF0000FFu)==(((x-pairs[n][2]+512)%512)<8));
        interpolation_configure(0);
    }
    CHECK(configure("off"));
}
static void test_doomsday_scrolling_viewport(void)
{
#ifndef SONIC3_STANDALONE
    static GVDP v;uint32_t native[320]={0},out[796];
    const int cameras[]={0,0x9B5,0x4000};
    for(int ratio=0;ratio<2;++ratio)for(unsigned k=0;k<3;++k) {
        CHECK(configure("off"));CHECK(configure(ratio?"32:9":"16:9"));
        int canvas=width(3200,900,320,224),camera=cameras[k],origin=(canvas-320)/2;
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        g_ram[0xF600]=12;g_ram[0xF711]=1;word(g_ram,0xFE10,0x0C00);
        /* The flying scene scrolls beyond its small scenery layout. */
        word(g_ram,0x8000,20);word(g_ram,0x8008,0x8088);
        word(g_ram,0xEE78,camera);word(g_ram,0xEE80,camera);
        word(g_ram,0xEE7C,160);word(g_ram,0xEE84,160);word(g_ram,0xEEAA,0xFFF);
        write32(0xB000,0x10A94);g_ram[0xB004]=132;g_ram[0xB006]=g_ram[0xB007]=24;
        word(g_ram,0xB010,camera+138);word(g_ram,0xB014,260);
        word(g_ram,0xB00A,0x8001);write32(0xB00C,0x100000);
        word(g_rom,0x100000,2);word(g_rom,0x100002,1);
        word(g_rom,0x100004,0);word(g_rom,0x100006,0);word(g_rom,0x100008,0);
        word(g_ram,0xAD00,2);word(g_ram,0xAD02,0xB000);
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.cram[1]=0xE;
        memset(v.vram+32,0x11,32);word(v.vram,0xF000,-camera);
        uint8_t before[65536];memcpy(before,g_ram,sizeof before);
        capture_objects();publish_sprites();s3_video_vblank();
        memcpy(v.vram+0xF800,g_ram+0xF800,640);
        scanline(&v,0,native,320,out,canvas);scanline(&v,100,native,320,out,canvas);
        for(int x=0;x<8;++x)CHECK(out[origin+138+x]==0xFFFF0000u);
        CHECK(s_left==camera-origin && s3_video_presentation_camera_x(camera)==camera);
        CHECK(!memcmp(before,g_ram,sizeof before));
        /* Finite ordinary levels retain their existing edge clamp. */
        g_ram[0xFE10]=7;
        if(camera>2560)CHECK(view_left(camera,canvas)==2560-canvas);
    }
    CHECK(configure("off"));
#endif
}
/* The boss chase scrolls DEZ3 past the end of its $14-chunk layout while the
 * 512px runway keeps repeating. The view, floor and actors stay on camera. */
static void test_death_egg_boss_runway(void)
{
#ifndef SONIC3_STANDALONE
    static GVDP v;static uint8_t before[65536];uint32_t native[320]={0},out[796];
    const int cameras[]={0x80,0x5F5,0x7F1,0x8A5,0x9B3,0x1092};
    for(int ratio=0;ratio<2;++ratio)for(unsigned k=0;k<sizeof cameras/sizeof *cameras;++k) {
        CHECK(configure("off"));CHECK(configure(ratio?"32:9":"16:9"));
        int canvas=width(3200,900,320,224),camera=cameras[k],origin=(canvas-320)/2;
        int left=camera<origin?0:camera-origin;
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        write32(0xB000,0x1234);g_ram[0xF600]=12;g_ram[0xF711]=1;word(g_ram,0xFE10,0x1700);
        word(g_ram,0x8000,20);word(g_ram,0x8002,8);word(g_ram,0x8008,0x8088);
        word(g_ram,0xEE78,camera);word(g_ram,0xEE80,camera);
        word(g_ram,0xEE7C,0x20);word(g_ram,0xEE84,0x20);
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.vsram[1]=0x20;
        word(v.vram,0xF002,(uint16_t)-camera);
        memset(v.vram+32,0x11,32);v.cram[1]=0xE;
        /* Physical B holds the runway; A holds the empty boss canvas. */
        for(unsigned cell=0;cell<64*32;++cell)word(v.vram,0xE000+cell*2,1);
        memset(&s_build,0,sizeof s_build);s_build.scene=1;
        s_build.camera_x=camera;s_build.camera_y=0x20;publish_sprites();
        memcpy(v.vram+0xF800,g_ram+0xF800,640);memcpy(before,g_ram,sizeof before);
        scanline(&v,0,native,320,out,canvas);scanline(&v,200,native,320,out,canvas);
        CHECK(view_left(camera,canvas)==left && s_left==left);
        for(int x=0;x<canvas;++x)CHECK(out[x]==0xFFFF0000u);
        CHECK(!memcmp(before,g_ram,sizeof before));
        if(camera<0x300)continue;
        /* Fallen blocks are opaque art $100px below the layout's floor. The
         * first collapse covers $2C0-$51F, the second starts at $5C0 here.
         * Columns the 512px runway reused for floor ahead stay fallen. */
        int front=(camera&~15)+0x60,newest=(camera&~15)+336;
#define FALLEN(x) (((x)>=0x2C0 && (x)<0x520) || ((x)>=0x5C0 && (x)<front))
        memset(v.vram+64,0x22,32);v.cram[2]=0xE0;
        word(g_ram,0x800E,0x80C0);word(g_ram,0x8016,0x80E0);
        memset(g_ram+0x80C0,1,32);memset(g_ram+0x80E0,2,32);
        for(unsigned block=0;block<64;++block){word(g_ram,0x80+block*2,1);word(g_ram,0x100+block*2,2);}
        for(unsigned tile=0;tile<4;++tile){word(g_ram,0x9008+tile*2,1);word(g_ram,0x9010+tile*2,2);}
        for(unsigned cell=0;cell<64*32;++cell) {
            int wx=newest-1-((newest-1-(int)(cell%64)*8)&511);
            word(v.vram,0xE000+cell*2,FALLEN(wx)?2:1);
        }
        word(g_ram,0xEEC2,8);word(g_ram,0xEEE8,front);memcpy(before,g_ram,sizeof before);
        s_build.camera_x=camera;publish_sprites();
        scanline(&v,0,native,320,out,canvas);scanline(&v,200,native,320,out,canvas);
        CHECK(s_left==left);
        for(int x=0;x<canvas;++x)CHECK(out[x]==(FALLEN(left+x)?0xFF00FF00u:0xFFFF0000u));
#undef FALLEN
        CHECK(!memcmp(before,g_ram,sizeof before));
    }
    CHECK(configure("off"));
#endif
}
static void test_uploaded_scene_camera(void)
{
    static GVDP v;uint32_t native[320]={0},out[398];
    const unsigned zones[]={0,4};
    for(unsigned z=0;z<sizeof zones/sizeof *zones;++z) {
        CHECK(configure("off"));CHECK(configure("fit"));width(398,224,320,224);
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        g_ram[0xF600]=12;g_ram[0xFE10]=(uint8_t)zones[z];g_ram[0xF62A]=8;
        write32(0xB000,0x123456);word(g_ram,0xEEC2,8);
        word(g_ram,0x8000,16);word(g_ram,0x8008,0x8100);
        for(unsigned i=0;i<4;++i)word(g_ram,0x9008+i*2,2);
        word(g_ram,0xEE80,64);word(g_ram,0xEE84,100);
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.vsram[0]=100;
        word(v.vram,0xF000,(uint16_t)-64);
        v.cram[1]=0xEEE;v.cram[2]=14;
        memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);
        memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.count=1;
        s_build.camera_x=64;s_build.camera_y=100;
        s_build.sprites[0]=(SceneSprite){40,20,0x8001,0,0};s_visible_count=0;
        publish_sprites();unsigned uploaded=s_serial;s3_video_vblank();
        memcpy(v.vram+0xF800,g_ram+0xF800,640);
        /* Camera-follow leaves the native SAT byte-identical. The next main
         * loop may already publish a new world pose before its VBlank DMA. */
        s_build.camera_x=65;s_build.camera_y=99;publish_sprites();
        word(g_ram,0xEE80,65);word(g_ram,0xEE84,99);
        s3_video_set_world_cell(deformed_cell);
        static uint8_t before[65536];memcpy(before,g_ram,sizeof before);GVDP untouched=v;
        interpolation_configure(1);
        for(int y=0;y<224;++y) {
            scanline(&v,y,native,320,out,398);
            interpolation_capture(&v,y,out,398,320,NULL);
        }
        CHECK(s_display && s_display->serial==uploaded);
        CHECK(s_camera==64 && s_camera_y==100);
        CHECK(ix_current()->scene.serial==uploaded);
        CHECK(ix_current()->context.fg_x==64 && ix_current()->context.fg_y==100);
        scanline(&v,20,native,320,out,398);
        for(int x=78;x<=87;++x)CHECK((out[x]==0xFFFFFFFFu)==(x>=79 && x<87));
        CHECK(!memcmp(before,g_ram,sizeof before) && !memcmp(&untouched,&v,sizeof v));
        /* The newer pose becomes eligible only with the next native upload. */
        s3_video_vblank();select_scene(&v,0);CHECK(s_display->serial==s_serial);
        interpolation_configure(0);s3_video_set_world_cell(NULL);CHECK(configure("off"));
    }
}
static int cd_edge_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)ram;(void)y;
    *cell=background?(uint16_t)(1+((x>>4)&1)):0;
    return 1;
}
static int intro_canvas_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)ram;(void)y;*cell=background?(x<512?1:2):0;return 1;
}
static unsigned art_row_queries;
static int art_row_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)ram;++art_row_queries;
    *cell=(uint16_t)(1+(((unsigned)x>>4)&31u));
    *cell|=(uint16_t)((((unsigned)y>>3)+(unsigned)background)&3u)<<10;
    return 1;
}
static void test_private_art_tile_rows(void)
{
    static GVDP art[2];static uint8_t blocks[2][0x1800],before[65536];
    memset(g_ram,0,sizeof g_ram);memset(art,0,sizeof art);memset(blocks,0,sizeof blocks);
    for(unsigned bank=0;bank<2;++bank) {
        for(unsigned tile=1;tile<160;++tile)for(unsigned byte=0;byte<32;++byte)
            art[bank].vram[tile*32+byte]=(uint8_t)(((tile+byte+bank)%15+1)*17);
        for(unsigned block=1;block<=32;++block)for(unsigned part=0;part<4;++part)
            word(blocks[bank],block*8+part*2,(block*4+part)|((block&3u)<<13)|((part&3u)<<11));
    }
    word(g_ram,0x8000,8);word(g_ram,0x8002,8);
    for(unsigned row=0;row<128;row+=4)for(unsigned bg=0;bg<2;++bg) {
        unsigned base=0x8100+bg*0x500+row*8;
        word(g_ram,0x8008+row+bg*2,base);
        for(unsigned x=0;x<8;++x)g_ram[base+x]=(uint8_t)(1+(row/4+x)%32);
    }
    for(unsigned chunk=1;chunk<=32;++chunk)for(unsigned cell=0;cell<64;++cell)
        word(g_ram,chunk*128+cell*2,1+(chunk+cell)%32);
    const int ys[]={0,7,8,2047,2048,-8};
    const int starts[]={-9,320,0,511,-1};
    for(unsigned provider=0;provider<2;++provider)for(unsigned bank=0;bank<2;++bank)
        for(unsigned mask=0;mask<2;++mask)for(unsigned bg=0;bg<2;++bg)
            for(unsigned yy=0;yy<sizeof ys/sizeof ys[0];++yy) {
                word(g_ram,0xEEAE,mask?0x3C:0x7C);memcpy(before,g_ram,sizeof before);
                s3_video_set_world_cell(provider?art_row_cell:NULL);
                WorldArtRow row;world_art_row_init(&row,g_ram,blocks[bank],art[bank].vram,ys[yy],bg);
                for(unsigned run=0;run<sizeof starts/sizeof starts[0];++run)
                    for(int x=starts[run];x<starts[run]+41;++x) {
                        uint16_t expected=world_attr_blocks(g_ram,blocks[bank],x,ys[yy],bg),actual=0;
                        unsigned pixel=world_art_row_pixel(&row,x,&actual);
                        CHECK(actual==expected && pixel==pattern_pixel(&art[bank],expected,x,ys[yy]));
                    }
                CHECK(!memcmp(before,g_ram,sizeof before));
            }
    /* The provider still owns the same cells, with one translation per
     * eight contiguous pixels rather than one per private-art pixel. */
    s3_video_set_world_cell(art_row_cell);WorldArtRow row;
    world_art_row_init(&row,g_ram,blocks[0],art[0].vram,0,0);art_row_queries=0;
    for(int x=0;x<256;++x){uint16_t attr;world_art_row_pixel(&row,x,&attr);}
    CHECK(art_row_queries==32);
    art_row_queries=0;
    for(int x=0;x<256;++x)world_attr_blocks(g_ram,blocks[0],x,0,0);
    CHECK(art_row_queries==256);s3_video_set_world_cell(NULL);
}
static void test_aiz_margin_palette_cycle(void)
{
    GVDP v={0};uint32_t live[64],before[64],out[64];
    uint8_t previous=s_world_frame[0xEE33];
    v.cram[17]=0xEEE;
    for(unsigned i=0;i<64;++i)live[i]=0xFF123400u+i;
    s_world_frame[0xEE33]=0;
    aiz_palette(&s_aiz_main,&v,live,before);
    for(unsigned phase=0;phase<2;++phase) {
        s_world_frame[0xEE33]=2;
        for(unsigned i=0;i<64;++i)live[i]=0xFF123400u+i+phase*64;
        aiz_palette(&s_aiz_main,&v,live,out);
        for(unsigned i=0;i<64;++i){
            int cycle=(i>=43 && i<=46) || (i>=60 && i<=62);
            CHECK(out[i]==(cycle?live[i]:before[i]));
        }
    }
    /* The intro bank must not borrow the forest's animation colors. */
    aiz_palette(&s_aiz_intro,&v,live,out);
    CHECK(out[43]!=live[43] && out[60]!=live[60]);
    s_world_frame[0xEE33]=previous;
}
static void test_private_art_render_translation_count(void)
{
    static GVDP v;static AizArt saved[2];uint32_t native[320]={0},out[796];
    int ready=s_aiz_art_ready,attempted=s_aiz_art_attempted;
    memcpy(&saved[0],&s_aiz_intro,sizeof saved[0]);memcpy(&saved[1],&s_aiz_main,sizeof saved[1]);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    g_ram[0xF600]=12;g_ram[0xF711]=1;write32(0xB000,0x1234);
    word(g_ram,0x8000,64);word(g_ram,0x8002,64);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE80,64);word(g_ram,0xEE78,64);word(g_ram,0xEEAE,0x7C);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;word(v.vram,0xF000,(unsigned)-64);
    v.cram[1]=v.cram[17]=0xEEE;
    for(unsigned i=0;i<sizeof s_aiz_intro.blocks;i+=2) {
        word(s_aiz_intro.blocks,i,1);word(s_aiz_main.blocks,i,1);
    }
    memset(s_aiz_intro.video.vram+32,0x11,32);memset(s_aiz_main.video.vram+32,0x22,32);
    s_aiz_art_ready=s_aiz_art_attempted=1;
    memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
    s3_video_set_world_cell(art_row_cell);art_row_queries=0;
    scanline(&v,0,native,320,out,796);
    /* Both private margin planes now translate in eight-pixel runs. This
     * bound also permits native reference probes; the old per-pixel override
     * alone performs more than796 translations for these same margins. */
    CHECK(art_row_queries<796);
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
    memcpy(&s_aiz_intro,&saved[0],sizeof saved[0]);memcpy(&s_aiz_main,&saved[1],sizeof saved[1]);
    s_aiz_art_ready=ready;s_aiz_art_attempted=attempted;
}
static int fbz_entrance_cell(const uint8_t *ram,int x,int y,int background,uint16_t *attr)
{
    (void)ram;(void)y;*attr=background?(x<512?1:2):0;return 1;
}
static void test_fbz_entrance_margin_ownership(void)
{
#ifndef SONIC3_STANDALONE
    static GVDP v;static uint8_t before[65536];uint32_t native[320]={0},out[796];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    g_ram[0xF600]=12;g_ram[0xF711]=1;g_ram[0xFE10]=4;write32(0xB000,0x1234);
    word(g_ram,0x8000,0x88);word(g_ram,0x8002,8);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE78,0);word(g_ram,0xEE80,0);word(g_ram,0xEE7C,0x700);word(g_ram,0xEE84,0x700);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.vsram[0]=0x300;v.cram[1]=0xE;v.cram[2]=0xE0;
    memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);
    for(unsigned cell=0;cell<64*32;++cell)word(v.vram,0xE000+cell*2,2);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
    for(unsigned i=0;i<4;++i){word(g_ram,0x9008+i*2,1);word(g_ram,0x9010+i*2,2);}
    s3_video_set_world_cell(fbz_entrance_cell);memcpy(before,g_ram,sizeof before);
    scanline(&v,0,native,320,out,796);
    CHECK(s_native_x==0);
    for(int x=0;x<320;++x)CHECK(out[x]==0xFF00FF00u);
    for(int x=320;x<0x180;++x)CHECK(out[x]==0xFF00FF00u);
    for(int x=0x180;x<796;++x)CHECK(out[x]==0xFFFF0000u);
    CHECK(!memcmp(before,g_ram,sizeof before));
    /* The reverse side retains the original outdoor canvas while the
     * native viewport owns its completed indoor redraw. */
    word(g_ram,0xEE78,0xD0);word(g_ram,0xEE80,0xD0);word(v.vram,0xF000,(uint16_t)-0xD0);
    for(unsigned cell=0;cell<64*32;++cell)word(v.vram,0xE000+cell*2,1);
    scanline(&v,0,native,320,out,796);
    CHECK(s_native_x==0xD0);
    for(int x=0;x<0xD0;++x)CHECK(out[x]==0xFF00FF00u);
    for(int x=0xD0;x<0xD0+320;++x)CHECK(out[x]==0xFFFF0000u);
    /* FBZ's stage black is nonblack. Private indoor/outdoor colors use
     * character black and the installed stage white, without a tinted floor. */
    uint8_t old_colors[4]={g_rom[0x52DC0],g_rom[0x52DC1],g_rom[0x52DD0],g_rom[0x52DD1]};
    word(g_rom,0x52DC0,0xCE8);word(g_rom,0x52DD0,0xEEC);
    v.cram[0]=0;v.cram[16]=0x462;v.cram[17]=0xEEE;v.cram[50]=0xE00;
    memset(v.vram+32,0x22,32);memset(v.vram+64,0x22,32);
    for(unsigned i=0;i<4;++i){word(g_ram,0x9008+i*2,0x6001);word(g_ram,0x9010+i*2,0x6002);}
    for(unsigned cell=0;cell<64*32;++cell)word(v.vram,0xE000+cell*2,0x6002);
    scanline(&v,0,native,320,out,796);
    CHECK(out[0]==genesis_dac_cram_to_argb(0xEEC,GENESIS_DAC_NORMAL));
    CHECK(out[700]==genesis_dac_cram_to_argb(0xCE8,GENESIS_DAC_NORMAL));
    CHECK(out[300]==genesis_dac_cram_to_argb(0xE00,GENESIS_DAC_NORMAL));
    g_rom[0x52DC0]=old_colors[0];g_rom[0x52DC1]=old_colors[1];
    g_rom[0x52DD0]=old_colors[2];g_rom[0x52DD1]=old_colors[3];
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
#endif
}

static int fbz_template_storage_cell(const uint8_t *ram,int x,int y,int background,uint16_t *block)
{
    (void)ram;(void)y;*block=background?1:x>=0x3000?3:0;return 1;
}
static void test_fbz_physical_stage_edge(void)
{
#ifndef SONIC3_STANDALONE
    static GVDP v;static uint8_t before[65536];uint32_t native[320]={0},out[796];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    g_ram[0xF600]=12;g_ram[0xF711]=1;g_ram[0xFE10]=4;write32(0xB000,0x1234);
    word(g_ram,0x8000,0x88);word(g_ram,0x8002,8);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE78,0x2E60);word(g_ram,0xEE80,0x2E60);
    word(g_ram,0xEE7C,0x540);word(g_ram,0xEE84,0x540);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.vsram[0]=0x140;word(v.vram,0xF000,(uint16_t)-0x2E60);
    v.cram[1]=0xE;v.cram[3]=0xE00;
    memset(v.vram+32,0x11,32);memset(v.vram+96,0x33,32);
    for(unsigned i=0;i<4;++i){word(g_ram,0x9008+i*2,1);word(g_ram,0x9018+i*2,3);}
    for(unsigned cell=0;cell<64*32;++cell)word(v.vram,0xE000+cell*2,1);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
    s3_video_set_world_cell(fbz_template_storage_cell);memcpy(before,g_ram,sizeof before);
    scanline(&v,0,native,320,out,796);
    /* Blue storage-only cells must never enter the viewport. The original
     * camera, guest map and native scene retain their identities. */
    for(int x=0;x<796;++x)CHECK(out[x]==0xFFFF0000u);
    CHECK(s_left+796==0x3000 && stage_width()==0x3000);
    CHECK(!memcmp(before,g_ram,sizeof before));
    g_ram[0xFE11]=1;CHECK(stage_width()==0x4400);
    g_ram[0xFE10]=7;g_ram[0xFE11]=0;CHECK(stage_width()==0x4400);
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
#endif
}

static void test_aiz_intro_canvas_edge(void)
{
    static GVDP v;uint32_t native[320]={0},out[796];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    g_ram[0xF600]=12;write32(0xB000,0x1234);
    word(g_ram,0x8000,97);word(g_ram,0x8002,66);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE84,0x390);word(g_ram,0xEE90,0x390);v.vsram[0]=v.vsram[1]=0x390;
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xE;v.cram[2]=0xE0;
    memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);
    for(unsigned i=0;i<4;i++){word(g_ram,0x9008+i*2,1);word(g_ram,0x9010+i*2,2);}
    /* FBZ uses the installed B canvas, including its mixed redraw rows. */
    for(unsigned i=0;i<64*32;i++)word(v.vram,0xE000+i*2,1+((i%64>>1)&1));
    memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
    s3_video_set_world_cell(intro_canvas_cell);
    const int cameras[]={32,176,336};
    for(unsigned c=0;c<sizeof cameras/sizeof *cameras;c++) {
        int camera=cameras[c];word(g_ram,0xEE80,camera);
        word(v.vram,0xF000,(unsigned)-camera);word(v.vram,0xF002,(unsigned)-(camera/2));
        scanline(&v,0,native,320,out,796);
        for(int x=0;x<796;x++) {
            int source=x-238+camera/2;
            CHECK(out[x]==(source<512?0xFFFF0000u:0xFF00FF00u));
        }
    }
    /* LBZ's independent B camera must retain that screen-centered origin
     * at both foreground boundaries, including its lower water bands. */
    g_ram[0xFE10]=6;g_ram[0xF711]=1;
    word(g_ram,0xEE84,0);word(g_ram,0xEE90,0);v.vsram[0]=v.vsram[1]=0;
    const int edges[]={0,176,336,11884,12028};
    for(unsigned c=0;c<sizeof edges/sizeof *edges;c++) {
        int camera=edges[c];word(g_ram,0xEE80,camera);
        word(v.vram,0xF000,(unsigned)-camera);word(v.vram,0xF002,0);
        scanline(&v,0,native,320,out,796);
        for(int x=0;x<796;x++)CHECK(out[x]==(x>=238 && x<750?0xFFFF0000u:0xFF00FF00u));
    }
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
}
static void test_aiz_intro_live_palette(void)
{
    GVDP v={0};uint32_t out[64];uint16_t saved[48];
    memcpy(saved,s_aiz_intro.colors,sizeof saved);
    s_frame_zone=s_frame_act=s_frame_bg_event=0;s_frame_fg_x=0;
    /* FadeFromBlack clips each channel; proportional scaling is different. */
    for(unsigned i=0;i<64;i++)v.cram[i]=(uint16_t)(i&1?0x200:0);
    v.cram[16]=0;v.cram[17]=0x200;
    for(unsigned i=0;i<48;i++)s_aiz_intro.colors[i]=0xE88;
    aiz_palette(&s_aiz_intro,&v,NULL,out);
    for(unsigned i=0;i<64;i++)CHECK(out[i]==genesis_dac_cram_to_argb(v.cram[i],GENESIS_DAC_NORMAL));
    /* Shared player colours are already live even for the other art bank. */
    uint32_t native[64];
    for(unsigned i=0;i<64;++i)native[i]=genesis_dac_cram_to_argb(v.cram[i],GENESIS_DAC_NORMAL);
    aiz_palette(&s_aiz_main,&v,native,out);
    for(unsigned i=0;i<16;i++)CHECK(out[i]==genesis_dac_cram_to_argb(v.cram[i],GENESIS_DAC_NORMAL));
    memcpy(s_aiz_intro.colors,saved,sizeof saved);
}
static void test_aiz_cached_native_fade(void)
{
    GVDP v={0};uint32_t out[64];uint16_t saved[48],expected[48]={0};
    memcpy(saved,s_aiz_intro.colors,sizeof saved);
    word(s_world_frame,0xEE50,22);s_frame_bg_event=8;s_frame_fg_x=0x1300;
    /* Original Pal_AddColor, applied independently to each cached target.
     * Green $00A0 finishes at tick5, before white starts its green channel. */
    const uint16_t targets[]={0xA0,4,0xE88,0xC02,0xEEE,0};
    for(unsigned i=0;i<48;i++)s_aiz_intro.colors[i]=targets[i%6];
    for(unsigned step=0;step<=21;step++) {
        unsigned blue=step<7?step:7,green=step<=7?0:step<14?step-7:7,red=step<=14?0:step-14;
        v.cram[17]=(uint16_t)(blue*0x200+green*0x20+red*2);
        aiz_palette(&s_aiz_intro,&v,NULL,out);
        for(unsigned i=0;i<48;i++) {
            CHECK(out[i+16]==genesis_dac_cram_to_argb(expected[i],GENESIS_DAC_NORMAL));
            if(expected[i]!=targets[i%6]) {
                if(expected[i]+0x200<=targets[i%6])expected[i]+=0x200;
                else if(expected[i]+0x20<=targets[i%6])expected[i]+=0x20;
                else expected[i]+=2;
            }
        }
    }
    word(s_world_frame,0xEE50,0);
    /* Original Pal_DecColor removes red, then green, then blue from EACH
     * color independently. Scaling against white leaves bright margins. */
    for(unsigned i=0;i<48;i++)expected[i]=targets[i%6];
    v.cram[16]=0;v.cram[17]=0xEEE;
    for(unsigned step=0;step<=21;step++){
        aiz_palette(&s_aiz_intro,&v,NULL,out);
        for(unsigned i=0;i<48;i++){
            CHECK(out[i+16]==genesis_dac_cram_to_argb(expected[i],GENESIS_DAC_NORMAL));
            if(expected[i]&0xE)expected[i]-=2;
            else if(expected[i]&0xE0)expected[i]-=0x20;
            else if(expected[i]&0xE00)expected[i]-=0x200;
        }
        if(v.cram[17]&0xE)v.cram[17]-=2;
        else if(v.cram[17]&0xE0)v.cram[17]-=0x20;
        else if(v.cram[17]&0xE00)v.cram[17]-=0x200;
    }
    memcpy(s_aiz_intro.colors,saved,sizeof saved);
}
static int tree_palette_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{ (void)ram;(void)x;(void)y;*cell=background?0:1;return 1; }
static void test_aiz_tree_palette_boundary(void)
{
    static GVDP v;static uint8_t before[65536];uint32_t native[320],out[796];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    g_ram[0xF600]=12;write32(0xB000,0x1234);word(g_ram,0x8000,97);
    word(g_ram,0x8008,0x8100);word(g_ram,0xEEC2,8);
    word(g_ram,0xEE80,0x2D80);word(g_ram,0xEE84,0x2E0);word(g_ram,0xEE90,0x2E0);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.vsram[0]=v.vsram[1]=0x2E0;
    word(v.vram,0xF000,(unsigned)-0x2D80);v.cram[17]=0xEEE;v.cram[47]=0xC02;
    memset(v.vram+32,0xFF,32);
    for(unsigned i=0;i<4;i++)word(g_ram,0x9008+i*2,0xC001);
    for(unsigned x=0;x<320;x++)native[x]=genesis_dac_cram_to_argb(0xC02,GENESIS_DAC_NORMAL);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.camera_x=0x2D80;s_build.camera_y=0x2E0;publish_sprites();
    s3_video_set_world_cell(tree_palette_cell);memcpy(before,g_ram,sizeof before);GVDP unchanged=v;
    scanline(&v,0,native,320,out,796);
    for(int x=0;x<796;x++)CHECK(out[x]==genesis_dac_cram_to_argb(x<238?4:0xC02,GENESIS_DAC_NORMAL));
    CHECK(!memcmp(before,g_ram,sizeof before) && !memcmp(&unchanged,&v,sizeof v));
    /* No world/palette correction is allowed in the true native viewport. */
    CHECK(!memcmp(out+238,native,sizeof native));
    CHECK(!aiz_tree_color(0x2D00,0x300,0,320,47));
    CHECK(!aiz_tree_color(0x2D80,0x300,-1,320,47));
    CHECK(!aiz_tree_color(0x2D00,0x480,-1,320,47));
    CHECK(!aiz_tree_color(0x2D00,0x300,-1,320,46));
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
    scanline(&v,0,native,320,out,320);CHECK(!memcmp(out,native,sizeof native));
}
static void test_hcz_tunnel_palette_retirement(void)
{
    static GVDP v;static uint8_t before[65536];uint32_t native[320],out[1603];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("32:9"));
    g_ram[0xF600]=12;g_ram[0xF711]=1;g_ram[0xFE10]=1;
    write32(0xB000,0x1234);word(g_ram,0x8000,97);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE80,0x960);word(g_ram,0xEE84,0x580);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.vsram[0]=0x580;
    word(v.vram,0xF000,(unsigned)-0x960);v.cram[17]=0xEEE;
    const unsigned old_colors[]={0xB80,0x240,0x220};
    const unsigned incoming[]={0xCEE,0xACE,0x8A};
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.world_tag=0x101;
    s_build.camera_x=0x960;s_build.camera_y=0x580;publish_sprites();
    s3_video_set_world_cell(tree_palette_cell);
    const int widths[]={320,398,523,796,1603};
    for(unsigned color=0;color<3;++color) {
        v.cram[56+color]=(uint16_t)incoming[color];
        memset(v.vram+32,(int)(8+color)*17,32);
        for(unsigned i=0;i<4;++i)word(g_ram,0x9008+i*2,0x6001);
        uint32_t live=genesis_dac_cram_to_argb(incoming[color],GENESIS_DAC_NORMAL);
        uint32_t retained=genesis_dac_cram_to_argb(old_colors[color],GENESIS_DAC_NORMAL);
        for(unsigned i=0;i<320;++i)native[i]=live;
        for(unsigned c=0;c<5;++c) {
            int w=widths[c],origin=(w-320)/2;
            width(w,224,320,224);memcpy(before,g_ram,sizeof before);GVDP unchanged=v;
            scanline(&v,0,native,320,out,w);
            for(int x=0;x<w;++x) {
                int nx=x-origin,wx=0x960+nx;
                CHECK(out[x]==(nx<0 && wx<0x900?retained:live));
            }
            CHECK(!memcmp(out+origin,native,sizeof native));
            CHECK(!memcmp(before,g_ram,sizeof before) && !memcmp(&unchanged,&v,sizeof v));
        }
    }
    /* Another host area/act, the original pre-switch camera and rows outside
     * the current tunnel retain their installed palette everywhere. */
    for(unsigned c=0;c<5;++c) {
        unsigned camera=c==2?0x8E0:0x960,cy=c==3?0x4F0:c==4?0x600:0x580;
        g_ram[0xFE10]=c==0?2:1;g_ram[0xFE11]=c==1;
        word(g_ram,0xEE80,camera);word(g_ram,0xEE84,cy);
        word(v.vram,0xF000,(unsigned)-camera);v.vsram[0]=(uint16_t)cy;
        s_build.camera_x=(int)camera;s_build.camera_y=(int)cy;
        s_build.world_tag=(unsigned)ram16(0xFE10)+1u;publish_sprites();
        width(796,224,320,224);scanline(&v,0,native,320,out,796);
        for(unsigned x=0;x<796;++x)CHECK(out[x]==native[0]);
    }
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
}
static unsigned restored_hcz_palette(unsigned source)
{
    return source==S3_ART_BANK+0x8C594?0x3F0000:0x3F0040;
}
static void test_hcz_boss_foreground_palette(void)
{
    static GVDP v;static uint8_t before[65536];uint32_t native[320],out[796];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("32:9"));
    g_ram[0xF600]=12;g_ram[0xF711]=1;g_ram[0xFE10]=1;
    write32(0xB000,0x1234);word(g_ram,0x8000,160);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE80,0x3680);word(g_ram,0xEE84,0x638);word(g_ram,0xF646,0x6A0);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.vsram[0]=0x638;
    word(v.vram,0xF000,(unsigned)-0x3680);v.cram[17]=0xEEE;v.cram[20]=0xE;
    word(g_rom,S3_ART_BANK+0x8C594+8,0xE0);
    word(g_rom,S3_ART_BANK+0x8C654+32+8,0xE00);
    memset(v.vram+32,0x44,32);
    for(unsigned i=0;i<4;++i)word(g_ram,0x9008+i*2,0x2001);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.world_tag=0x101;
    s_build.camera_x=0x3680;s_build.camera_y=0x638;publish_sprites();
    s3_video_set_world_cell(tree_palette_cell);
    uint32_t live=genesis_dac_cram_to_argb(0xE,GENESIS_DAC_NORMAL);
    for(unsigned x=0;x<320;++x)native[x]=live;
    width(796,224,320,224);memcpy(before,g_ram,sizeof before);GVDP unchanged=v;
    scanline(&v,0,native,320,out,796);
    uint32_t dry=genesis_dac_cram_to_argb(0xE0,GENESIS_DAC_NORMAL);
    for(int x=0;x<796;++x)CHECK(out[x]==(x<238?dry:live));
    scanline(&v,104,native,320,out,796);
    uint32_t wet=genesis_dac_cram_to_argb(0xE00,GENESIS_DAC_NORMAL);
    for(int x=0;x<796;++x)CHECK(out[x]==(x<238?wet:live));
    CHECK(!memcmp(before,g_ram,sizeof before) && !memcmp(&unchanged,&v,sizeof v));
    /* A donor palette also owns the retained dry/wet bricks. The boss's
     * native viewport and guest CRAM still keep their live colours. */
    word(g_rom,0x3F0000+8,0xCE);word(g_rom,0x3F0040+32+8,0xEE);
    s3_video_set_palette_source(restored_hcz_palette);
    scanline(&v,0,native,320,out,796);
    dry=genesis_dac_cram_to_argb(0xCE,GENESIS_DAC_NORMAL);
    for(int x=0;x<796;++x)CHECK(out[x]==(x<238?dry:live));
    scanline(&v,104,native,320,out,796);
    wet=genesis_dac_cram_to_argb(0xEE,GENESIS_DAC_NORMAL);
    for(int x=0;x<796;++x)CHECK(out[x]==(x<238?wet:live));
    CHECK(!memcmp(before,g_ram,sizeof before) && !memcmp(&unchanged,&v,sizeof v));
    s3_video_set_palette_source(NULL);
    /* The incoming act and the boss's native viewport keep their palette. */
    g_ram[0xFE11]=1;s_build.world_tag=0x102;publish_sprites();
    scanline(&v,0,native,320,out,796);
    for(unsigned x=0;x<796;++x)CHECK(out[x]==live);
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
}
static void test_aiz_intro_owned_pose(void)
{
    static GVDP v;static SceneFrame restored;uint32_t out[796],pal[64]={0};
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    g_ram[0xF600]=12;word(g_ram,0x8000,97);word(g_ram,0x8008,0x8100);
    write32(0xB000,0x1234);write32(0xB172,S3_AIZ_PLANE_INTRO);
    write32(0xB17E,S3_SUPER_MAP);word(g_ram,0xB17C,0x680);
    word(g_ram,0xB182,120);word(g_ram,0xB186,144);g_ram[0xB194]=33;
    word(g_ram,0xAC00,2);word(g_ram,0xAC02,0xB172);
    word(g_rom,S3_SUPER_MAP+33*2,0x100);word(g_rom,S3_SUPER_MAP+0x100,1);
    word(g_rom,S3_SUPER_MAP+0x102,4);word(g_rom,S3_SUPER_MAP+0x104,0);word(g_rom,S3_SUPER_MAP+0x106,0);
    word(g_rom,S3_SUPER_PLC+33*2,0x100);word(g_rom,S3_SUPER_PLC+0x100,1);word(g_rom,S3_SUPER_PLC+0x102,0x1001);
    memset(g_rom+0x100020,0x11,32);memset(g_rom+0x100040,0x22,32);
    memset(v.vram+0x680*32,0x99,64);v.reg[5]=0x7C;
    s_capture_frame=&s_build;s_capture_readonly=0;capture_objects();
    CHECK(s_build.aiz_super_pose==1 && s_build.count==1 && !g_ram[0xFE19]);
    publish_sprites();select_scene(&v,0);
    CHECK(s_display && s_display->aiz_super_pose==1);
    /* Exact pose lives with the publication, independently of newer RAM. */
    g_ram[0xB194]=34;pal[1]=0xFF112233;pal[9]=0xFF998877;
    memset(out,0,sizeof out);memset(s_priority,0,796);
    GVDP unchanged=v;draw_scene_sprites(&v,16,out,796,0,pal);
    for(int x=230;x<238;x++)CHECK(out[x]==pal[1]);
    for(int x=238;x<246;x++)CHECK(out[x]==pal[9]); /* native centre untouched */
    CHECK(!memcmp(&v,&unchanged,sizeof v) && !g_ram[0xFE19]);
    uint8_t *state=(uint8_t *)malloc(sizeof s_build);CHECK(state);
    S3StateIO save={state,sizeof s_build,0,0,1};scene_frame_state(&save,&s_build);CHECK(save.ok);
    memset(&restored,0,sizeof restored);S3StateIO load={state,sizeof s_build,0,2,1};
    scene_frame_state(&load,&restored);CHECK(load.ok && restored.aiz_super_pose==1);
    unsigned bad_pose=3;memcpy(state+offsetof(SceneFrame,aiz_super_pose),&bad_pose,sizeof bad_pose);
    S3StateIO bad={state,sizeof s_build,0,1,1};scene_frame_state(&bad,&restored);CHECK(!bad.ok);free(state);
    write32(0xB17E,0x1000);capture_objects();CHECK(!s_build.aiz_super_pose);
    s_display=NULL;CHECK(configure("off"));
}
static int ship_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)ram;
    if(background){*cell=0;return 1;}
    /* Original AIZ2 second-camera coordinates must not be unwrapped into
     * the ordinary camera's neighboring 1024px page. */
    CHECK(y>=0xA00 || (y>=0x1C0 && y<0x300));
    if(y>=0xA00){CHECK(x>=0x3E00 && x<0x4300);*cell=1;}
    else {CHECK(x>=0x4100 && x<0x4800);*cell=2;}
    return 1;
}
static int private_plane_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)ram;(void)x;(void)y;*cell=background?2:1;return 1;
}
static void test_private_plane_colors(void)
{
    static GVDP v;uint32_t native[320]={0},out[398];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("fit"));width(398,224,320,224);
    g_ram[0xF600]=12;g_ram[0xFE10]=0x26;write32(0xB000,0x1234);
    word(g_ram,0x8000,16);word(g_ram,0x8008,0x8100);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xEEE;v.cram[17]=0xE00;
    memset(v.vram+32,0x11,64);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
    s3_video_set_world_cell(private_plane_cell);test_private_planes=1;
    for(unsigned phase=0;phase<4;phase++) {
        uint16_t fa=phase==2?0x2001:phase==3?0:1,ba=phase==1?0x8002:2;
        for(unsigned i=0;i<4;i++){word(g_ram,0x9008+i*2,fa);word(g_ram,0x9010+i*2,ba);}
        for(unsigned row=0;row<=80;row+=80) {
            scanline(&v,0,native,320,out,398);
            scanline(&v,(int)row,native,320,out,398);
            uint32_t color=phase?0xFF0000FFu:row>=80?0xFF00FF00u:0xFFFF0000u;
            for(unsigned x=0;x<398;x++)CHECK(out[x]==color);
        }
    }
    test_private_planes=0;s3_video_set_world_cell(NULL);CHECK(configure("off"));
}
static void test_aiz2_retired_grove(void)
{
    static GVDP v;static AizArt saved;uint32_t native[320],out[796];uint8_t before[65536];
    saved=s_aiz_ship_art;int attempted=s_aiz_ship_art_attempted,ready=s_aiz_ship_art_ready;
    memset(&s_aiz_ship_art,0,sizeof s_aiz_ship_art);s_aiz_ship_art_attempted=s_aiz_ship_art_ready=1;
    memset(s_aiz_ship_art.video.vram+32,0x33,32);
    for(unsigned i=0;i<4;i++)word(s_aiz_ship_art.blocks,8+i*2,1);
    const struct { unsigned character,camera,retired; } cases[]={{0,0x4880,1},{2,0x4100,1},{2,0x40F0,0}};
    for(unsigned n=0;n<sizeof cases/sizeof *cases;n++) {
        CHECK(configure("off"));CHECK(configure("32:9"));
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        g_ram[0xF600]=12;g_ram[0xFE11]=1;g_ram[0xB038]=(uint8_t)cases[n].character;
        write32(0xB000,0x1234);word(g_ram,0x8000,160);word(g_ram,0x8002,4);word(g_ram,0x8008,0x8100);
        word(g_ram,0xEE80,cases[n].camera);word(g_ram,0xEEC2,20);
        for(unsigned i=0;i<4;i++){word(g_ram,0x9008+i*2,1);word(g_ram,0x9010+i*2,2);}
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.cram[1]=0xE;v.cram[3]=0xE00;
        memset(v.vram+32,0x11,32);word(v.vram,0xF000,(unsigned)-cases[n].camera);
        memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
        s3_video_set_world_cell(private_plane_cell);memcpy(before,g_ram,sizeof before);
        for(unsigned i=0;i<320;i++)native[i]=0xFFFF0000u;
        scanline(&v,0,native,320,out,796);
        for(unsigned x=0;x<796;x++)CHECK(out[x]==(x<238 && cases[n].retired?0xFF0000FFu:0xFFFF0000u));
        CHECK(!memcmp(before,g_ram,sizeof before));s3_video_set_world_cell(NULL);
    }
    s_aiz_ship_art=saved;s_aiz_ship_art_attempted=attempted;s_aiz_ship_art_ready=ready;
    CHECK(configure("off"));
}
static void test_aiz2_ship_cameras(void)
{
    static GVDP v;uint32_t native[320]={0},out[796];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    g_ram[0xF600]=12;g_ram[0xFE11]=1;write32(0xB000,0x1234);
    word(g_ram,0x8000,256);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE80,0x4288);word(g_ram,0xEE84,0x1C0);
    word(g_ram,0xEE98,0x3FB5);word(g_ram,0xEE9C,0xAB3);word(g_ram,0xEED6,0xFF00);
    word(g_ram,0xEEC2,0x14);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[11]=3;v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xE;v.cram[2]=0xE0;
    memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);
    for(unsigned i=0;i<4;i++){word(g_ram,0x9008+i*2,1);word(g_ram,0x9010+i*2,2);}
    for(unsigned y=0;y<224;y++)word(v.vram,0xF000+y*4,(unsigned)-(y<65?0x3FB5:0x4288));
    memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
    s3_video_set_world_cell(ship_cell);
    v.vsram[0]=0xAB3;scanline(&v,0,native,320,out,796);
    for(int x=0;x<796;x++)CHECK(out[x]==0xFFFF0000u);
    scanline(&v,64,native,320,out,796);
    for(int x=0;x<796;x++)CHECK(out[x]==0xFFFF0000u);
    /* The actual VDP interrupt changes only live VSRAM; the published RAM,
     * camera, art, and actor origin stay immutable for this frame. */
    v.vsram[0]=0x1C0;scanline(&v,65,native,320,out,796);
    for(int x=0;x<796;x++)CHECK(out[x]==0xFF00FF00u);
    CHECK(s_camera==0x4288 && s_camera_y==0x1C0);
    /* Native DoShipLoop wraps by $200. Its installed ground canvas differs
     * from the adjacent raw-layout columns; those columns must not appear
     * in either margin. Preserve the separate HInt ship band above it. */
    word(g_ram,0xEEB2,4);word(g_ram,0xEEC0,8);
    v.cram[3]=0xE00;memset(v.vram+96,0x33,32);
    for(unsigned i=0;i<64*32;i++)word(v.vram,0xC000+i*2,3);
    v.vsram[0]=0xAB3;scanline(&v,0,native,320,out,796);
    for(int x=0;x<796;x++)CHECK(out[x]==0xFFFF0000u);
    v.vsram[0]=0x1C0;scanline(&v,65,native,320,out,796);
    /* Unused native columns can still contain the unique outgoing ledge.
     * They must not repeat over the incoming flat ground in a wide view. */
    for(int x=0;x<796;x++) {
        int wx=0x4288+x-238;
        CHECK(out[x]==(x>=558 && wx>=0x4200 && wx<0x4440?0xFF00FF00u:0xFF0000FFu));
    }
    /* EndRefresh retires the ship before the installed foreground rows.
     * Keep their canvas through the grove instead of exposing raw partial
     * tree columns when the upper ship flag clears. */
    word(g_ram,0xEED6,0);word(g_ram,0xEEC0,16);
    v.vsram[0]=0x1C0;scanline(&v,0,native,320,out,796);
    scanline(&v,65,native,320,out,796);
    for(int x=0;x<796;x++) {
        int wx=0x4288+x-238;
        CHECK(out[x]==(wx>=0x4380 && wx<0x4880?0xFF0000FFu:0xFF00FF00u));
    }
    /* The incoming complete grove is a spatial layout again; a retained
     * outgoing canvas must not repeat over its future columns. */
    word(g_ram,0xEE80,0x4580);
    for(unsigned y=0;y<224;y++)word(v.vram,0xF000+y*4,(uint16_t)-0x4580);
    scanline(&v,0,native,320,out,796);scanline(&v,65,native,320,out,796);
    for(int x=0;x<796;x++) {
        int wx=0x4580+x-238;
        CHECK(out[x]==(wx>=0x4380 && wx<0x4640?0xFF0000FFu:0xFF00FF00u));
    }
    word(g_ram,0xEE80,0x4288);
    for(unsigned y=0;y<224;y++)word(v.vram,0xF000+y*4,(unsigned)-(y<65?0x3FB5:0x4288));
    word(g_ram,0xEED6,0xFF00);word(g_ram,0xEEC0,8);
    word(g_ram,0xEEB2,0);
    v.vsram[0]=0xAB3;scanline(&v,0,native,320,out,796);
    v.vsram[0]=0x1C0;scanline(&v,65,native,320,out,796);
    for(int x=0;x<796;x++)CHECK(out[x]==0xFF00FF00u);
    /* The installed row can lag the published ship bob by one pixel,
     * including across a 1024px boundary. Its scroll remains owned by the
     * ship; ordinary HInt ground rows must keep the foreground camera. */
    const unsigned ship_y[]={0xAB3,0xC00};
    for(unsigned i=0;i<sizeof ship_y/sizeof *ship_y;i++)for(int delta=-1;delta<=1;delta+=2) {
        word(g_ram,0xEE9C,ship_y[i]);
        v.vsram[0]=(ship_y[i]+delta)&1023u;
        scanline(&v,0,native,320,out,796);
        for(int x=0;x<796;x++)CHECK(out[x]==0xFFFF0000u);
        v.vsram[0]=0x1C0;scanline(&v,65,native,320,out,796);
        for(int x=0;x<796;x++)CHECK(out[x]==0xFF00FF00u);
    }
    word(g_ram,0xEE9C,0xAB3);
    /* A ship bob between completed frames must not turn its upper band
     * into ground during fractional presentation. The two cameras use
     * different 1024px pages, so choosing the wrong bank is observable. */
    v.vsram[0]=0xAB3;scanline(&v,0,native,320,out,796);
    memcpy(ix_current()->cram[0],v.cram,sizeof v.cram);
    ix_previous()->fg_scroll[0]=0xAB1;ix_current()->fg_scroll[0]=0xAB3;
    ix_previous()->hs[0][0]=ix_current()->hs[0][0]=-0x3FB5;
    ix_previous()->hs[0][1]=ix_current()->hs[0][1]=0;
    s_interpolating=1;s_interpolation_phase=.5;
    scanline(&v,0,native,320,out,796);
    for(int x=0;x<796;x++)CHECK(out[x]==0xFFFF0000u);
    s_interpolating=0;
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
}
#ifndef SONIC3_STANDALONE
static int mhz_ship_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)ram;
    if(background){CHECK(x>=0 && x<512);*cell=3;return 1;}
    if(y<0x200) {
        /* The native ship canvas is on a different 1024px page from the
         * nearest ordinary-camera unwrap. Sampling its lookalike there
         * would repeat unrelated hull rows instead of this finite bank. */
        CHECK(x>=0x46C0 && x<0x4A00);
        *cell=x>=0x4780?0:1;
    } else {
        CHECK(y>=0x280 && y<0x400 && x>=0x44B0 && x<0x47D0);
        *cell=2;
    }
    return 1;
}
static void test_mhz2_ship_cameras(void)
{
    static GVDP v;uint32_t native[320],out[798];uint8_t before[65536];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    g_ram[0xF600]=12;g_ram[0xFE10]=7;g_ram[0xFE11]=1;write32(0xB000,0x1234);
    word(g_ram,0x8000,160);word(g_ram,0x8002,8);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE80,0x45A0);word(g_ram,0xEE84,0x280);
    word(g_ram,0xEE98,0x39);word(g_ram,0xEE9C,0x83);word(g_ram,0xA800,0x47BA);
    word(g_ram,0xEEC0,16);word(g_ram,0xEEC2,36);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[11]=3;v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xE;v.cram[2]=0xE0;v.cram[3]=0xE00;
    memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);memset(v.vram+96,0x33,32);
    for(unsigned i=0;i<4;i++){word(g_ram,0x9008+i*2,1);word(g_ram,0x9010+i*2,2);word(g_ram,0x9018+i*2,3);}
    memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
    s3_video_set_world_cell(mhz_ship_cell);memcpy(before,g_ram,sizeof before);
    for(unsigned cut=37;cut<=173;cut+=136) {
        for(unsigned y=0;y<224;y++)word(v.vram,0xF000+y*4,(uint16_t)-(y<cut?0x47BA:0x45A0));
        v.vsram[0]=0x82;out[0]=out[797]=0xDEADBEEFu;
        scanline(&v,0,native,320,out+1,796);
        for(int x=0;x<796;x++)CHECK(out[x+1]==(0x47BA+x-238>=0x4780?0xFF0000FFu:0xFFFF0000u));
        CHECK(out[0]==0xDEADBEEFu && out[797]==0xDEADBEEFu);
        /* HInt may occur at any installed row. The immutable frame still
         * has ship VSRAM, while the real VDP has switched to the ground. */
        v.vsram[0]=0x280;scanline(&v,(int)cut,native,320,out+1,796);
        for(int x=0;x<796;x++)CHECK(out[x+1]==0xFF00FF00u);
        CHECK(s_camera==0x45A0 && s_camera_y==0x280);
        CHECK(!memcmp(before,g_ram,sizeof before));
    }
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
    for(unsigned x=0;x<320;x++)native[x]=0xFF000000u+x;
    scanline(&v,0,native,320,out,320);CHECK(!memcmp(native,out,sizeof native));
}
#else
static void test_mhz2_ship_cameras(void){}
#endif
#ifndef SONIC3_STANDALONE
static unsigned ordinary_capture_queries;
static int ordinary_capture_background(const uint8_t *ram,int x,int y,int sx,int sy,int presentation_camera_x,
                                       uint16_t *attr,uint8_t *pixel,uint16_t *color)
{
    (void)ram;(void)x;(void)y;(void)sx;(void)sy;(void)presentation_camera_x;(void)attr;(void)pixel;(void)color;
    ++ordinary_capture_queries;return 0;
}
static void test_ordinary_capture_provider_scope(void)
{
    uint8_t before[65536];
    memset(g_ram,0,sizeof g_ram);CHECK(configure("off"));
    g_ram[0xF600]=12;g_ram[0xFE10]=7;
    word(g_ram,0xEEAA,0xFFF);s_capture_frame=&s_build;s_capture_readonly=1;
    word(g_rom,0x1000,2);word(g_rom,0x1002,1);memset(g_rom+0x1004,0,6);
    for(unsigned n=0;n<3;++n) {
        unsigned o=0xB000+n*0x4A;
        write32(o,0x1234);write32(o+12,0x1000);
        word(g_ram,o+0x10,128+n*16);word(g_ram,o+0x14,128);
        word(g_ram,0xAC02+n*2,o);
    }
    word(g_ram,0xAC00,6);memcpy(before,g_ram,sizeof before);
    s3_video_set_background_override(ordinary_capture_background);ordinary_capture_queries=0;
    capture_objects();CHECK(s_build.count==3);
    CHECK(ordinary_capture_queries==0 && !memcmp(before,g_ram,sizeof before));
    s3_video_set_background_override(NULL);s_capture_readonly=0;
}
static void test_mhz2_rotor_margins(void)
{
    static GVDP v;uint32_t out[798],pal[64]={0};uint8_t before[65536];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_capture_frame=&s_build;
    word(g_ram,0xFE10,0x701);word(g_ram,0xEEC0,16);word(g_ram,0x8000,0x90);
    word(g_ram,0xA80C,0xB128);word(g_ram,0xA80E,0xB172);
    word(g_ram,0xA800,0x45BB);word(g_ram,0xEE9C,0x86);
    write32(0xB128,0x5582E);write32(0xB172,0x5582E);write32(0xB1BC,0x5582E);
    word(g_ram,0xB128+0x14,210);word(g_ram,0xB172+0x14,210);
    /* One original mapping cell and live VRAM; no invented ROM/art cache. */
    word(g_rom,0x55908+5*2,0x20);word(g_rom,0x55928,1);
    g_rom[0x5592A]=g_rom[0x5592B]=0;word(g_rom,0x5592C,0);word(g_rom,0x5592E,0);
    memset(v.vram+32,0x11,32);pal[1]=0xFFFF0000u;
    v.reg[13]=0x3C;word(v.vram,0xF000,(uint16_t)-0x45BB);v.vsram[0]=0x86;
    memcpy(before,g_ram,sizeof before);
    s_capture_slot=5;extend_mhz_ship_rotor(0xB128,0x55908,5,1,0);
    s_capture_slot=6;extend_mhz_ship_rotor(0xB172,0x55908,5,1,0);
    CHECK(s_build.count>0);
    for(unsigned i=0;i<s_build.count;++i) {
        CHECK(s_build.sprites[i].hud==SCENE_MHZ_ROTOR);
        CHECK(s_build.sprites[i].x>=0x4280 && s_build.sprites[i].x<0x4800);
    }
    unsigned count=s_build.count;
    extend_mhz_ship_rotor(0xB1BC,0x55908,5,1,0);CHECK(s_build.count==count);
    extend_mhz_ship_rotor(0xB172,0x55908,4,1,0);CHECK(s_build.count==count);
    extend_mhz_ship_rotor(0xB172,0x55909,5,1,0);CHECK(s_build.count==count);
    /* Original native cells include a stale wrapped left pose. Only the
     * native-center original survives alongside the new margin poses. */
    s_build.code[5]=s_build.code[6]=0x5582E;
    s_build.sprites[s_build.count++]=(SceneSprite){217,82,1,0,2,256,5};
    s_build.sprites[s_build.count++]=(SceneSprite){-36,82,1,0,2,256,6};
    s_display=&s_build;s_frame_level=1;s_frame_zone=7;s_frame_act=1;
    memcpy(s_world_frame,g_ram,sizeof g_ram);
    for(unsigned i=0;i<798;++i)out[i]=0x12345678u;
    memset(s_priority,0,796);draw_scene_sprites(&v,82,out+1,796,238,pal);
    for(int x=0;x<796;++x) {
        int red=(x>=199 && x<207)||(x>=455 && x<463)||(x>=711 && x<719);
        CHECK(out[x+1]==(red?0xFFFF0000u:0x12345678u));
    }
    CHECK(out[0]==0x12345678u && out[797]==0x12345678u);
    /* Installed scroll/bob may advance beyond the captured WRAM. Both
     * margin copies follow that owner; native-center pixels stay untouched. */
    word(v.vram,0xF000,(uint16_t)-0x45BC);v.vsram[0]=0x87;
    for(unsigned i=0;i<798;++i)out[i]=0x12345678u;
    memset(s_priority,0,796);draw_scene_sprites(&v,81,out+1,796,238,pal);
    for(int x=0;x<796;++x)CHECK(out[x+1]==(((x>=198 && x<206)||(x>=710 && x<718))?0xFFFF0000u:0x12345678u));
    CHECK(!memcmp(before,g_ram,sizeof before));
    /* Resolve both clipping edges at each supported mapping zoom. Native
     * cells retain only the center; projected cells retain only margins. */
    word(v.vram,0xF000,(uint16_t)-0x45BB);v.vsram[0]=0x86;
    memset(v.vram+32,0x11,128);
    const int starts[]={-16,0,222,234,238,250,542,554,558,570,790};
    const unsigned zooms[]={128,256,512};
    for(unsigned kind=0;kind<2;++kind)for(unsigned z=0;z<3;++z)
        for(unsigned pos=0;pos<sizeof starts/sizeof starts[0];++pos) {
            int base=starts[pos],span=32*(int)zooms[z]/256;
            s_build.count=1;
            s_build.sprites[0]=(SceneSprite){(int16_t)(base-238+(kind?0:0x45BB)),
                (int16_t)(82+(kind?0:0x86)),1,12,
                (uint8_t)(kind?2:SCENE_MHZ_ROTOR),(uint16_t)zooms[z],5};
            for(unsigned i=0;i<798;++i)out[i]=0x12345678u;
            memset(s_priority,0,796);draw_scene_sprites(&v,82,out+1,796,238,pal);
            for(int x=0;x<796;++x) {
                int inside=x>=238 && x<558;
                int red=x>=base && x<base+span && (kind?inside:!inside);
                CHECK(out[x+1]==(red?0xFFFF0000u:0x12345678u));
            }
            CHECK(out[0]==0x12345678u && out[797]==0x12345678u);
        }
    /* The published MHZ scene retains the projected pose even if the
     * next live context has changed. State publication owns this dispatch. */
    s_build.world_tag=0x702;s_frame_level=0;s_frame_zone=0;s_frame_act=0;
    s_build.count=1;s_build.sprites[0]=(SceneSprite){0x45BB-240,216,1,0,SCENE_MHZ_ROTOR,256,5};
    for(unsigned i=0;i<798;++i)out[i]=0x12345678u;
    memset(s_priority,0,796);draw_scene_sprites(&v,82,out+1,796,238,pal);
    for(int x=0;x<796;++x)CHECK(out[x+1]==((x<6)?0xFFFF0000u:0x12345678u));
    CHECK(out[0]==0x12345678u && out[797]==0x12345678u);
    s_build.world_tag=0;s_frame_level=1;s_frame_zone=7;s_frame_act=1;
    /* Native borrow leaves both actor positions zero before arrival. Do
     * not wrap a phantom rotor ahead of the finite incoming ship. */
    s_build.count=0;word(g_ram,0xA800,0x47BA);word(g_ram,0xB128+0x14,0);word(g_ram,0xB172+0x14,0);
    extend_mhz_ship_rotor(0xB128,0x55908,5,1,0);extend_mhz_ship_rotor(0xB172,0x55908,5,1,0);
    word(v.vram,0xF000,(uint16_t)-0x47BA);v.vsram[0]=0x86;
    memcpy(s_world_frame,g_ram,sizeof g_ram);
    for(unsigned i=0;i<798;++i)out[i]=0x12345678u;
    memset(s_priority,0,796);draw_scene_sprites(&v,82,out+1,796,238,pal);
    for(unsigned x=0;x<798;++x)CHECK(out[x]==0x12345678u);
    count=s_build.count;
    CHECK(configure("off"));extend_mhz_ship_rotor(0xB172,0x55908,5,1,0);CHECK(s_build.count==count);
    s_display=NULL;
}
#else
static void test_mhz2_rotor_margins(void){}
#endif
static void test_act_handoff_framing(void)
{
    CameraHandoffPreview saved=s_handoff;int interpolating=s_interpolating;
    memset(&s_handoff,0,sizeof s_handoff);s_interpolating=0;
    /* Ordinary publications can move within one native tick. With no active
     * handoff they retain native framing, including fractional presentation. */
    CHECK(handoff_origin(0,0,796,0x4800,1,0,0,100,0,1)==0);
    CHECK(handoff_origin(8,8,796,0x4800,1,0,0,100,0,1)==8);
    s_interpolating=1;
    CHECK(handoff_origin(12,12,796,0x4800,1,0,0,100,0,1)==12);
    s_interpolating=0;memset(&s_handoff,0,sizeof s_handoff);
    /* The MGZ map rebase glides from its outgoing origin. */
    CHECK(handoff_origin(0x2E00,412,796,0x3000,2,0,4,200,0,1)==412);
    int previous=handoff_origin(0x80,128,796,0x4800,2,1,0,201,0,1);
    CHECK(previous==412 && s_handoff.active);
    CHECK(handoff_origin(0x80,128,796,0x4800,2,1,0,202,1,1)==previous);
    for(unsigned i=1;i<=45;++i) {
        int current=handoff_origin(0x80,128,796,0x4800,2,1,0,201+i,0,1);
        CHECK(current>=128 && current<=previous);previous=current;
    }
    CHECK(previous==128 && !s_handoff.active);

    CHECK(handoff_origin(0x3680,412,796,0x3800,1,0,0,300,0,1)==412);
    for(unsigned n=1;n<=8;++n) {
        CHECK(handoff_origin(0x3680,412,796,0x3800,1,0,4,300+n,0,1)==412);
        CHECK(s_handoff.alpha==(n<8?(int)n*32:255));
    }
    CHECK(handoff_origin(0x80,128,796,0x4800,1,1,0,312,0,1)==128);
    CHECK(!s_handoff.active && s_handoff.alpha==255);
    uint32_t pixel=0xFFAABBCCu;
    handoff_dip(&pixel,1);
    CHECK(pixel==0xFF000000u);
    CHECK(handoff_origin(0x80,128,796,0x4800,1,1,4,313,1,1)==128);
    CHECK(s_handoff.alpha==255);
    for(unsigned n=1;n<=11;++n) {
        CHECK(handoff_origin(0x80,128,796,0x4800,1,1,4,313+n,0,1)==128);
        CHECK(s_handoff.alpha==(n<11?255-(int)n*24:0));
    }
    s_handoff=saved;s_interpolating=interpolating;
}
static void test_campaign_background_edges(void)
{
    static GVDP v;uint32_t native[320]={0},out[796],baseline[796];
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    CHECK(configure("16:9"));g_ram[0xF600]=12;write32(0xB000,0x1234);
    word(g_ram,0x8000,64);word(g_ram,0x8002,4);word(g_ram,0x8008,0x8100);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xE;v.cram[2]=0xE0;
    memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);
    for(unsigned i=0;i<4;i++){word(g_ram,0x9008+i*2,1);word(g_ram,0x9010+i*2,2);}
    memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
    s3_video_set_world_cell(cd_edge_cell);
    const int widths[]={320,398,523,796},cameras[]={0,8,16,31,39,40,56,100,7600,7800,7833,7872};
    /* Ordinary HCZ1/CNZ1/MHZ2/FBZ1/SOZ1 derive B from A, rather than holding B while A
     * moves. Their real deformation contract is tested separately below. */
    const unsigned zones[]={0,0x200,0x201,0x400,0x700,0x2000,0x2200,0x2800,0x3400,0x4000,0x5B00};
    for(unsigned z=0;z<sizeof zones/sizeof *zones;z++)for(unsigned w=0;w<4;w++) {
#ifndef SONIC3_STANDALONE
        if(zones[z]==0x400)continue; /* Exact factory bands are tested below. */
#endif
        word(g_ram,0xFE10,zones[z]);int canvas=widths[w];
        word(g_ram,0xEEC2,0);
        word(v.vram,0xF002,0); /* fixed game background: only foreground camera moves */
        for(unsigned c=0;c<sizeof cameras/sizeof cameras[0];c++) {
            int camera=cameras[c];word(g_ram,0xEE80,camera);word(v.vram,0xF000,(unsigned)-camera);
            scanline(&v,0,native,320,out,canvas);
            if(!c)memcpy(baseline,out,(size_t)canvas*sizeof *out);
            else CHECK(!memcmp(baseline,out,(size_t)canvas*sizeof *out));
            CHECK(s_left==view_left(camera,canvas) && s_native_x==camera-s_left);
            CHECK(s3_video_presentation_camera_x(camera)==s_left+(canvas-320)/2);
        }
        /* Genuine line-scroll movement remains visible at the edge. */
        word(g_ram,0xEE80,0);word(v.vram,0xF000,0);word(v.vram,0xF002,(unsigned)-8);
        scanline(&v,0,native,320,out,canvas);
        for(int x=0;x<canvas-8;x++)CHECK(out[x]==baseline[x+8]);
    }
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
}
static int edge_parallax_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)ram;(void)y;*cell=background?(uint16_t)(2+((x>>4)&1)):0;return 1;
}
static void test_bounded_parallax_projection(void)
{
    static GVDP v;uint32_t native[320]={0},out[796],reference[796],narrow[320];
    static uint8_t before[65536];
    const unsigned zones[]={0x300,0x301,0x701};
    for(unsigned x=0;x<320;++x)native[x]=0xFF102030u+x;
    for(unsigned z=0;z<sizeof zones/sizeof zones[0];++z) {
        int forest=zones[z]==0x701,right=zones[z]==0x301;
#ifdef SONIC3_STANDALONE
        if(forest)continue;
#endif
        for(unsigned band=0;band<(forest?1u:5u);++band) {
            static const int ys[]={0,0x80,0xB0,0x110,0x1D0};
            static const int speeds[]={1,4,8,14,16};
            int y=forest?0:ys[band],speed=forest?12:speeds[band];
            CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
            memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
            write32(0xB000,0x1234);g_ram[0xF600]=12;g_ram[0xF711]=1;
            word(g_ram,0xFE10,zones[z]);word(g_ram,0x8000,right?152:64);word(g_ram,0x8008,0x8100);
            if(right)word(g_ram,0xEEC2,8);
            word(g_ram,0xEE90,y);v.vsram[1]=(uint16_t)y;
            v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
            v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
            v.cram[2]=0xE;v.cram[3]=0xE0;
            memset(v.vram+64,0x22,32);memset(v.vram+96,0x33,32);
            for(unsigned n=0;n<4;++n){word(g_ram,0x9010+n*2,2);word(g_ram,0x9018+n*2,3);}
            s3_video_set_world_cell(edge_parallax_cell);
            for(unsigned c=0;c<4;++c) {
                static const int cameras[]={0,145,223,238};
                int camera=right?0x49D2+cameras[c]/2:
                    forest?(c?cameras[c]:152):cameras[c];
                int lag=c&1?4:0;
                word(g_ram,0xEE80,camera+lag);
                /* Native scroll/SAT can precede the next RAM camera copy,
                 * and Events_fg_1 need not match that newer copy either. */
                word(g_ram,0xEEB6,camera+lag-(forest && c==2?5:0));
                word(v.vram,0xF000,(unsigned)-camera);
                word(v.vram,0xF002,(unsigned)-(camera*speed/32+(forest && c==1?1:0)));
                memset(&s_build,0,sizeof s_build);s_build.scene=1;
                s_build.camera_x=camera;s_build.camera_y=0;publish_sprites();
                g_ram[0xF62A]=1;s3_video_vblank();g_ram[0xF62A]=0;
                memcpy(before,g_ram,sizeof before);
                scanline(&v,0,native,320,out,796);
                CHECK(s_frame_level);CHECK(out[0]==0xFFFF0000u || out[0]==0xFF00FF00u);
                if(!c)memcpy(reference,out,sizeof reference);
                else {
                    if(memcmp(reference,out,sizeof reference))
                        fprintf(stderr,"parallax zone=%X band=%u sample=%u camera=%d actor=%d left=%d upload=%u\n",zones[z],band,c,camera,s_camera,s_left,s_upload_serial);
                    CHECK(!memcmp(reference,out,sizeof reference));
                }
                scanline(&v,0,native,320,narrow,320);
                for(int x=0;x<320;++x) {
                    int source=x-(int16_t)vram16(&v,0xF002);
                    CHECK(narrow[x]==(((unsigned)source>>4)&1?0xFF00FF00u:0xFFFF0000u));
                }
                CHECK(!memcmp(before,g_ram,sizeof before));
            }
            s3_video_set_world_cell(NULL);CHECK(configure("off"));
        }
    }
}

static void test_hcz1_bounded_deformation(void)
{
    static const int cameras[]={0,80,145,223,238};
    static const struct { int row, slope; } bands[]={ {0,32},{64,28},{96,8},
        {415,32},{416,32},{512,33},{607,128},{608,8} };
    s_frame_level=1;s_frame_zone=1;s_frame_act=0;s_frame_bg_event=0;s_frame_fg_y=0x530;
    for(unsigned i=0;i<sizeof bands/sizeof bands[0];++i) {
        CHECK(hcz1_scroll_slope(bands[i].row,s_frame_fg_y)==bands[i].slope);
        for(unsigned j=0;j<sizeof cameras/sizeof cameras[0];++j) {
            s_camera=cameras[j];
            int raw=-(s_camera*bands[i].slope/128);
            CHECK(edge_parallax_scroll(raw,s_camera,s_camera,796,320,bands[i].row,NULL)==
                -(238*bands[i].slope/128));
            CHECK(edge_parallax_scroll(raw,s_camera,0,320,320,bands[i].row,NULL)==raw);
        }
    }
}
static void test_mhz_published_camera_phase(void)
{
#ifndef SONIC3_STANDALONE
    /* Retained native uploads: Plane A and the completed actor camera
     * need not belong to the same tick. The expanded eye remains at238. */
    const int rows[][3]={{156,159,-58},{171,175,-64},{187,187,-70},
                         {204,204,-76},{221,226,-82}};
    s_frame_level=1;s_frame_zone=7;s_frame_act=1;s_frame_bg_event=0;
    for(unsigned n=0;n<sizeof rows/sizeof *rows;++n) {
        s_camera=rows[n][1];
        int eye=INT_MIN;
        CHECK(edge_parallax_scroll(rows[n][2],rows[n][0],s_camera,796,320,450,&eye)==-89);
        CHECK(eye==238);
    }
#endif
}
static void test_mhz_departure_relocation(void)
{
#ifndef SONIC3_STANDALONE
    static uint8_t before[65536];static SceneFrame saved;
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&s_build,0,sizeof s_build);
    s_capture_frame=&s_build;s_build.scene=1;s_build.count=2;
    s_build.sprites[0]=(SceneSprite){500,80,0x52E,5,0,256,12};
    s_build.sprites[1]=(SceneSprite){520,90,0x3EC,5,0,256,13};
    const unsigned body=0xB32E,child=0xB378;
    word(g_ram,0xFE10,0x701);word(g_ram,0xFE04,100);word(g_ram,0x8000,160);
    write32(body,0x75FD4);g_ram[body+5]=10;
    word(g_ram,child+0x46,body);word(g_ram,body+0x10,16004);
    memcpy(before,g_ram,sizeof before);
    capture_mhz_departure(15504,640);
    CHECK(s_build.mhz_departure.phase==1 && s_build.mhz_departure.count==2);
    CHECK(!memcmp(before,g_ram,sizeof before));
    g_ram[body+5]=12;word(g_ram,body+0x10,0x4180);word(g_ram,0xFE04,101);
    s_build.count=0;memcpy(before,g_ram,sizeof before);
    capture_mhz_departure(15504,640);
    CHECK(s_build.mhz_departure.phase==2 && s_build.count==2);
    CHECK(s_build.sprites[0].x==504 && s_build.sprites[1].x==524);
    CHECK(s_build.sprites[0].slot==(SPRITE_MHZ_DEPARTURE<<8));
    CHECK(!memcmp(before,g_ram,sizeof before));saved=s_build;
    /* Repeating presentation at the same native tick cannot move it. */
    s_build.count=0;capture_mhz_departure(15504,640);
    CHECK(s_build.count==2 && s_build.sprites[0].x==504);
    /* The new arena camera must not catch the terminal departing image. */
    word(g_ram,0xFE04,102);s_build.count=0;capture_mhz_departure(15512,640);
    CHECK(s_build.count==2 && s_build.sprites[0].x==508);
    /* Current-build snapshot round-trip retains the pending departure. */
    S3StateIO measure={0};measure.ok=1;scene_frame_state(&measure,&s_build);
    uint8_t *blob=malloc(measure.pos);CHECK(blob);
    S3StateIO io={blob,measure.pos,0,0,1};scene_frame_state(&io,&s_build);CHECK(io.ok);
    memset(&s_build,0,sizeof s_build);io=(S3StateIO){blob,measure.pos,0,2,1};
    scene_frame_state(&io,&s_build);CHECK(io.ok);free(blob);
    CHECK(s_build.mhz_departure.phase==2 && s_build.mhz_departure.count==2);
    word(g_ram,0xFE04,120);s_build.count=0;capture_mhz_departure(15504,640);
    CHECK(!s_build.count && !s_build.mhz_departure.phase);
    s_build=saved;word(g_ram,0xFE10,0x700);s_build.count=0;
    capture_mhz_departure(15504,640);CHECK(!s_build.count && !s_build.mhz_departure.phase);
    CHECK(configure("off"));
#endif
}
static void test_mhz_animation_dma_projection(void)
{
#ifndef SONIC3_STANDALONE
    static uint8_t saved[0x2800];uint8_t dma[0x400];
    memcpy(saved,g_rom+0xBA1C0,sizeof saved);
    for(unsigned n=0;n<sizeof saved;++n)g_rom[0xBA1C0+n]=(uint8_t)((n*37u)^(n>>4));
    /* Independent native DMA word-count tables, including each wrap split. */
    static const unsigned words[2][8]={{128,96,64,32},{512,448,384,320,256,192,128,64}};
    for(unsigned eye=0;eye<1024;++eye)for(unsigned bank=0;bank<2;++bank) {
        unsigned phase=(bank?eye*5/16:eye/4)-eye*3/8;
        phase&=bank?63u:31u;
        unsigned bytes=bank?0x400:0x100,first=bank?0x1D5:0x1B8;
        unsigned source=(bank?0xBA9C0:0xBA1C0)+(phase&7u)*bytes;
        unsigned count=words[bank][phase/8]*2,offset=bytes-count;
        memcpy(dma,g_rom+source+offset,count);memcpy(dma+count,g_rom+source,offset);
        for(unsigned flip=0;flip<2;++flip)for(unsigned tile=0;tile<bytes/32;++tile)
            for(unsigned y=0;y<8;++y) {
                GenesisTileRow row={0};
                mhz_parallax_art((first+tile)|(flip?0x1000u:0),y,(int)eye,&row);
                unsigned at=tile*32+(flip?7-y:y)*4;
                uint32_t expected=(uint32_t)dma[at]<<24|(uint32_t)dma[at+1]<<16|
                    (uint32_t)dma[at+2]<<8|dma[at+3];
                CHECK(row.bits==expected);
            }
    }
    GenesisTileRow unrelated={0};unrelated.bits=0x12345678;
    mhz_parallax_art(0x1C0,0,238,&unrelated);CHECK(unrelated.bits==0x12345678);
    memcpy(g_rom+0xBA1C0,saved,sizeof saved);
#endif
}
static void test_icz_cave_original_dma_rows(void)
{
    static const unsigned bases[]={0xB8580,0xB9580,0xB9780,0xB9880,0xB9900};
    static const unsigned sizes[]={4096,512,256,128,64};
    static uint8_t saved[5056];unsigned end=0;
    for(unsigned n=0;n<5;++n) {
        memcpy(saved+end,g_rom+S3_ART_BANK+bases[n],sizes[n]);
        for(unsigned i=0;i<sizes[n];++i)g_rom[S3_ART_BANK+bases[n]+i]=(uint8_t)((i+n*17)%251);
        end+=sizes[n];
    }
    /* Native normal-cave phase at camera3930/68C: B=-232/838,
     * dynamic B=-116/419. These offsets are the original split-DMA and
     * vertical-loop source addresses, independent of the outgoing VRAM. */
    static const struct { unsigned tile,bank,offset; } rows[]={
        {0x10E,0,2304},{0x116,0,2048},{0x122,1,116},
        {0x12A,2,76},{0x12E,3,44},{0x130,4,8}
    };
    for(unsigned n=0;n<sizeof rows/sizeof *rows;++n)for(unsigned flip=0;flip<2;++flip) {
        GenesisTileRow row={0};row.bits=0x55555555;
        unsigned attr=rows[n].tile|(flip?0x1000:0),at=S3_ART_BANK+bases[rows[n].bank]+rows[n].offset+(flip?28:0);
        icz_cave_art(attr,0,0x3930,0x68C,&row);
        uint32_t expected=(uint32_t)g_rom[at]<<24|(uint32_t)g_rom[at+1]<<16|
            (uint32_t)g_rom[at+2]<<8|g_rom[at+3];CHECK(row.bits==expected);
    }
    GenesisTileRow static_row={0};static_row.bits=0x12345678;
    icz_cave_art(0x200,0,0x3930,0x68C,&static_row);CHECK(static_row.bits==0x12345678);
    end=0;for(unsigned n=0;n<5;++n){memcpy(g_rom+S3_ART_BANK+bases[n],saved+end,sizes[n]);end+=sizes[n];}
}
static int icz_cave_bank_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)ram;*cell=0;
    if(background) {
        if(y<0x200 && x>=0x1880 && x<0x1C00)*cell=2;
        else if(y>=0x300)*cell=3;
    }
    return 1;
}
static void test_icz_first_cave_spatial_margins(void)
{
    static GVDP v;static uint8_t before[65536];uint32_t native[320]={0},out[796];
    for(unsigned event=4;event<=16;event+=4) {
        CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        write32(0xB000,0x1234);g_ram[0xF600]=12;g_ram[0xF711]=1;
        word(g_ram,0xFE10,0x500);word(g_ram,0x8000,128);word(g_ram,0x8002,64);
        word(g_ram,0x8008,0x8100);word(g_ram,0xEEC2,event);word(g_ram,0xEED2,0xFED2);
        word(g_ram,0xEE80,0x3930);word(g_ram,0xEE84,0x68C);word(g_ram,0xEE90,event==16?0x346:0xFE);
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
        v.vsram[0]=0x68C;v.vsram[1]=event==16?0x346:0xFE;
        v.cram[1]=0xE;v.cram[2]=0xEEE;v.cram[3]=0xE0;
        memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);memset(v.vram+96,0x33,32);
        for(unsigned n=0;n<4;++n){word(g_ram,0x9010+n*2,2);word(g_ram,0x9018+n*2,3);}
        for(unsigned cell=0;cell<64*32;++cell)word(v.vram,0xE000+cell*2,1);
        word(v.vram,0xF000,(unsigned)-0x3930);word(v.vram,0xF002,event==16?0xE8:(unsigned)-(0x3930-0x1D40));
        memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.camera_x=0x3930;s_build.camera_y=0x68C;publish_sprites();
        s3_video_set_world_cell(icz_cave_bank_cell);memcpy(before,g_ram,sizeof before);
        scanline(&v,0,native,320,out,796);
        for(int x=0;x<238;++x)CHECK(out[x]==0xFFFFFFFFu);
        for(int x=558;x<796;++x)CHECK(out[x]==0xFF00FF00u);
        /* The installed mixed native canvas remains authoritative. */
        if(event==8 || event==12)for(int x=238;x<558;++x)CHECK(out[x]==0xFFFF0000u);
        CHECK(!memcmp(before,g_ram,sizeof before));
        s3_video_set_world_cell(NULL);CHECK(configure("off"));
    }
}

static int icz_handoff_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)x;(void)y;
    *cell=background?(ram[0xFE11]?2:1):0;
    return 1;
}

static void test_icz_outgoing_cave_background(void)
{
    static GVDP v;
    uint32_t native[320]={0},out[796];
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    memset(&s_handoff,0,sizeof s_handoff);s_handoff_art.valid=0;
    write32(0xB000,0x1234);g_ram[0xF600]=12;g_ram[0xF711]=1;
    word(g_ram,0xFE10,0x500);word(g_ram,0x8000,216);word(g_ram,0x8002,56);
    word(g_ram,0x8008,0x8100);
    for(unsigned n=0;n<4;++n) {
        word(g_ram,0x9008+n*2,1);word(g_ram,0x9010+n*2,2);
    }
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xE;v.cram[2]=0xE0;
    memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);
    for(unsigned cell=0;cell<64*32;++cell)word(v.vram,0xE000+cell*2,2);
    s3_video_set_world_cell(icz_handoff_cell);
    const int cameras[]={0x68EE,0x690A,0x8A};
    const int events[]={16,20,8};
    for(unsigned i=0;i<3;++i) {
        int camera=cameras[i],y=i==2?0x36D:0x26D;
        word(g_ram,0xFE04,i+20);g_ram[0xFE11]=i==2;
        word(g_ram,0xEEC2,events[i]);word(g_ram,0xEE80,camera);word(g_ram,0xEE84,y);
        v.vsram[0]=(uint16_t)y;
        word(v.vram,0xF000,(unsigned)-camera);
        memset(&s_build,0,sizeof s_build);s_build.scene=1;
        s_build.camera_x=camera;s_build.camera_y=y;publish_sprites();
        if(i==2)memset(v.vram+32,0,32);
        scanline(&v,0,native,320,out,796);
        CHECK(s_handoff_art.valid && s_handoff_art.zone==5);
    }
    int seam=s_native_x-cameras[2];
    CHECK(seam>0 && seam<s_native_x);
    for(int x=0;x<796;++x)CHECK(out[x]==(x<seam?0xFFFF0000u:0xFF00FF00u));
    s_handoff_art.valid=0;memset(&s_handoff,0,sizeof s_handoff);
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
}

#ifdef SONIC3_STANDALONE
static void test_icz_cave_preview_owns_its_palette(void)
{
    static GVDP v;
    uint32_t native[320]={0},out[796];
    uint8_t saved[34];
    unsigned writes=S3_ART_BANK+0x3DED6u;
    memcpy(saved,g_rom+writes,sizeof saved);
    word(g_rom,writes,0x22FC);
    word(g_rom,writes+2,0x00E0);
    word(g_rom,writes+30,0x32BC);
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    write32(0xB000,0x1234);g_ram[0xF600]=12;g_ram[0xF711]=1;
    word(g_ram,0xFE10,0x500);word(g_ram,0x8000,128);word(g_ram,0x8002,64);
    word(g_ram,0x8008,0x8100);word(g_ram,0xEEC2,8);word(g_ram,0xEED2,0xFED2);
    word(g_ram,0xEE80,0x3960);word(g_ram,0xEE84,0x68C);word(g_ram,0xEE90,0xFE);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[17]=0x0EEE;v.cram[49]=0x000E;
    v.vsram[0]=0x68C;v.vsram[1]=0xFE;
    memset(v.vram+32,0x11,32);
    for(unsigned n=0;n<4;++n){word(g_ram,0x9010+n*2,0x6001);word(g_ram,0x9018+n*2,0x6001);}
    for(unsigned cell=0;cell<64*32;++cell)word(v.vram,0xE000+cell*2,0x6001);
    word(v.vram,0xF000,(unsigned)-0x3960);word(v.vram,0xF002,(unsigned)-(0x3960-0x1D40));
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.camera_x=0x3960;s_build.camera_y=0x68C;publish_sprites();
    s3_video_set_world_cell(icz_cave_bank_cell);
    scanline(&v,0,native,320,out,796);
    for(int x=0;x<558;++x)CHECK(out[x]==0xFFFF0000u);
    for(int x=558;x<796;++x)CHECK(out[x]==0xFF00FF00u);
    CHECK(v.cram[49]==0x000E);
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
    memcpy(g_rom+writes,saved,sizeof saved);
}
#endif
/* Each edge can divide an eight-pixel source run. A per-pixel oracle
 * independently decodes the original snow/cave pixel, so shortening a run
 * must retain its nibble phase, flips, and native-center ownership. */
static void test_icz_cave_partial_tile_edges(void)
{
    static GVDP v;static uint8_t before[65536],saved[4096];
    uint32_t native[320]={0},out[796];
    memcpy(saved,g_rom+S3_ART_BANK+0xB8580,sizeof saved);
    for(unsigned i=0;i<sizeof saved;++i)g_rom[S3_ART_BANK+0xB8580+i]=(uint8_t)((i*37+7)%251);
    for(unsigned event=8;event<=12;event+=4)for(unsigned bank=0;bank<2;++bank)
    for(unsigned shift=0;shift<8;++shift)for(unsigned sample=0;sample<3;++sample) {
        int camera=(bank?0x3A10:0x3930)+(int)shift,line=sample==0?0:sample==1?3:7;
        CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        write32(0xB000,0x1234);g_ram[0xF600]=12;g_ram[0xF711]=1;
        word(g_ram,0xFE10,0x500);word(g_ram,0x8000,128);word(g_ram,0x8002,64);
        word(g_ram,0x8008,0x8100);word(g_ram,0xEEC2,event);word(g_ram,0xEED2,0xFED2);
        word(g_ram,0xEE80,camera);word(g_ram,0xEE84,0x68C);word(g_ram,0xEE90,0xFE);
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.vsram[0]=0x68C;v.vsram[1]=0xFE;
        for(unsigned color=0;color<16;++color)v.cram[color]=(uint16_t)(((color&7)<<1)|((color>>3)<<5));
        memset(v.vram+32,0x11,32);
        for(unsigned row=0;row<8;++row){v.vram[64+row*4]=0x12;v.vram[65+row*4]=0x34;v.vram[66+row*4]=0x56;v.vram[67+row*4]=0x78;}
        unsigned snow=2u|((shift&1)?0x800u:0u),cave=0x10Eu|((sample&1)?0x1800u:0u);
        for(unsigned n=0;n<4;++n){word(g_ram,0x9010+n*2,snow);word(g_ram,0x9018+n*2,cave);}
        for(unsigned cell=0;cell<64*32;++cell)word(v.vram,0xE000+cell*2,1);
        word(v.vram,0xF000,(unsigned)-camera);word(v.vram,0xF002,(unsigned)-(camera-0x1D40));
        memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.camera_x=camera;s_build.camera_y=0x68C;publish_sprites();
        s3_video_set_world_cell(icz_cave_bank_cell);memcpy(before,g_ram,sizeof before);
        scanline(&v,0,native,320,out,796);if(line)scanline(&v,line,native,320,out,796);
        for(int x=0;x<796;++x) {
            int nx=x-238,wx=nx+camera;unsigned pixel=1;
            if(nx<0 || nx>=320) {
                int snow_pixel=wx<0x3940;
                int ix=snow_pixel?wx-0x1D40:nx+camera/2-0x1D80;
                int iy=snow_pixel?0x68C+line-0x460-0x12E:0x68C/2+line;
                uint16_t attr=world_attr(g_ram,ix,iy,1);GenesisTileRow oracle={0};
                gtile_row_begin(&oracle,v.vram,attr,ix,iy);
                if(!snow_pixel)icz_cave_art(attr,iy,camera,0x68C,&oracle);
                pixel=gtile_row_pixel(&oracle);
            }
            CHECK(out[x]==genesis_dac_cram_to_argb(v.cram[pixel],GENESIS_DAC_NORMAL));
        }
        CHECK(!memcmp(before,g_ram,sizeof before));s3_video_set_world_cell(NULL);CHECK(configure("off"));
    }
    memcpy(g_rom+S3_ART_BANK+0xB8580,saved,sizeof saved);
}
static void test_aiz_interpolated_background_source_rows(void)
{
    int saved_interpolating=s_interpolating;double saved_phase=s_interpolation_phase;
    interpolation_reset();s_ix_front=1;
    InterpSnapshot *p=ix_previous(),*c=ix_current();
    memset(p,0,sizeof *p);memset(c,0,sizeof *c);
    p->context.level=c->context.level=1;p->context.bg_event=c->context.bg_event=8;
    p->context.video.reg[11]=c->context.video.reg[11]=3;
    p->context.video.vsram[1]=456;c->context.video.vsram[1]=455;
    word(p->context.world,0xF646,0x504);word(c->context.world,0xF646,0x504);
    p->context.fg_y=0x38F;c->context.fg_y=0x38E;
    /* Consecutive native first-hill rows. The upper/middle boundary moves
     * from56 to57; screen-row blending invents a24px phase between layers. */
    for(int y=0;y<224;++y) {
        p->hs[y][0]=-100;c->hs[y][0]=-108;
        p->hs[y][1]=(int16_t)(y+456<0x200?-480:y+456<0x220?-432:-384);
        c->hs[y][1]=(int16_t)(y+455<0x200?-484:y+455<0x220?-435:-387);
    }
    int16_t previous[IX_LINES][2],current[IX_LINES][2];
    memcpy(previous,p->hs,sizeof previous);memcpy(current,c->hs,sizeof current);
    s_interpolating=1;
    for(unsigned phase=0;phase<=4;++phase) {
        s_interpolation_phase=phase/4.0;int by=interpolation_lerp(456,455,128);
        for(int y=0;y<224;++y) {
            int a=0,b=0,wy=y+by;
            presentation_scroll(y,&a,&b);
            int before=wy<0x200?-480:wy<0x220?-432:-384;
            int after=wy<0x200?-484:wy<0x220?-435:-387;
            CHECK(a==interpolation_lerp(-100,-108,128));
            CHECK(b==interpolation_lerp(before,after,128));
        }
    }
    CHECK(!memcmp(previous,p->hs,sizeof previous) && !memcmp(current,c->hs,sizeof current));
    /* A different act, water deformation or redraw is not the forest band. */
    s_interpolation_phase=.5;
    for(unsigned which=0;which<3;++which) {
        c->context.act=which==0;c->context.bg_event=which==1?4:8;
        c->context.fg_y=which==2?0x500:0x38E;
        int a=0,b=0;presentation_scroll(56,&a,&b);
        CHECK(b==interpolation_lerp(previous[56][1],current[56][1],128));
    }
    interpolation_reset();s_interpolating=saved_interpolating;s_interpolation_phase=saved_phase;
}
static void test_desert_snow_bounded_view(void)
{
    static GVDP v;static uint8_t before[65536];
    uint32_t native[320],out[796],narrow[320];
    /* ICZ source rows. The final row places the physical eye at the left
     * clamp. Only the combined game advances the wind accumulator. */
    static const int cameras[]={0,84,141,182,238};
#ifdef SONIC3_STANDALONE
    static const int snow[5][14]={
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {2,5,7,10,13,18,22,26,30,34,38,42,45,49},
        {4,8,13,17,22,30,37,44,50,57,63,70,77,83},
        {5,11,17,22,28,39,48,56,65,73,82,91,99,108},
        {7,14,22,29,37,52,63,74,85,96,107,119,130,141}
    };
#else
    static const int snow[5][14]={
        {0,0,0,0,0,0,1,3,8,14,23,34,47,62},
        {2,5,7,10,13,19,23,29,38,48,61,76,92,112},
        {4,8,13,17,22,31,38,47,58,71,87,104,124,145},
        {5,11,17,22,28,40,49,60,73,88,105,125,146,170},
        {7,14,22,29,37,52,64,77,93,111,131,153,177,203}
    };
#endif
    static const int ys[]={0,0x44,0x50,0x5B,0x68,0x80,0xD0,0xD2,
        0xD8,0xE0,0xF0,0x108,0x128,0x150};
    for(unsigned x=0;x<320;++x)native[x]=0xFF102030u+x;
    for(unsigned zone=0;zone<2;++zone) {
#ifdef SONIC3_STANDALONE
        if(!zone)continue;
#endif
        unsigned count=zone?14:7;
        for(unsigned band=0;band<count;++band)for(unsigned heat=0;heat<(zone?1u:2u);++heat) {
            int y=zone?ys[band]:band?0x110+(int)(band-1)*8:0;
            for(unsigned c=0;c<5;++c) {
                int camera=cameras[c];
                CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
                memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
                write32(0xB000,0x1234);g_ram[0xF600]=12;g_ram[0xF711]=1;
                word(g_ram,0xFE10,zone?0x500:0x800);word(g_ram,0x8000,64);
                word(g_ram,0x8002,4);word(g_ram,0x8008,0x8100);
                word(g_ram,0xEE80,camera);word(g_ram,0xEE90,y);write32(0xA81C,0x20800);
                v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
                v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.vsram[1]=(uint16_t)y;
                v.cram[2]=0xE;v.cram[3]=0xE0;
                memset(v.vram+64,0x22,32);memset(v.vram+96,0x33,32);
                for(unsigned n=0;n<4;++n){word(g_ram,0x9010+n*2,2);word(g_ram,0x9018+n*2,3);}
                for(unsigned cell=0;cell<64*32;++cell)word(v.vram,0xE000+cell*2,2+((cell%64>>1)&1));
                int native_scroll=zone?snow[c][band]:camera*(int)(4+band)/64;
                word(v.vram,0xF000,(unsigned)(-camera-(int)heat));
                word(v.vram,0xF002,(unsigned)-native_scroll);
                memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.camera_x=camera;publish_sprites();
                s3_video_set_world_cell(edge_parallax_cell);memcpy(before,g_ram,sizeof before);
                scanline(&v,0,native,320,out,796);
                int eye_scroll=zone?snow[4][band]:238*(int)(4+band)/64;
                CHECK(edge_parallax_scroll(-native_scroll,camera+(int)heat,camera,796,320,y,NULL)==-eye_scroll);
                for(int x=0;x<796;++x) {
                    unsigned source=(unsigned)(x-238+eye_scroll)&511u;
                    CHECK(out[x]==((source>>4)&1?0xFF00FF00u:0xFFFF0000u));
                }
                scanline(&v,0,native,320,narrow,320);
                CHECK(edge_parallax_scroll(-native_scroll,camera,camera,320,320,y,NULL)==-native_scroll);
                for(int x=0;x<320;++x) {
                    unsigned source=(unsigned)(x+native_scroll)&511u;
                    CHECK(narrow[x]==((source>>4)&1?0xFF00FF00u:0xFFFF0000u));
                }
                CHECK(!memcmp(before,g_ram,sizeof before));
                if(zone)CHECK(icz_intro_scroll(camera,y)==snow[c][band]);
                s3_video_set_world_cell(NULL);CHECK(configure("off"));
            }
        }
    }
    /* Authored wind is independent of the camera; it must keep moving. */
    memset(s_world_frame,0,sizeof s_world_frame);longword(s_world_frame,0xA81C,0x800);
#ifdef SONIC3_STANDALONE
    CHECK(icz_intro_scroll(238,0x150)==141);
    longword(s_world_frame,0xA81C,0x40800);
    CHECK(icz_intro_scroll(238,0x150)==141);
#else
    CHECK(icz_intro_scroll(238,0x150)==147);
    longword(s_world_frame,0xA81C,0x40800);
    CHECK(icz_intro_scroll(238,0x150)==259);
#endif
}
static void test_fbz_bounded_camera_and_wind(void)
{
#ifndef SONIC3_STANDALONE
    static GVDP v;static uint8_t before[65536];
    uint32_t native[320],out[796],private_reference[128];
    /* Six retained native rows: three outdoor left-clamp phases and three
     * indoor right-clamp phases. Expected eye phases are source-derived,
     * including the original fixed-point wind carry before truncation. */
    static const struct { int camera,scroll,by,outdoor,eye_scroll;uint32_t cloud; } samples[]={
        {19,138,24,1,200,0x10BC00},{99,163,23,1,202,0x110200},
        {163,183,23,1,204,0x114800},{11923,2235,651,0,2199,0x125200},
        {11929,2236,651,0,2199,0x125200},{11936,2238,651,0,2199,0x125200},
        /* Static native camera, eight authored wind updates: motion stays. */
        {19,142,24,1,203,0x112C00},
        /* An independent, nonmatching B phase must keep its own movement. */
        {19,146,24,1,146,0x10BC00}
    };
    for(unsigned x=0;x<320;++x)native[x]=0xFF102030u+x;
    for(unsigned n=0;n<sizeof samples/sizeof *samples;++n)for(unsigned event=0;event<=16;event+=4) {
        const int camera=samples[n].camera,by=samples[n].by;
        CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        write32(0xB000,0x1234);g_ram[0xF600]=12;g_ram[0xF711]=1;g_ram[0xFE10]=4;
        word(g_ram,0x8000,0x88);word(g_ram,0x8002,8);word(g_ram,0x8008,0x8100);
        word(g_ram,0xEE78,camera);word(g_ram,0xEE80,camera);
        word(g_ram,0xEE7C,samples[n].outdoor?0:0x540);
        word(g_ram,0xEE84,samples[n].outdoor?0:0x540);
        word(g_ram,0xEE90,by);word(g_ram,0xEED6,samples[n].outdoor?0xFF00:0);
        word(g_ram,0xEEDA,samples[n].outdoor?by-22:0);word(g_ram,0xEEC2,event);
        write32(0xA9FC,samples[n].cloud);
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
        v.vsram[0]=samples[n].outdoor?0:0x140;v.vsram[1]=(uint16_t)by;
        v.cram[2]=0xE;v.cram[3]=0xE0;
        memset(v.vram+64,0x22,32);memset(v.vram+96,0x33,32);
        for(unsigned i=0;i<4;++i){word(g_ram,0x9010+i*2,2);word(g_ram,0x9018+i*2,3);}
        for(unsigned cell=0;cell<64*32;++cell)word(v.vram,0xE000+cell*2,2+((cell%64>>1)&1));
        word(v.vram,0xF000,(uint16_t)-camera);word(v.vram,0xF002,(uint16_t)-samples[n].scroll);
        memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.camera_x=camera;publish_sprites();
        s3_video_set_world_cell(edge_parallax_cell);memcpy(before,g_ram,sizeof before);
        scanline(&v,0,native,320,out,796);
        for(int x=0;x<796;++x) {
            int source=(x-238+samples[n].eye_scroll)&511;
            CHECK(out[x]==((source>>4)&1?0xFF00FF00u:0xFFFF0000u));
        }
        CHECK(s_left==(samples[n].outdoor?0:0x3000-796));
        /* A native-width render retains its installed B phase. The direct
         * reconstruction adapter need not copy an arbitrary supplied row. */
        CHECK(edge_parallax_scroll(-samples[n].scroll,camera,0,320,320,by,NULL)==-samples[n].scroll);
        CHECK(!memcmp(before,g_ram,sizeof before));
        s3_video_set_world_cell(NULL);CHECK(configure("off"));
    }
    /* The extra entrance bank uses the same fixed physical eye. Its
     * machinery cannot drift as the native camera moves inside that view. */
    for(unsigned n=0;n<4;++n) {
        static const int cameras[]={0,145,223,238};int camera=cameras[n];
        CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        write32(0xB000,0x1234);g_ram[0xF600]=12;g_ram[0xF711]=1;g_ram[0xFE10]=4;
        word(g_ram,0x8000,0x88);word(g_ram,0x8002,8);word(g_ram,0x8008,0x8100);
        word(g_ram,0xEE78,camera);word(g_ram,0xEE80,camera);word(g_ram,0xEE7C,0x700);word(g_ram,0xEE84,0x700);
        word(g_ram,0xEE90,22);word(g_ram,0xEED6,0xFF00);write32(0xA9FC,0xE00);
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.vsram[0]=0x300;v.vsram[1]=22;
        v.cram[2]=0xE;v.cram[3]=0xE0;memset(v.vram+64,0x22,32);memset(v.vram+96,0x33,32);
        for(unsigned i=0;i<4;++i){word(g_ram,0x9010+i*2,2);word(g_ram,0x9018+i*2,3);}
        for(unsigned cell=0;cell<64*32;++cell)word(v.vram,0xE000+cell*2,2+((cell%64>>1)&1));
        word(v.vram,0xF000,(uint16_t)-camera);word(v.vram,0xF002,(uint16_t)-(camera*9/32));
        memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.camera_x=camera;publish_sprites();
        s3_video_set_world_cell(edge_parallax_cell);scanline(&v,0,native,320,out,796);
        if(!n)memcpy(private_reference,out+640,sizeof private_reference);
        else CHECK(!memcmp(private_reference,out+640,sizeof private_reference));
        s3_video_set_world_cell(NULL);CHECK(configure("off"));
    }
#endif
}

static int restored_test_x,restored_test_pixels,restored_test_camera,restored_test_world_shift;
static int restored_test_background(const uint8_t *ram,int x,int y,int sx,int sy,int presentation_camera_x,
                                    uint16_t *attr,uint8_t *pixel,uint16_t *color)
{
    (void)ram;(void)y;(void)sy;
    if(!attr || !pixel)return 1;
    CHECK(sx==restored_test_x+restored_test_pixels++ && x==sx+restored_test_world_shift);
    CHECK(presentation_camera_x==restored_test_camera);
    *attr=0;*pixel=1;*color=0xFFFF;return 1;
}
static void test_restored_background_edges_and_reload(void)
{
    static GVDP v;uint32_t native[320]={0},out[796];
    CHECK(configure("off"));CHECK(configure("fit"));
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    write32(0xB000,0x1234);g_ram[0xF600]=12;g_ram[0xF711]=1;
    word(g_ram,0x8000,64);word(g_ram,0x8008,0x8100);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=v.cram[17]=0xEEE;
    memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
    s3_video_set_world_cell(cd_edge_cell);
    s3_video_set_background_override(restored_test_background);
    /* Artwork alone still composes a 320px canvas, without activating a
     * different object loader or changing cartridge range-test registers. */
    CHECK(configure("off"));s_loader_active=0;
    CHECK(enabled() && width(640,448,320,224)==320 && s3_video_main_cpu_divisor()==1);
    uint8_t native_ram[65536];memcpy(native_ram,g_ram,sizeof native_ram);
    g_cpu.D[0]=0x12345678;g_cpu.A[1]=0x111111;g_cpu.A[2]=0x222222;g_cpu.A[4]=0x444444;
    CHECK(!s3_video_hook(S3_LOAD_UPDATE));
    s3_video_hook(S3_RING_RANGE);s3_video_hook(S3_RING_STATUS);s3_video_hook(S3_SWING_PLATFORM_CULL);
    CHECK(!s_loader_active && !memcmp(native_ram,g_ram,sizeof native_ram));
    CHECK(g_cpu.D[0]==0x12345678 && g_cpu.A[1]==0x111111 && g_cpu.A[2]==0x222222 && g_cpu.A[4]==0x444444);
    CHECK(configure("fit"));
    memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
    const unsigned zones[]={0x100,0x400,0x401};
    const int widths[]={320,398,523,796},cameras[]={0,8,31,39,56,160};
    for(unsigned z=0;z<3;z++)for(unsigned w=0;w<4;w++)for(unsigned c=0;c<6;c++) {
        int canvas=widths[w],camera=cameras[c];
        word(g_ram,0xFE10,zones[z]);word(g_ram,0xEE80,camera);
        word(v.vram,0xF000,(unsigned)-camera);
        restored_test_x=-(canvas-320)/2;restored_test_pixels=0;
        restored_test_camera=view_left(camera,canvas)+(canvas-320)/2;
        restored_test_world_shift=0;
#ifndef SONIC3_STANDALONE
        /* With native B held at zero, only camera0 matches FBZ1's indoor
         * half-speed identity. Screen offset and world phase are distinct. */
        if(zones[z]==0x400 && !camera)restored_test_world_shift=((canvas-320)/2)/2;
#endif
        scanline(&v,0,native,320,out,canvas);
        CHECK(restored_test_pixels==canvas && s_native_x==camera-view_left(camera,canvas));
    }
    s3_video_set_background_override(NULL);
    /* The completed black fade still has a ready outgoing HUD. Character
     * colors then reload while stage RAM/palettes remain uninitialized. */
    g_ram[0xF600]=0x8C;memset(v.cram,0,sizeof v.cram);
    scanline(&v,0,native,320,out,398);
    g_ram[0xF711]=0;v.cram[1]=0xEEE;
    scanline(&v,0,native,320,out,398);CHECK(!s_frame_level && !s_world_frame[0xF711]);
    CHECK(restored_art_color(0xECA,&v)==0);
    g_ram[0xF711]=1;v.cram[17]=0xEEE;
    scanline(&v,0,native,320,out,398);CHECK(s_frame_level);
    CHECK(restored_art_color(0xECA,&v)==0xECA);
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
}
static int panorama_source_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)ram;(void)y;
    *cell=background?(x>=0 && x<512?1:2):0;return 1;
}
static void test_hcz2_panorama_scroll(void)
{
    static const unsigned lengths[]={8,8,0x90,0x10,8,0x30,0x18,8,8,0xA8,
        0x30,0x18,8,8,0xA8,0x30,0x18,8,8,0xB0,0x10,8,0x7FFF};
    static const uint8_t index[]={3,10,20,30,44,2,12,22,32,5,0,8,14,24,34,42,
        3,2,16,26,36,1,18,28,1,6,40,1,4,38,255};
    unsigned at=S3_ART_BANK+0x3C7D2u;uint8_t previous[80];
    memcpy(previous,g_rom+at,sizeof previous);
    for(unsigned n=0;n<23;n++)word(g_rom,at+n*2,lengths[n]);
    memcpy(g_rom+at+46,index,sizeof index);
    int old_x=s_frame_fg_x,old_y=s_frame_fg_y;
    uint8_t old_shake[2]={s_world_frame[0xEECE],s_world_frame[0xEECF]};
    s_frame_fg_x=0xC76;s_frame_fg_y=0x60C;
    s_world_frame[0xEECE]=s_world_frame[0xEECF]=0;
    const int lines[]={0,52,53,100,101,124,125,132,133,140,141};
    const int factors[]={4,4,8,8,7,7,6,6,5,5,4};
    for(unsigned n=0;n<sizeof lines/sizeof *lines;n++){
        int x,y;CHECK(hcz2_panorama_position(lines[n],&x,&y));
        CHECK(x==0xC76*factors[n]/16 && y==0x183+lines[n]);
    }
    s_world_frame[0xEECF]=2;
    int x,y;CHECK(hcz2_panorama_position(0,&x,&y));
#ifdef SONIC3_STANDALONE
    CHECK(y==0x183);
#else
    CHECK(y==0x184);
#endif
    memcpy(g_rom+at,previous,sizeof previous);
    s_frame_fg_x=old_x;s_frame_fg_y=old_y;
    s_world_frame[0xEECE]=old_shake[0];s_world_frame[0xEECF]=old_shake[1];
}
static void test_hcz2_panorama_art(void)
{
    /* Native C58 scroll gives phases26/21/53. These source rows are the
     * checked normal driver's circular-strip selections, including wrap
     * and vertical flip, while the early VRAM bank still contains old art. */
    static const struct {unsigned attr,address;} cases[]={
        {0x2D2,0xA8900},{0x2D6,0xA8E60},{0x2DE,0xA9EA0},
        {0x2EE,0xABA20},{0x2D5,0xA88E0},{0x12D2,0xA891C}};
    int previous=s_frame_fg_x;s_frame_fg_x=0xC58;
    for(unsigned n=0;n<sizeof cases/sizeof *cases;n++){
        unsigned at=S3_ART_BANK+cases[n].address;uint8_t old[4];
        memcpy(old,g_rom+at,4);word(g_rom,at,0x1234);word(g_rom,at+2,0x5678);
        GenesisTileRow row={0};row.bits=0xAABBCCDD;
        hcz2_panorama_art(cases[n].attr,0,&row);CHECK(row.bits==0x12345678);
        memcpy(g_rom+at,old,4);
    }
    GenesisTileRow row={0};row.bits=0xAABBCCDD;
    hcz2_panorama_art(0x2D1,0,&row);CHECK(row.bits==0xAABBCCDD);
    hcz2_panorama_art(0x31E,0,&row);CHECK(row.bits==0xAABBCCDD);
    s_frame_fg_x=previous;
}
static void test_streamed_background_sources(void)
{
    static GVDP v;uint32_t native[320]={0},out[796];uint8_t before[65536];
    const struct { unsigned zone,event,bank,source; } cases[]={
        {0x001,12,0,2},{0x001,16,0,1},{0x001,20,0,2},
        {0x101,4,0,0},{0x101,8,0,1},{0x101,12,0,1},{0x101,16,0,2},
        {0x201,4,0,2},{0x201,4,12,2},{0x201,4,4,0},{0x201,4,8,0},
        {0x201,8,0,1},{0x201,8,8,0},
        {0x500,0,0,1},{0x500,4,0,0},{0x500,8,0,1},
        {0x500,16,0,0},{0x501,4,0,1},
        {0x601,0,0,1},{0x601,4,0,1},{0x601,8,0,1},
        {0x601,12,0,1},{0x601,16,0,1},{0x601,20,0,1}
    };
    for(unsigned n=0;n<sizeof cases/sizeof *cases;++n) {
        CHECK(configure("off"));CHECK(configure("32:9"));
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        g_ram[0xF600]=12;word(g_ram,0xFE10,cases[n].zone);write32(0xB000,0x1234);
        word(g_ram,0x8000,64);word(g_ram,0x8002,20);word(g_ram,0x8008,0x8100);
        word(g_ram,0xEEC2,cases[n].event);word(g_ram,0xEED2,cases[n].bank);word(g_ram,0xEE80,0x1500);
        word(g_ram,0xEECA,0xFFFF);
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
        v.cram[1]=0xE;v.cram[2]=0xE0;v.cram[3]=0xE00;
        memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);memset(v.vram+96,0x33,32);
        for(unsigned i=0;i<4;++i){word(g_ram,0x9008+i*2,1);word(g_ram,0x9010+i*2,2);}
        word(v.vram,0xF000,(unsigned)-0x1500);word(v.vram,0xF002,(unsigned)-0x500);
        for(unsigned i=0;i<64*32;++i)word(v.vram,0xE000+i*2,i&1?3:1);
        memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
        s3_video_set_world_cell(panorama_source_cell);memcpy(before,g_ram,sizeof before);
        scanline(&v,0,native,320,out,796);
        for(int x=0;x<796;++x) {
            int nx=x-s_native_x;
            uint32_t expected=cases[n].source==0?0xFF00FF00u:cases[n].source==2?0xFFFF0000u:
                ((unsigned)(nx+0x500)&8?0xFF0000FFu:0xFFFF0000u);
            if(out[x]!=expected)fprintf(stderr,"zone=%04X event=%u bank=%u x=%d nx=%d color=%08X expected=%08X\n",cases[n].zone,cases[n].event,cases[n].bank,x,nx,out[x],expected);
            CHECK(out[x]==expected);
        }
        CHECK(!memcmp(before,g_ram,sizeof before));
        s3_video_set_world_cell(NULL);
    }
    CHECK(configure("off"));
}
static void test_icz_partial_background_rows(void)
{
    static GVDP v;uint32_t native[320]={0},out[796];uint8_t before[65536];
    const struct { unsigned event,y,pending,remaining,world; } cases[]={
        {8,0xD0,0x2C0,13,0},{8,0x20,0x2C0,13,1},
        {12,0xD0,0x2C0,13,1},{12,0x20,0x2C0,13,1},
        {8,0xE0,0x2E0,15,1},{12,0xE0,0x2E0,15,1},
        {8,0x20,0x1F0,0,0},{8,0xF0,0x1F0,0,1},
        {12,0x20,0x1F0,0,1},{12,0xF0,0x1F0,0,1}
    };
    for(unsigned zone=0;zone<2;++zone)for(unsigned n=0;n<sizeof cases/sizeof *cases;++n) {
        if(zone && cases[n].event!=8)continue;
        CHECK(configure("off"));CHECK(configure("32:9"));
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        g_ram[0xF600]=12;word(g_ram,0xFE10,zone?0x101:0x500);write32(0xB000,0x1234);
        word(g_ram,0x8000,64);word(g_ram,0x8002,20);word(g_ram,0x8008,0x8100);
        word(g_ram,0xEEC2,cases[n].event);word(g_ram,0xEE80,0x1500);
        word(g_ram,0xEEC8,cases[n].pending);word(g_ram,0xEECA,cases[n].remaining);
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.vsram[1]=cases[n].y;
        v.cram[1]=0xE;v.cram[2]=0xE0;v.cram[3]=0xE00;
        memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);memset(v.vram+96,0x33,32);
        for(unsigned i=0;i<4;++i){word(g_ram,0x9008+i*2,1);word(g_ram,0x9010+i*2,2);}
        word(v.vram,0xF000,(unsigned)-0x1500);word(v.vram,0xF002,(unsigned)-0x500);
        for(unsigned i=0;i<64*32;++i)word(v.vram,0xE000+i*2,i&1?3:1);
        memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
        s3_video_set_world_cell(panorama_source_cell);memcpy(before,g_ram,sizeof before);
        scanline(&v,0,native,320,out,796);
        for(int x=0;x<796;++x) {
            int nx=x-s_native_x;
            uint32_t canvas=((unsigned)(nx+0x500)&8)?0xFF0000FFu:0xFFFF0000u;
            uint32_t expected=cases[n].world && (nx<0 || nx>=320)?0xFF00FF00u:canvas;
            CHECK(out[x]==expected);
        }
        CHECK(!memcmp(before,g_ram,sizeof before));s3_video_set_world_cell(NULL);
    }
    CHECK(configure("off"));
}
static void test_icz_outdoor_snow_edge(void)
{
    static GVDP v;uint32_t native[320]={0},out[796];uint8_t before[65536];
    /* Do not turn empty sky before the bank into a rectangular snow wall.
     * Once the native left edge is within snow, retain its outer fill. */
    const unsigned cases[][6]={{0x500,0,0x300,0,0,0},{0x500,0,0x440,1,0,0},
        {0x500,0,0x440,1,6,0},{0x500,0,0x440,1,6,1},
        {0x500,4,0x300,0,0,0},{0x501,0,0x300,0,0,0},{0x100,0,0x300,0,0,0}};
    for(unsigned n=0;n<sizeof cases/sizeof *cases;++n) {
        CHECK(configure("off"));CHECK(configure("32:9"));presentation_reset();
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);s3_video_set_world_cell(NULL);
        g_ram[0xF600]=12;word(g_ram,0xFE10,cases[n][0]);write32(0xB000,0x1234);
        word(g_ram,0x8000,64);word(g_ram,0x8002,4);word(g_ram,0x8008,0x8100);
        word(g_ram,0x800A,0x8120);word(g_ram,0xEEAE,0x3C);
        word(g_ram,0xEE80,cases[n][2]);word(g_ram,0xEEC2,cases[n][1]);g_ram[0x8108]=1;
        if(cases[n][4])g_ram[0x8100+cases[n][4]]=1;
        for(unsigned i=0;i<64;++i)word(g_ram,128+i*2,1);
        for(unsigned i=0;i<4;++i)word(g_ram,0x9008+i*2,0x4002);
        if(cases[n][5]) {
            /* A decorative block at the camera must not open a gap at
             * the flat bank edge several tiles behind it. */
            word(g_ram,128+8,2);
            for(unsigned i=0;i<4;++i)word(g_ram,0x9010+i*2,0x4150);
            memset(v.vram+0x150*32,0x11,32);
        }
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.cram[33]=0xEEE;
        memset(v.vram+64,0x11,32);word(v.vram,0xF000,(unsigned)-cases[n][2]);
        memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
        memcpy(before,g_ram,sizeof before);scanline(&v,0,native,320,out,796);
        for(int x=0;x<796;++x) {
            int nx=x-s_native_x,wx=nx+(int)cases[n][2];
            int snow=(wx>=0x400 && wx<0x480) ||
                (cases[n][4] && wx>=0x300 && wx<0x380) ||
                (cases[n][3] && nx<0 && wx>=(cases[n][4]?0x380:0));
            CHECK(out[x]==(snow?0xFFFFFFFFu:0xFF000000u));
        }
        CHECK(!memcmp(before,g_ram,sizeof before));
    }
    CHECK(configure("off"));
}
static int ending_cinematic_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{(void)ram;(void)x;(void)y;*cell=background?2:1;return 1;}
static int lbz_preview_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)y;
    *cell=ram==s_lbz_preview.world?(background?3:(x&8)?0:2):background?3:x>=0x4000?0:1;
    return 1;
}
static void test_lbz_incoming_margin(void)
{
    static GVDP v;uint32_t native[320]={0},out[796];uint8_t before[65536];
    const unsigned cases[][3]={{0x600,0x3D70,0},{0x600,0x3EA0,0},
        {0x601,0x4A0,4},{0x601,0x4A0,8},{0x601,0,4}};
    for(unsigned n=0;n<sizeof cases/sizeof *cases;++n) {
        CHECK(configure("off"));CHECK(configure("32:9"));presentation_reset();
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);memset(&s_lbz_preview,0,sizeof s_lbz_preview);
        test_private_planes=test_atlas_enabled=test_time_private_palette=0;
        s_lbz_preview.attempted=s_lbz_preview.ready=1;
        s_lbz_preview.colors[2]=0xE0;s_lbz_preview.colors[35]=0xEE0;
        memset(s_lbz_preview.video.vram+64,0x22,32);memset(s_lbz_preview.video.vram+96,0x33,32);
        for(unsigned i=0;i<4;++i){
            word(g_ram,0x9008+i*2,1);word(g_ram,0x9018+i*2,3);
            word(s_lbz_preview.world,0x9010+i*2,0x2002);
            word(s_lbz_preview.world,0x9018+i*2,0x6003);
        }
        g_ram[0xF600]=12;word(g_ram,0xFE10,cases[n][0]);write32(0xB000,0x1234);
        word(g_ram,0x8000,160);word(g_ram,0x8002,4);word(g_ram,0x8008,0x8100);
        word(g_ram,0x800A,0x8120);word(g_ram,0xEEAE,0x7C);
        word(g_ram,0xEE80,cases[n][1]);word(g_ram,0xEE84,0x148);
        word(g_ram,0xEEC2,cases[n][2]);
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.vsram[0]=0x148;
        v.cram[1]=0xE;v.cram[3]=0xE00;v.cram[33]=0xEEE;
        memset(v.vram+32,0x11,32);memset(v.vram+96,0x33,32);
        word(v.vram,0xF000,(unsigned)-cases[n][1]);
        memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.camera_x=cases[n][1];s_build.camera_y=0x148;
        s_visible_count=0;publish_sprites();s3_video_set_world_cell(lbz_preview_cell);
        memcpy(before,g_ram,sizeof before);scanline(&v,0,native,320,out,796);
        for(int x=0;x<796;++x) {
            int nx=x-s_native_x,wx=nx+(int)cases[n][1];
            uint32_t expected=wx<0x4000?0xFFFF0000u:0xFF0000FFu;
            int rebased=wx+(cases[n][0]==0x601?0x3A00:0);
            if((cases[n][0]==0x600 || cases[n][2]<=4) &&
               cases[n][1]+(cases[n][0]==0x601?0x3A00:0)>=0x3D80 && nx>=320 && rebased>=0x3FE0)
                expected=(rebased&8)?0xFF00FFFFu:0xFF00FF00u;
            if(out[x]!=expected)fprintf(stderr,"LBZ preview case%u x%d nx%d wx%X: %08X expected %08X\n",n,x,nx,wx,out[x],expected);
            CHECK(out[x]==expected);
        }
        CHECK(!memcmp(before,g_ram,sizeof before));s3_video_set_world_cell(NULL);
    }
    /* A future girder begins at the arena edge. Its visual preview must
     * respect both the native viewport and existing foreground priority. */
    unsigned map=S3_ART_BANK+0x2B3AA;
    word(g_rom,map+0x17*2,0x40);word(g_rom,map+0x40,1);
    memset(g_rom+map+0x42,0,6);word(g_rom,map+0x46,0xFFF0);
    memset(v.vram+0x433*32,0x11,32);
    uint32_t pal[64]={0};uint8_t priority[796]={0};pal[17]=0xFF123456;
    memset(out,0,sizeof out);priority[560]=1;priority[561]=2;
    lbz_preview_sprites(&v,0x1C0-0x148,out,796,238,0x3EA0,0x148,pal,priority);
    CHECK(out[558]==pal[17] && out[559]==pal[17]);
    CHECK(!out[557] && !out[560] && !out[561] && out[562]==pal[17] && !out[566]);
    memset(out,0,sizeof out);memset(priority,0,sizeof priority);
    lbz_preview_sprites(&v,0x1C0-0x148,out,796,238,0x3F00,0x148,pal,priority);
    for(unsigned x=0;x<796;++x)CHECK(!out[x]);
    memset(g_rom+map+0x17*2,0,2);memset(g_rom+map+0x40,0,8);
    memset(&s_lbz_preview,0,sizeof s_lbz_preview);CHECK(configure("off"));
}
static int lbz_rocket_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{(void)x;(void)y;*cell=background?0:(ram==s_lbz_rocket.world || ram==s_lbz_preview.world)?2:1;return 1;}
static void test_lbz_rocket_margin(void)
{
    static GVDP v;uint32_t native[320]={0},out[796];uint8_t before[65536];
    for(unsigned event=8;event<=12;event+=4) {
        CHECK(configure("off"));CHECK(configure("32:9"));presentation_reset();
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);memset(&s_lbz_rocket,0,sizeof s_lbz_rocket);
        s_lbz_rocket.attempted=s_lbz_rocket.ready=1;
        for(unsigned i=0;i<4;++i){word(g_ram,0x9008+i*2,1);word(s_lbz_rocket.world,0x9010+i*2,2);}
        memset(v.vram+32,0x11,32);memset(s_lbz_rocket.video.vram+64,0x22,32);
        g_ram[0xF600]=12;word(g_ram,0xFE10,0x601);write32(0xB000,0x1234);
        word(g_ram,0x8000,154);word(g_ram,0x8002,4);word(g_ram,0x8008,0x8100);
        word(g_ram,0x800A,0x8120);word(g_ram,0xEEAE,0x7C);
        word(g_ram,0xEE80,0x3B00);word(g_ram,0xEE84,0x5A0);word(g_ram,0xEEC2,event);
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.vsram[0]=0x5A0;
        v.cram[1]=0xE;v.cram[2]=0xE0;word(v.vram,0xF000,(unsigned)-0x3B00);
        memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.camera_x=0x3B00;s_build.camera_y=0x5A0;
        s_visible_count=0;publish_sprites();s3_video_set_world_cell(lbz_rocket_cell);
        memcpy(before,g_ram,sizeof before);scanline(&v,0,native,320,out,796);
        for(int x=0;x<796;++x)CHECK(out[x]==(event==8 && x>=s_native_x+320?0xFF00FF00u:0xFFFF0000u));
        CHECK(!memcmp(before,g_ram,sizeof before));s3_video_set_world_cell(NULL);
    }
    /* The native rocket reload has replaced stage chunks/patterns, while
     * the final outgoing platform is still in the physical left margin.
     * Original stage ownership must survive there, with no guest writes
     * and no replacement inside the native viewport. */
    CHECK(configure("off"));CHECK(configure("32:9"));presentation_reset();
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);memset(&s_lbz_preview,0,sizeof s_lbz_preview);
    s_lbz_preview.attempted=s_lbz_preview.ready=1;
    for(unsigned i=0;i<4;++i){word(g_ram,0x9008+i*2,1);word(s_lbz_preview.world,0x9010+i*2,2);}
    memset(v.vram+32,0x11,32);memset(s_lbz_preview.video.vram+64,0x22,32);
    g_ram[0xF600]=12;word(g_ram,0xFE10,0x601);write32(0xB000,0x1234);
    word(g_ram,0x8000,154);word(g_ram,0x8002,4);word(g_ram,0xEEAE,0x7C);
    word(g_ram,0x8008,0x8100);word(g_ram,0x800A,0x8120);
    word(g_ram,0xEE80,0x3C00);word(g_ram,0xEE84,0x5A0);word(g_ram,0xEEC2,8);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.vsram[0]=0x5A0;
    v.cram[1]=0xE;v.cram[2]=0xE0;word(v.vram,0xF000,(unsigned)-0x3C00);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.camera_x=0x3C00;s_build.camera_y=0x5A0;
    s_visible_count=0;publish_sprites();s3_video_set_world_cell(lbz_rocket_cell);
    memcpy(before,g_ram,sizeof before);scanline(&v,0,native,320,out,796);
    for(int x=0;x<796;++x) {
        uint32_t expected=x<s_native_x?0xFF00FF00u:x<s_native_x+320?0xFFFF0000u:0xFF00FF00u;
        if(out[x]!=expected)fprintf(stderr,"LBZ outgoing x%d native%d color%08X expected%08X\n",x,s_native_x,out[x],expected);
        CHECK(out[x]==expected);
    }
    CHECK(!memcmp(before,g_ram,sizeof before));s3_video_set_world_cell(NULL);
    memset(&s_lbz_preview,0,sizeof s_lbz_preview);
    /* Pillars keep their authored art in the margins while the same VRAM
     * reservation still contains the preceding object's pixels. */
#ifdef SONIC3_STANDALONE
    CHECK(native_art_owner(0x4545E)==SPRITE_LBZ_PILLAR);
#else
    CHECK(native_art_owner(0x62AFC)==SPRITE_LBZ_PILLAR);
#endif
    SceneFrame scene={0};scene.scene=1;scene.count=1;
    scene.sprites[0]=(SceneSprite){330,0,0x5A0,0,0,256,SPRITE_LBZ_PILLAR<<8};
    s_display=&scene;s_frame_level=1;s_camera=s_camera_y=0;
    uint32_t pal[64]={0};pal[1]=0xFFFF0000;pal[2]=0xFF00FF00;
    memset(v.vram+0x5A0*32,0x11,32);memset(s_lbz_rocket.video.vram+0x5A0*32,0x22,32);
    memset(out,0,sizeof out);memset(s_priority,0,796);draw_scene_sprites(&v,0,out,796,238,pal);
    CHECK(out[568]==pal[2]);scene.sprites[0].x=30;
    memset(out,0,sizeof out);memset(s_priority,0,796);draw_scene_sprites(&v,0,out,796,238,pal);CHECK(out[268]==pal[1]);
    s_display=NULL;memset(&s_lbz_rocket,0,sizeof s_lbz_rocket);CHECK(configure("off"));
}
static int rocket_motion_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{(void)ram;(void)x;*cell=background?0:(y&16)?2:1;return 1;}
static void test_lbz_waiting_actors(void)
{
    static SceneFrame scene;static uint8_t before[65536];
    uint32_t out[796],pal[64]={0};memset(g_ram,0,sizeof g_ram);memset(&scene,0,sizeof scene);
    scene.scene=1;scene.world_tag=0x602;scene.camera_x=0x3A20;
    g_ram[0xF600]=12;word(g_ram,0xFE10,0x601);
    write32(0xB128,S3_LBZ_END_BOSS);g_ram[0xB12D]=2;
    /* Actual camera $3A20 / stable dispatcher / routine2 still precedes
     * the running actor's first published pieces. Allocation alone does
     * not retire either waiting pose. The initial range-check entry also
     * remains eligible if its publication reaches the boundary first. */
    CHECK(lbz_waiting_needed(g_ram,&scene)==3);
    write32(0xB128,S3_LBZ_END_BOSS - 10u);g_ram[0xB12D]=0;
    CHECK(lbz_waiting_needed(g_ram,&scene)==3);
    write32(0xB128,S3_LBZ_END_BOSS);g_ram[0xB12D]=2;
    scene.count=1;scene.sprites[0].slot=2;scene.code[2]=S3_LBZ_EMPTY_SHIP;
    CHECK(lbz_waiting_needed(g_ram,&scene)==2);
    scene.count=2;scene.sprites[1].slot=3;scene.code[3]=S3_LBZ_RUN;
    CHECK(!lbz_waiting_needed(g_ram,&scene));
    scene.count=0;g_ram[0xB12D]=6;CHECK(!lbz_waiting_needed(g_ram,&scene));
    g_ram[0xB12D]=2;g_ram[0xB038]=2;CHECK(!lbz_waiting_needed(g_ram,&scene));
    g_ram[0xB038]=0;g_ram[0xB02E]=0x83;CHECK(!lbz_waiting_needed(g_ram,&scene));
    g_ram[0xB02E]=0;scene.world_tag=0x601;CHECK(!lbz_waiting_needed(g_ram,&scene));
    scene.world_tag=0x602;s_display=&scene;s_frame_level=1;s_frame_zone=6;s_frame_act=1;
    s_camera=0x3A20;s_camera_y=0x5A0;
    for(unsigned actor=0;actor<2;++actor) {
        unsigned map=S3_ART_BANK+(actor?0x1601CAu:0x160058u),frame=actor?0:10;
        word(g_rom,map+frame*2,64);word(g_rom,map+64,1);
        word(g_rom,map+66,0);word(g_rom,map+68,0);word(g_rom,map+70,0);
        s_lbz_waiting_art[actor].attempted=s_lbz_waiting_art[actor].ready=1;
        memset(s_lbz_waiting_art[actor].pixels,0x11,sizeof s_lbz_waiting_art[actor].pixels);
    }
    pal[1]=0xFF123456;memcpy(before,g_ram,sizeof before);memcpy(s_world_frame,g_ram,sizeof g_ram);
    memset(out,0,sizeof out);memset(s_priority,0,796);
    lbz_waiting_scanline(0x40,out,796,238,pal);
    CHECK(out[238+S3_LBZ_RUN_X-0x3A20]==pal[1]);
    for(int x=238;x<558;++x)CHECK(!out[x]);
    memset(out,0,sizeof out);memset(s_priority,0,796);
    lbz_waiting_scanline(0xB4,out,796,238,pal);
    CHECK(out[238 + 0x3BDE - 0x3A20 - 8]==pal[1]);
    CHECK(!memcmp(before,g_ram,sizeof before));
    memset(out,0,sizeof out);lbz_waiting_scanline(0x40,out,320,0,pal);
    for(unsigned x=0;x<320;++x)CHECK(!out[x]);
    memset(s_lbz_waiting_art,0,sizeof s_lbz_waiting_art);s_display=NULL;
}
static void test_rocket_motion(void)
{
    static GVDP v;uint32_t native[320]={0},out[796],paused[796];uint8_t before[65536];
    CHECK(configure("off"));CHECK(configure("32:9"));presentation_reset();
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);memset(&s_rocket_motion,0,sizeof s_rocket_motion);
    g_ram[0xF600]=12;word(g_ram,0xFE10,0x601);word(g_ram,0xEEC2,12);
    write32(0xB000,0x1234);g_ram[0xB005]=2;g_ram[0xB02E]=0x83;
    /* Events_bg begins at EED2 with a word-sized ship pointer. The two
     * original long accumulators follow it, at +2 and +6. */
    word(g_ram,0xEED2,0xB29A);longword(g_ram,0xEED4,0x00DB4200);longword(g_ram,0xEED8,0x01217E00);
    CHECK(rocket_clock(g_ram)==0x01FCC000);
    longword(g_ram,0xEED4,0);longword(g_ram,0xEED8,0x01200000);
    word(g_ram,0xEE80,0x4390);word(g_ram,0xEE84,0x668);
    s3_video_vblank();CHECK(!s_rocket_motion.phase);
    g_ram[0xB02E]=0;memcpy(before,g_ram,sizeof before);s3_video_vblank();
    CHECK(s_rocket_motion.phase==1 && s_rocket_motion.origin==0x01200000);
    CHECK(!memcmp(before,g_ram,sizeof before));
    word(g_ram,0x8000,154);word(g_ram,0x8002,4);word(g_ram,0x8008,0x8100);
    word(g_ram,0x800A,0x8120);word(g_ram,0xEEAE,0x7C);
    for(unsigned i=0;i<4;++i){word(g_ram,0x9008+i*2,1);word(g_ram,0x9010+i*2,2);}
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.vsram[0]=0x668;
    v.cram[1]=0xE;v.cram[2]=0xE0;word(v.vram,0xF000,(unsigned)-0x4390);
    memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.camera_x=0x4390;s_build.camera_y=0x668;
    s_visible_count=0;publish_sprites();s3_video_set_world_cell(rocket_motion_cell);
    scanline(&v,0,native,320,out,796);for(unsigned x=0;x<796;++x)CHECK(out[x]==0xFFFF0000u);
    longword(g_ram,0xEED8,0x01300000);s3_video_vblank();scanline(&v,0,native,320,out,796);
    for(unsigned x=0;x<796;++x)CHECK(out[x]==(x<222?0xFF00FF00u:0xFFFF0000u));
    memcpy(paused,out,sizeof out);s3_video_vblank();scanline(&v,0,native,320,out,796);CHECK(!memcmp(out,paused,sizeof out));
    uint8_t saved[8];S3StateIO io={saved,sizeof saved,0,0,1};rocket_motion_state(&io);CHECK(io.ok && io.pos==sizeof saved);
    memset(&s_rocket_motion,0,sizeof s_rocket_motion);io=(S3StateIO){saved,sizeof saved,0,1,1};rocket_motion_state(&io);
    CHECK(io.ok && !s_rocket_motion.phase);io.pos=0;io.mode=2;rocket_motion_state(&io);
    CHECK(io.ok && s_rocket_motion.phase==1 && s_rocket_motion.origin==0x01200000);
    unsigned invalid=3;memcpy(saved+4,&invalid,sizeof invalid);io=(S3StateIO){saved,sizeof saved,0,1,1};rocket_motion_state(&io);
    CHECK(!io.ok && s_rocket_motion.phase==1);
    longword(g_ram,0xEED8,0x03200000);s3_video_vblank();CHECK(s_rocket_motion.phase==2);
    scanline(&v,0,native,320,out,796);CHECK(out[0]==0xFF000000u && out[238]==0xFFFF0000u);
    s3_video_set_world_cell(NULL);memset(&s_rocket_motion,0,sizeof s_rocket_motion);CHECK(configure("off"));
}
static void test_s3_ending_margin_ownership(void)
{
    static GVDP v;uint32_t native[320]={0},out[796];uint8_t before[65536];
    const unsigned cases[][2]={{0x601,12},{0x601,16},{0x601,20},{0x600,16}};
    for(unsigned n=0;n<sizeof cases/sizeof *cases;++n) {
        CHECK(configure("off"));CHECK(configure("32:9"));presentation_reset();
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        test_private_planes=test_atlas_enabled=test_time_private_palette=0;
        g_ram[0xF600]=12;word(g_ram,0xFE10,cases[n][0]);write32(0xB000,0x1234);
        word(g_ram,0x8000,64);word(g_ram,0x8002,4);word(g_ram,0x8008,0x8100);
        word(g_ram,0x800A,0x8120);word(g_ram,0xEEAE,0x7C);word(g_ram,0xEE80,512);
        word(g_ram,0xEEC2,cases[n][1]);word(g_ram,0xFAA4,0xB128);write32(0xB128,0x511CC);
        for(unsigned j=0;j<4;++j){word(g_ram,0x9008+j*2,1);word(g_ram,0x9010+j*2,2);}
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
        v.cram[1]=0xE;v.cram[2]=0xE00;v.cram[3]=0xE0;v.cram[4]=0xEEE;v.cram[5]=0xEE;
        for(unsigned j=1;j<=5;++j)memset(v.vram+j*32,j*17,32);
        /* The ending retains a complete installed B canvas while A and
         * world actors retire. Its synthetic native rows own tile2 too. */
        for(unsigned j=0;j<64*32;++j)word(v.vram,0xE000+j*2,2);
        word(v.vram,0xF000,(unsigned)-512);
        memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.camera_x=512;s_build.count=3;
        s_build.sprites[0]=(SceneSprite){-40,0,3,0,0,256,1};
        s_build.sprites[1]=(SceneSprite){-80,0,4,0,0,256,(8u<<8)|2u};
        s_build.sprites[2]=(SceneSprite){16,0,5,0,1,256,3};
        publish_sprites();s3_video_set_world_cell(ending_cinematic_cell);
        memcpy(before,g_ram,sizeof before);scanline(&v,0,native,320,out,796);
        int cinematic=0;
#ifdef SONIC3_STANDALONE
        cinematic=cases[n][0]==0x601 && cases[n][1]>=16;
#endif
        for(int x=0;x<796;++x) {
            int nx=x-s_native_x;
            uint32_t expected=cinematic && (nx<0 || nx>=320)?0xFF0000FFu:0xFFFF0000u;
            if(nx>=-80 && nx<-72)expected=0xFFFFFFFFu; /* original ending pose */
            if(!cinematic && nx>=-40 && nx<-32)expected=0xFF00FF00u; /* old level actor */
            if(x>=16 && x<24)expected=0xFFFFFF00u; /* left-anchored HUD */
            CHECK(out[x]==expected);
        }
        CHECK(!memcmp(before,g_ram,sizeof before));s3_video_set_world_cell(NULL);
    }
    CHECK(configure("off"));
}
static int empty_arena_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{ (void)ram;(void)x;(void)y;(void)background;*cell=0;return 1; }
static int cnz_boss_background_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)ram;(void)x;
    *cell=background?(y>=0x200 && y<0x300?1:2):0;return 1;
}
static void test_native_vertical_layout_wrap(void)
{
    memset(g_ram,0,sizeof g_ram);s3_video_set_world_cell(NULL);
    word(g_ram,0x8000,16);word(g_ram,0x8002,16);
    for(unsigned background=0;background<2;++background) {
        unsigned table=0x8008+background*2;
        word(g_ram,table,0x8100);word(g_ram,table+0x3C,0x8120);
        word(g_ram,table+0x40,0x8140);word(g_ram,table+0x7C,0x8140);
    }
    g_ram[0x8100]=1;g_ram[0x8120]=2;g_ram[0x8140]=3;
    for(unsigned chunk=1;chunk<=3;++chunk)for(unsigned cell=0;cell<64;++cell)
        word(g_ram,chunk*128+cell*2,chunk+3);
    for(unsigned block=4;block<=6;++block)for(unsigned cell=0;cell<4;++cell)
        word(g_ram,0x9000+block*8+cell*2,(block-3)*0x111);
    for(unsigned background=0;background<2;++background) {
        word(g_ram,0xEEAE,0x3C);
        CHECK(world_attr(g_ram,0,-8,(int)background)==0x222);
        CHECK(world_attr(g_ram,0,0x800,(int)background)==0x111);
        word(g_ram,0xEEAE,0x7C);
        CHECK(world_attr(g_ram,0,-8,(int)background)==0x333);
        CHECK(world_attr(g_ram,0,0x800,(int)background)==0x333);
        CHECK(world_attr(g_ram,0,0x1000,(int)background)==0x111);
    }
}
static void test_cnz_boss_background_band(void)
{
    static GVDP v;uint32_t native[320]={0},out[796];uint8_t before[65536];
    const unsigned cases[][3]={{0x300,4,0},{0x300,8,1},{0x300,12,0},{0x301,8,0}};
    for(unsigned n=0;n<sizeof cases/sizeof *cases;++n) {
        CHECK(configure("off"));CHECK(configure("32:9"));presentation_reset();
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        g_ram[0xF600]=12;word(g_ram,0xFE10,cases[n][0]);write32(0xB000,0x1234);
        word(g_ram,0x8000,128);word(g_ram,0x8002,32);word(g_ram,0x8008,0x8100);
        word(g_ram,0xEE80,0x31E0);word(g_ram,0xEE8C,0x567);word(g_ram,0xEEC2,cases[n][1]);
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.vsram[1]=0x167;
        v.cram[1]=0xE;v.cram[2]=0xE0;
        memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);
        for(unsigned i=0;i<4;++i){word(g_ram,0x9008+i*2,1);word(g_ram,0x9010+i*2,2);}
        word(v.vram,0xF000,(unsigned)-0x31E0);word(v.vram,0xF002,(unsigned)-0x260);
        memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
        s3_video_set_world_cell(cnz_boss_background_cell);memcpy(before,g_ram,sizeof before);
        scanline(&v,0,native,320,out,796);
        /* The fixed column stream repeats its authored 256px bank through
         * the descending room. Other phases and act2 retain spatial Y. */
        for(unsigned x=0;x<796;++x)CHECK(out[x]==(cases[n][2]?0xFFFF0000u:0xFF00FF00u));
        CHECK(!memcmp(before,g_ram,sizeof before));s3_video_set_world_cell(NULL);
    }
    CHECK(configure("off"));
}
static void test_mgz2_falling_arena(void)
{
    static GVDP v;uint32_t native[320]={0},out[796];uint8_t before[65536];
    CHECK(configure("off"));CHECK(configure("32:9"));presentation_reset();
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    g_ram[0xF600]=12;word(g_ram,0xFE10,0x201);write32(0xB000,0x1234);
    word(g_ram,0x8000,128);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEEC0,4);word(g_ram,0xEE80,0x3C80);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[11]=7;v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xE;v.cram[3]=0xE00;
    memset(v.vram+32,0x11,32);memset(v.vram+96,0x33,32);
    for(unsigned y=0;y<32;++y)for(unsigned x=0;x<64;++x)
        word(v.vram,0xC000+(y*64+x)*2,y&1?3:1);
    for(unsigned c=0;c<20;++c)v.vsram[c*2]=(uint16_t)((c&1)*8);
    word(v.vram,0xF000,(unsigned)-0x3C80);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
    s3_video_set_world_cell(empty_arena_cell);memcpy(before,g_ram,sizeof before);
    /* Cleared layout must not remove the installed falling floor. Each
     * native 16px column retains its own scroll; adjacent scenery does not
     * acquire a repeated copy of that floor. */
    scanline(&v,0,native,320,out,796);
    for(int x=0;x<796;++x) {
        int nx=x-s_native_x;
        unsigned expected=nx<0 || nx>=384?0xFF000000u:
            ((nx>=320 || (nx/16)&1)?0xFF0000FFu:0xFFFF0000u);
        CHECK(out[x]==expected);
    }
    CHECK(!memcmp(before,g_ram,sizeof before));
    word(g_ram,0xFE10,0x101);publish_sprites();scanline(&v,0,native,320,out,796);
    for(unsigned x=0;x<796;++x)CHECK(out[x]==0xFF000000u);
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
}
static void test_lbz1_falling_columns(void)
{
    static GVDP v;uint32_t native[320]={0},out[796];uint8_t before[65536];
    CHECK(configure("off"));CHECK(configure("32:9"));presentation_reset();
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    g_ram[0xF600]=12;word(g_ram,0xFE10,0x600);write32(0xB000,0x1234);
    word(g_ram,0x8000,128);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE80,0x3B20);word(g_ram,0xEE84,0x200);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[11]=7;v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xE;v.cram[3]=0xE00;
    memset(v.vram+32,0x11,32);memset(v.vram+96,0x33,32);
    for(unsigned y=0;y<32;++y)for(unsigned x=0;x<64;++x)
        word(v.vram,0xC000+(y*64+x)*2,y&1?3:1);
    for(unsigned c=0;c<20;++c)v.vsram[c*2]=(uint16_t)(0x208+(c&1)*8);
    word(v.vram,0xF000,(unsigned)-0x3B20);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
    s3_video_set_world_cell(empty_arena_cell);memcpy(before,g_ram,sizeof before);
    /* The installed columns can be ahead of the copied object camera.
     * They own their falling plane pixels, never the actor projection or
     * a repeated copy of that plane across the wider world's margins. */
    scanline(&v,0,native,320,out,796);
    CHECK(s_camera_y==0x200);
    for(int x=0;x<796;++x) {
        int nx=x-s_native_x;
        uint32_t expected=nx<0 || nx>=320?0xFF000000u:
            ((nx/16)&1?0xFFFF0000u:0xFF0000FFu);
        CHECK(out[x]==expected);
    }
    CHECK(!memcmp(before,g_ram,sizeof before));
    word(g_ram,0xFE10,0x601);publish_sprites();scanline(&v,0,native,320,out,796);
    for(unsigned x=0;x<796;x++)CHECK(out[x]==0xFF000000u);
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
}
static void test_mgz2_perspective_owner(void)
{
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    memset(g_ram,0,sizeof g_ram);g_ram[0xF600]=12;word(g_ram,0xFE10,0x201);
    write32(0xB000,0x1234);word(g_ram,0x8000,64);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE80,800);word(g_ram,0xEE84,100);word(g_ram,0xEEAA,0x7FF);
    const unsigned objects[]={0xB094,0xB0DE,0xB128,0xB172,0xB1BC};
    const unsigned maps[]={S3_ART_BANK+0x162608u,S3_ART_BANK+0x160058u,0x3000};
    for(unsigned i=0;i<3;++i) {
        word(g_rom,maps[i],2);word(g_rom,maps[i]+2,1);
        word(g_rom,maps[i]+4,0);word(g_rom,maps[i]+6,1);word(g_rom,maps[i]+8,0);
    }
    word(g_ram,0xAC00,10);
    for(unsigned i=0;i<5;++i) {
        unsigned o=objects[i];word(g_ram,0xAC02+i*2,o);
        write32(o,i?0x1234:S3_MGZ_END_BOSS);g_ram[o+4]=4;g_ram[o+6]=g_ram[o+7]=16;
        write32(o+12,maps[i==1?1:i==4?2:0]);
        word(g_ram,o+16,1200);word(g_ram,o+20,140);
        if(i)word(g_ram,o+0x46,i==3?objects[2]:objects[0]);
    }
    g_ram[objects[0]+5]=0x1E;
    uint8_t before[65536];memcpy(before,g_ram,sizeof before);
    capture_objects();CHECK(s_build.count==1 && sprite_slot(&s_build.sprites[0])==7);
    CHECK(!memcmp(before,g_ram,sizeof before));
    /* The scaled pass remains; body, pilot and nested attachments return
     * together for the next actual foreground entrance. */
    g_ram[objects[0]+5]=0x20;capture_objects();CHECK(s_build.count==5);
    g_ram[objects[0]+5]=0x1E;word(g_ram,0xFE10,0x200);
    capture_objects();CHECK(s_build.count==5);
    word(g_ram,0xFE10,0x201);write32(objects[0],0x1234);
    capture_objects();CHECK(s_build.count==5);
    CHECK(configure("off"));
}
static void test_hud_mapping(void)
{
    memset(g_ram,0,sizeof g_ram);write32(0xB000,0x123456);
    g_ram[0xF600]=12;g_ram[0xF711]=1;g_ram[0xFE05]=8;
    s3_video_set_ring_layout(NULL);word(g_rom,0x1000,65535);
    longword(g_rom,S3_RINGS,0x1000);
    const unsigned maps[]={S3_HUD_MAP,0x3000};
    for(unsigned i=0;i<2;i++) {
        unsigned p=maps[i];word(g_rom,p,12);word(g_rom,p+12,1);
        word(g_rom,p+14,i?12:0);word(g_rom,p+16,i?2:1);word(g_rom,p+18,0);
    }
    s3_video_set_hud_mapping(hud_fixture);capture_objects();
    CHECK(s_build.count==1 && s_build.sprites[0].hud==1);
    CHECK(s_build.sprites[0].size==12 && s_build.sprites[0].attr==0x86CC);
    s3_video_set_hud_mapping(NULL);capture_objects();
    CHECK(s_build.count==1 && !s_build.sprites[0].size && s_build.sprites[0].attr==0x86CB);
}

static void test_first_hud_fade(void)
{
    static GVDP v;uint32_t native[320]={0},out[796];
    CHECK(configure("off"));CHECK(configure("32:9"));width(1,1,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    write32(0xB000,0x123456);g_ram[0xF600]=0x8C;g_ram[0xFE05]=8;
    word(g_ram,0x8000,16);word(g_ram,0x8008,0x8100);
    /* Title-card/loading publications remain native until the initial HUD
     * actually starts; the native entry sets this after installing planes. */
    CHECK(!level_ready());capture_objects();CHECK(s_build.scene==0);
    g_ram[0xF711]=1;CHECK(level_ready());
    word(g_rom,S3_RINGS,0);longword(g_rom,S3_RINGS,0x1000);word(g_rom,0x1000,65535);
    word(g_rom,S3_HUD_MAP,12);word(g_rom,S3_HUD_MAP+12,1);
    word(g_rom,S3_HUD_MAP+14,0);word(g_rom,S3_HUD_MAP+16,1);word(g_rom,S3_HUD_MAP+18,1);
    capture_objects();CHECK(s_build.scene==1 && s_build.count==1 && s_build.sprites[0].hud==1);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.cram[1]=14;
    memset(v.vram+0x6CB*32,0x11,32);native[16]=0xFFFF0000;
    publish_sprites();s3_video_vblank();
    scanline(&v,0,native,320,out,796);scanline(&v,136,native,320,out,796);
    CHECK(s_frame_level && s_display && s_display->scene==1);
    CHECK(out[17]==0xFFFF0000 && out[255]!=0xFFFF0000);
    /* The original per-row fade remains authoritative at the same anchor. */
    v.cram[1]=6;scanline(&v,0,native,320,out,796);scanline(&v,136,native,320,out,796);
    CHECK(out[17]==genesis_dac_cram_to_argb(6,GENESIS_DAC_NORMAL));
    g_ram[0xF711]=0;CHECK(!level_ready());
    g_ram[0xF711]=1;word(g_ram,0x8008,0);CHECK(!level_ready());
    word(g_ram,0x8008,0x8100);write32(0xB000,0);CHECK(!level_ready());
}

static void life_test_font(void)
{
    for(unsigned d=0;d<10;++d)for(unsigned y=0;y<8;++y)for(unsigned x=0;x<8;x+=2) {
        unsigned a=(x+y+d)%5,b=(x+1+y+d)%5;
        a=a==1?1:a==2?12:a==3?15:0;
        b=b==1?1:b==2?12:b==3?15:0;
        g_rom[S3_LIFE_DIGITS+d*32+y*4+x/2]=(uint8_t)(a*16+b);
    }
}
static void life_test_sat(GVDP *v,int modified,int slide,unsigned count,int ppz)
{
    memset(v,0,sizeof *v);v->reg[1]=64;v->reg[5]=0x7C;v->reg[12]=1;
    word(v->vram,0xF800,modified?208:200);
    v->vram[0xF802]=(uint8_t)(modified?0:13);v->vram[0xF803]=(uint8_t)(modified?1:0);
    word(v->vram,0xF800,(modified?208:200)+128);
    word(v->vram,0xF804,modified?0xA7DD:0xA7D8);
    word(v->vram,0xF806,(modified?47:31)+slide+128);
    if(modified) {
        word(v->vram,0xF808,208+128);word(v->vram,0xF80C,0xA7DF);
        word(v->vram,0xF80E,55+slide+128);
    }
    for(unsigned digit=0;digit<2;++digit)for(unsigned i=0;i<32;++i) {
        unsigned d=digit?count/10%10:count/100;
        unsigned b=g_rom[S3_LIFE_DIGITS+d*32+i];
        unsigned hi=b>>4,lo=b&15;
        if(ppz){if(hi==12)hi=13;else if(hi==15)hi=14;if(lo==12)lo=13;else if(lo==15)lo=14;}
        v->vram[(0x7DD+digit*2)*32+i]=(uint8_t)(hi*16+lo);
    }
    v->cram[17]=0x222;v->cram[28]=0xEEE;v->cram[31]=0x444;
    v->cram[29]=0xE0;v->cram[30]=0xE00;
}
static void test_three_digit_lives(void)
{
    GVDP v;uint32_t out[800];uint8_t before[65536];
    memset(g_ram,0,sizeof g_ram);life_test_font();
    for(unsigned count=0;count<256;++count) {
        memset(&g_cpu,0xA5,sizeof g_cpu);g_cpu.D[1]=count;
        g_ram[0xFE12]=(uint8_t)count;memcpy(before,g_ram,sizeof before);
        M68KState expected=g_cpu;expected.D[1]=count>=100?count/10:count;
        CHECK(!s3_video_hook(S3_HUD_LIFE_VALUE));
        CHECK(!memcmp(&g_cpu,&expected,sizeof expected));
        CHECK(!memcmp(g_ram,before,sizeof before));
    }
    for(unsigned count=0;count<256;++count)for(int modified=0;modified<2;++modified)
        for(int ppz=0;ppz<2;++ppz)for(int shift=-66;shift<=12;shift+=78) {
            life_test_sat(&v,modified,shift,count>=100?count:100,ppz);
            g_ram[0xF600]=12;g_ram[0xFE12]=(uint8_t)count;g_ram[0xFE10]=(uint8_t)(ppz?0x40:1);
            GVDP unchanged=v;memcpy(before,g_ram,sizeof before);
            for(int y=0;y<8;++y) {
                for(unsigned x=0;x<800;++x)out[x]=0x12345678;
                life_ones_scanline(&v,g_ram,208+y,out+1,796,0);
                CHECK(out[0]==0x12345678 && out[797]==0x12345678);
                for(int x=0;x<796;++x) {
                    int gx=x-(63+shift);unsigned expected=0x12345678;
                    if(count>=100 && gx>=0 && gx<8) {
                        unsigned b=g_rom[S3_LIFE_DIGITS+(count%10)*32+y*4+gx/2];
                        unsigned n=(b>>((gx&1)?0:4))&15;
                        if(ppz){if(n==12)n=13;else if(n==15)n=14;}
                        if(n)expected=genesis_dac_cram_to_argb(v.cram[16+n],GENESIS_DAC_NORMAL);
                    }
                    CHECK(out[x+1]==expected);
                }
            }
            CHECK(!memcmp(&v,&unchanged,sizeof v) && !memcmp(g_ram,before,sizeof before));
        }
    /* Native/off overlay, centered fallback, current fades and hidden HUD. */
    CHECK(configure("off"));life_test_sat(&v,0,0,100,0);
    g_ram[0xF600]=12;g_ram[0xFE12]=100;g_ram[0xFE10]=1;
    for(unsigned fade=0;fade<8;++fade) {
        v.cram[17]=v.cram[28]=v.cram[31]=(uint16_t)(fade*0x222);
        memset(out,0,sizeof out);overlay_scanline(&v,211,out,320);
        for(int x=0;x<8;++x) {
            unsigned b=g_rom[S3_LIFE_DIGITS+12+x/2],n=(b>>((x&1)?0:4))&15;
            CHECK(out[63+x]==(n?genesis_dac_cram_to_argb((uint16_t)(fade*0x222),GENESIS_DAC_NORMAL):0));
        }
    }
    /* A fractional row owns its HBlank/fade colors independently of the
     * current/native VDP fallback palette. */
    for(unsigned i=0;i<64;++i){v.cram[i]=0xE00;ix_current()->cram[211][i]=0xE;}
    s_interpolating=1;memset(out,0,sizeof out);
    life_ones_scanline(&v,g_ram,211,out,320,0);
    for(int x=0;x<8;++x) {
        unsigned b=g_rom[S3_LIFE_DIGITS+12+x/2],n=(b>>((x&1)?0:4))&15;
        CHECK(out[63+x]==(n?genesis_dac_cram_to_argb(0xE,GENESIS_DAC_NORMAL):0));
    }
    s_interpolating=0;
    memset(out,0,sizeof out);life_ones_scanline(&v,g_ram,211,out,796,238);
    CHECK(!out[63]);
    v.reg[1]=0;memset(out,0,sizeof out);overlay_scanline(&v,211,out,320);
    for(unsigned x=0;x<320;++x)CHECK(!out[x]);
    v.reg[1]=64;word(v.vram,0xF804,0);overlay_scanline(&v,211,out,320);
    for(unsigned x=0;x<320;++x)CHECK(!out[x]);
    life_test_sat(&v,0,0,100,0);memset(v.vram+0x7DD*32,0x99,32);
    overlay_scanline(&v,211,out,320);for(unsigned x=0;x<320;++x)CHECK(!out[x]);
    CHECK(configure("off"));
}

static void test_life_interpolation(void)
{
    GVDP v;static uint32_t row[320],image[320*224];
    memset(g_ram,0,sizeof g_ram);life_test_font();life_test_sat(&v,1,0,100,0);
    CHECK(configure("off"));s_world_cell=NULL;s_world_publish=NULL;s_actor_overlay=NULL;
    g_ram[0xF600]=12;g_ram[0xFE10]=1;g_ram[0xFE12]=100;g_ram[0xF711]=1;
    write32(0xB000,0x123456);word(g_ram,0x8000,16);word(g_ram,0x8008,0x8100);
    memset(s_ix_history,0,sizeof s_ix_history);s_ix_upload_serial=0;
    interpolation_configure(1);
    for(unsigned tick=1;tick<=2;++tick) {
        SceneFrame *f=&s_ix_history[1];memset(f,0,sizeof *f);f->serial=tick;f->scene=1;
        memcpy(f->sat,v.vram+0xF800,640);word(g_ram,0xFE04,tick);
        for(int y=0;y<224;++y) {
            memset(row,0,sizeof row);overlay_scanline(&v,y,row,320);
            interpolation_capture(&v,y,row,320,320,NULL);
        }
    }
    CHECK(ix_current()->valid && ix_previous()->valid && !s_ix_overlay_seen);
    g_ram[0xFE12]=255; /* fractional rendering must retain the captured 100 */
    CHECK(interpolate(.5,image,320,224));
    for(int y=0;y<8;++y)for(int x=0;x<8;++x) {
        unsigned b=g_rom[S3_LIFE_DIGITS+y*4+x/2],n=(b>>((x&1)?0:4))&15;
        CHECK(image[(208+y)*320+63+x]==(n?genesis_dac_cram_to_argb(v.cram[16+n],GENESIS_DAC_NORMAL):0xFF000000));
    }
    CHECK(g_ram[0xFE12]==255);interpolation_configure(0);
}
static void time_test_font(void)
{
    for(unsigned d=0;d<10;d++)for(unsigned y=0;y<16;y++)for(unsigned x=0;x<8;x+=2) {
        unsigned a=(x+y+d)%4,b=(x+1+y+d)%4;
        a=a==1?1:a==2?15:0;b=b==1?1:b==2?15:0;
        g_rom[S3_TIME_DIGITS+d*64+y*4+x/2]=(uint8_t)(a*16+b);
    }
}
static void time_test_sat(GVDP *v,unsigned minute,int slide)
{
    memset(v,0,sizeof *v);v->reg[1]=64;v->reg[5]=0x7C;v->reg[12]=1;
    word(v->vram,0xF800,24+128);v->vram[0xF802]=13;
    word(v->vram,0xF804,0xA6F2);word(v->vram,0xF806,56+slide+128);
    memcpy(v->vram+0x6F2*32,g_rom+S3_TIME_DIGITS+(minute%10)*64,64);
    v->cram[17]=0xEEE;v->cram[31]=0x222;
}
static void test_time_minute_tens(void)
{
    GVDP v;uint32_t out[800];uint8_t before[65536];
    memset(g_ram,0,sizeof g_ram);time_test_font();
    g_ram[0xF600]=12;g_ram[0xFE10]=1;
    for(unsigned minute=0;minute<=100;minute++)for(int slide=-60;slide<=8;slide+=68)
        for(int origin=0;origin<=238;origin+=238) {
            time_test_sat(&v,minute,slide);g_ram[0xFE23]=(uint8_t)minute;
            GVDP unchanged=v;memcpy(before,g_ram,sizeof before);
            for(unsigned y=0;y<16;y++) {
                for(unsigned x=0;x<800;x++)out[x]=0x12345678;
                time_tens_scanline(&v,g_ram,24+(int)y,out+1,796,origin);
                CHECK(out[0]==0x12345678 && out[797]==0x12345678);
                for(int x=0;x<796;x++) {
                    unsigned expected=0x12345678;int gx=x-origin-48-slide;
                    if(minute>=10 && minute<=99 && gx>=0 && gx<8) {
                        unsigned b=g_rom[S3_TIME_DIGITS+(minute/10)*64+y*4+(unsigned)gx/2];
                        unsigned n=(b>>((gx&1)?0:4))&15;
                        if(n)expected=genesis_dac_cram_to_argb(v.cram[16+n],GENESIS_DAC_NORMAL);
                    }
                    CHECK(out[x+1]==expected);
                }
            }
            CHECK(!memcmp(&v,&unchanged,sizeof v) && !memcmp(g_ram,before,sizeof before));
        }
    /* Ordinary gameplay and the installed HUD/glyph are separate guards. */
    for(unsigned gate=0;gate<11;gate++) {
        memset(g_ram,0,sizeof g_ram);g_ram[0xF600]=12;g_ram[0xFE10]=1;g_ram[0xFE23]=12;
        time_test_sat(&v,12,0);
        if(gate==0)g_ram[0xF600]=4;
        if(gate>=1 && gate<=3)g_ram[0xFE10]=(uint8_t)(0x12+gate);
        if(gate==4)word(g_ram,0xFE08,1);
        if(gate==5)word(g_ram,S3_COMPETITION,1);
        if(gate==6)v.reg[1]=0;
        if(gate==7)word(v.vram,0xF804,0);
        if(gate==8)v.vram[0x6F2*32]^=1;
        if(gate==9)v.vram[0x6F3*32+31]^=1;
        memset(out,0,sizeof out);
        time_tens_scanline(&v,g_ram,28,out,320,0);
        if(gate<10)for(unsigned x=0;x<320;x++)CHECK(!out[x]);
        else CHECK(out[49] || out[50] || out[51]);
    }
    /* RAM advances before queued native glyph DMA: retain the validated
     * old complete minute, and never guess beyond that one native step. */
    const unsigned previous_minutes[]={9,10,19,98};
    for(unsigned q=0;q<sizeof previous_minutes/sizeof *previous_minutes;q++)
        for(unsigned uploaded=0;uploaded<2;uploaded++) {
            unsigned previous=previous_minutes[q],minute=previous+1,displayed=uploaded?minute:previous;
            time_test_sat(&v,displayed,0);g_ram[0xFE23]=(uint8_t)minute;
            for(unsigned y=0;y<16;y++) {
                memset(out,0,sizeof out);time_tens_scanline(&v,g_ram,24+(int)y,out,320,0);
                for(unsigned x=0;x<8;x++) {
                    unsigned n=0;
                    if(displayed>=10) {
                        unsigned b=g_rom[S3_TIME_DIGITS+(displayed/10)*64+y*4+x/2];
                        n=(b>>((x&1)?0:4))&15;
                    }
                    CHECK(out[48+x]==(n?genesis_dac_cram_to_argb(v.cram[16+n],GENESIS_DAC_NORMAL):0));
                }
            }
        }
    g_ram[0xFE23]=12;
    CHECK(configure("off"));
    /* Both halves retain the native row's fade and optional CD palette. */
    for(unsigned private_line=0;private_line<2;private_line++)for(unsigned y=0;y<16;y++) {
        test_time_private_palette=(int)private_line;time_test_sat(&v,12,0);
        for(unsigned fade=0;fade<8;fade++) {
            v.cram[17]=v.cram[31]=(uint16_t)(fade*0x222);
            memset(out,0,sizeof out);overlay_scanline(&v,24+(int)y,out,320);
            for(unsigned x=0;x<8;x++) {
                unsigned b=g_rom[S3_TIME_DIGITS+64+y*4+x/2],n=(b>>((x&1)?0:4))&15;
                unsigned color=private_line?gvdp_ext_color(24+(int)y,2,(int)n):fade*0x222;
                CHECK(out[48+x]==(n?genesis_dac_cram_to_argb((uint16_t)color,GENESIS_DAC_NORMAL):0));
            }
        }
    }
    test_time_private_palette=0;CHECK(configure("off"));
}
#include "sonic3_rewind_test.inc"
static void test_presentation_restore_before_tick(void)
{
    static GVDP v;static uint8_t menu_ram[65536],saved_ram[65536];
    uint32_t native[320],expected[796],out[796];
    CHECK(configure("off"));CHECK(configure("fit"));width(796,224,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    memset(&s_build,0,sizeof s_build);memset(s_history,0,sizeof s_history);
    memset(&s_display_frame,0,sizeof s_display_frame);s_display=NULL;
    s_real_context.level=s_real_context.special=s_real_context.bonus=0;
    g_ram[0xF600]=0x28;v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;
    v.reg[5]=0x7C;v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.cram[1]=14;
    for(unsigned x=0;x<320;++x)native[x]=0xFF123400u+x;
    scanline(&v,0,native,320,expected,796);memcpy(menu_ram,g_ram,sizeof menu_ram);
    /* Same installed SAT/plane geometry, but the host now owns a level.
     * This reproduces the fade-retention ambiguity on rewind to level select. */
    g_ram[0xF600]=12;write32(0xB000,0x123456);
    word(g_ram,0x8000,16);word(g_ram,0x8008,0x8100);
    s_build.scene=1;s_build.aiz_super_pose=1;publish_sprites();scanline(&v,0,native,320,out,796);
    CHECK(s_frame_level && s_display && s_display->scene==1);
    memcpy(g_ram,menu_ram,sizeof menu_ram);memcpy(saved_ram,g_ram,sizeof saved_ram);
    GVDP restored=v;sonic3_video.presentation_reset();
    /* No simulation or object publication between restore and this render. */
    scanline(&v,0,native,320,out,796);
    CHECK(!s_frame_level && !s_display);
    CHECK(!s_build.aiz_super_pose && !s_display_frame.aiz_super_pose);
    CHECK(!memcmp(expected,out,sizeof out));
    CHECK(!memcmp(saved_ram,g_ram,sizeof saved_ram) && !memcmp(&restored,&v,sizeof v));
    CHECK(configure("off"));
}

static void test_native_state_keeps_restored_publication(void)
{
    static GVDP v;uint32_t native[320]={0},expected[796],out[796];
    static uint8_t ram_before[65536];
    CHECK(configure("off"));CHECK(configure("fit"));width(796,224,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    s_real_context.level=s_real_context.special=s_real_context.bonus=0;
    s_display=NULL;memset(&s_display_frame,0,sizeof s_display_frame);
    memset(s_history,0,sizeof s_history);memset(&s_build,0,sizeof s_build);s_visible_count=0;
    g_ram[0xF600]=12;g_ram[0xFE10]=0x22;write32(0xB000,0x123456);
    word(g_ram,0x8000,64);word(g_ram,0x8008,0x8100);word(g_ram,0xEE80,512);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.cram[1]=14;
    word(v.vram,0xF000,(uint16_t)-512);memset(v.vram+32,0x11,32);
    s_build.scene=1;s_build.camera_x=512;s_build.count=1;
    s_build.sprites[0]=(SceneSprite){-16,0,1,0,0,256,0};publish_sprites();
    g_ram[0xF62A]=8;s3_video_vblank();unsigned uploaded=s_upload_serial;
    scanline(&v,0,native,320,expected,796);
    int actor_x=s_native_x-16;CHECK(actor_x>=0 && actor_x+8<s_native_x);
    CHECK(expected[actor_x]==0xFFFF0000u);
    S3StateIO measure={0};measure.ok=1;s3_video_state(&measure);
    uint8_t *blob=(uint8_t*)malloc(measure.pos);CHECK(blob);
    S3StateIO io={blob,measure.pos,0,0,1};s3_video_state(&io);CHECK(io.ok);
    s_build.sprites[0].x=48;publish_sprites();s3_video_vblank();
    CHECK(s_upload_serial>uploaded);scanline(&v,0,native,320,out,796);
    CHECK(out[actor_x]!=expected[actor_x]);
    io=(S3StateIO){blob,measure.pos,0,2,1};s3_video_state(&io);CHECK(io.ok);
    CHECK(s_upload_serial==uploaded);s3_video_state_loaded();
    memcpy(ram_before,g_ram,sizeof ram_before);GVDP restored=v;
    sonic3_video.presentation_reset();scanline(&v,0,native,320,out,796);
    CHECK(!memcmp(expected,out,sizeof out));
    CHECK(!memcmp(ram_before,g_ram,sizeof ram_before) && !memcmp(&restored,&v,sizeof v));
    /* The marker is consumed once: a following raw RB reset must retire it. */
    sonic3_video.presentation_reset();scanline(&v,0,native,320,out,796);
    CHECK(!s_display && !s_upload_serial && out[actor_x]!=expected[actor_x]);
    free(blob);CHECK(configure("off"));
}

static void test_time_interpolation(void)
{
    GVDP v;static uint32_t row[320],image[320*224];
    memset(g_ram,0,sizeof g_ram);time_test_font();time_test_sat(&v,12,0);
    CHECK(configure("off"));s_world_cell=NULL;s_world_publish=NULL;s_actor_overlay=NULL;s_frame_overlay=NULL;
    g_ram[0xF600]=12;g_ram[0xFE10]=1;g_ram[0xFE23]=12;g_ram[0xF711]=1;
    write32(0xB000,0x123456);word(g_ram,0x8000,16);word(g_ram,0x8008,0x8100);
    memset(s_ix_history,0,sizeof s_ix_history);s_ix_upload_serial=0;
    test_time_private_palette=1;interpolation_configure(1);
    for(unsigned tick=1;tick<=2;tick++) {
        SceneFrame *f=&s_ix_history[1];memset(f,0,sizeof *f);f->serial=tick;f->scene=1;
        memcpy(f->sat,v.vram+0xF800,640);word(g_ram,0xFE04,tick);
        for(int y=0;y<224;y++) {
            memset(row,0,sizeof row); /* prove redraw rather than image reuse */
            interpolation_capture(&v,y,row,320,320,NULL);
        }
    }
    CHECK(ix_current()->valid && ix_previous()->valid && !s_ix_overlay_seen);
    test_time_private_palette=0;g_ram[0xFE23]=99;memset(v.vram,0,sizeof v.vram);
    CHECK(interpolate(.5,image,320,224));
    for(unsigned y=0;y<16;y++)for(unsigned x=0;x<8;x++) {
        unsigned b=g_rom[S3_TIME_DIGITS+64+y*4+x/2],n=(b>>((x&1)?0:4))&15;
        unsigned color=y<8?(n==1?0xE:0xE00):(n==1?0xE0:0xEEE);
        CHECK(image[(24+y)*320+48+x]==(n?genesis_dac_cram_to_argb((uint16_t)color,GENESIS_DAC_NORMAL):0xFF000000));
    }
    CHECK(g_ram[0xFE23]==99);interpolation_configure(0);
}
static void test_knux_preview_publication(void)
{
#ifdef SONIC3_STANDALONE
    const unsigned wait=0x473C6,draw_wait=0x53CE2,fade=0x47360,
        timer_wait=0x53008,capsule=0x47390,handover=0x4744A,
        initializer=0x446F2,actor=0x44926;
#else
    const unsigned wait=0x69526,draw_wait=0x85668,fade=0x69482,
        timer_wait=0x8488A,capsule=0x694A4,handover=0x69588,
        initializer=0x61D4C,actor=0x61F98;
#endif
    const unsigned map=S3_ART_BANK+0x164016;
    memset(g_ram,0,sizeof g_ram);memset(&s_build,0,sizeof s_build);
    CHECK(configure("32:9"));width(796,224,320,224);
    g_ram[0xF600]=12;word(g_ram,0xFE10,1);write32(0xB000,0x1234);
    word(g_ram,0x8000,256);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE80,0x4A38);word(g_ram,0xEE84,0x15A);word(g_ram,0xEEAA,0x7FF);
    write32(0xB206,wait);
    capture_objects();CHECK(s_build.preview_knux);publish_sprites();
    CHECK(s_history[s_serial%3].preview_knux);
    write32(0xB206,draw_wait);write32(0xB23A,fade);
    capture_objects();CHECK(s_build.preview_knux);publish_sprites();
    CHECK(s_history[s_serial%3].preview_knux);
    write32(0xB23A,0x1234);capture_objects();CHECK(!s_build.preview_knux);
    write32(0xB206,timer_wait);write32(0xB23A,capsule);
    capture_objects();CHECK(s_build.preview_knux);publish_sprites();
    CHECK(s_history[s_serial%3].preview_knux);
    write32(0xB23A,0x1234);capture_objects();CHECK(!s_build.preview_knux);
    write32(0xB206,wait);capture_objects();publish_sprites();
    /* The earlier allocated slot has not reached its initializer/Draw_Sprite. */
    write32(0xB206,handover);write32(0xB128,initializer);
    capture_objects();CHECK(s_build.preview_knux);publish_sprites();
    CHECK(s_history[s_serial%3].preview_knux);
    /* The real pose is now queued in this same completed display list. */
    write32(0xB128,actor);write32(0xB134,map);
    g_ram[0xB12C]=5;g_ram[0xB12E]=24;g_ram[0xB12F]=28;g_ram[0xB14A]=22;
    word(g_ram,0xB132,0xA4DA);word(g_ram,0xB138,0x4B8E);word(g_ram,0xB13C,0x17D);
    word(g_rom,map+44,0x80);word(g_rom,map+0x80,1);
    word(g_rom,map+0x82,0xF800);word(g_rom,map+0x84,0);word(g_rom,map+0x86,0);
    word(g_ram,0xAC00,2);word(g_ram,0xAC02,0xB128);
    capture_objects();CHECK(!s_build.preview_knux && s_build.count==1);publish_sprites();
    CHECK(!s_history[s_serial%3].preview_knux);
    word(g_ram,0xAC00,0);capture_objects();CHECK(!s_build.preview_knux);
    word(g_ram,0xFE10,0);capture_objects();CHECK(!s_build.preview_knux);
    CHECK(configure("off"));
}
static void test_knux_preview_installed_scroll(void)
{
    static GVDP v;uint32_t native[320]={0},out[796];
    CHECK(configure("32:9"));width(796,224,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    write32(0xB000,0x1234);g_ram[0xF600]=12;word(g_ram,0xFE10,1);
    word(g_ram,0x8000,256);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE80,0x4A00);word(g_ram,0xEE84,0x160);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[11]=3;v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.cram[1]=14;
    for(int line=0;line<224;++line)
        word(v.vram,0xF000+(unsigned)line*4,(unsigned)(-0x49F8+(line%3==0)));
    v.vsram[0]=0x160;
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.preview_knux=1;
    publish_sprites();
    /* A synthetic opaque anchor isolates camera selection from art decoding. */
    memset(&s3_knux_preview_cache,0,sizeof s3_knux_preview_cache);
    s3_knux_preview_cache.rom=g_rom;s3_knux_preview_cache.ready=1;
    s3_knux_preview_cache.pixels[32*64+32]=1;
    s3_knux_preview_cache.colors[1]=0xFFFF0000;
    scanline(&v,0,native,320,out,796);
    scanline(&v,0x17D-0x160,native,320,out,796);
    CHECK(out[238 + 0x4B8E - 0x49F8]==0xFFFF0000);
    CHECK(out[238 + 0x4B8E - 0x4A00]==0xFF000000);
    /* The original waiting pose follows the installed ledge between native
     * frames too. A live camera one upload ahead is not its anchor. */
    static uint32_t half[796*224];
    s_actor_overlay=NULL;s_frame_overlay=NULL;s_world_publish=NULL;
    s_actor_interpolation_blocked=0;s_ix_overlay_seen=0;
    interpolation_configure(1);
    for(unsigned tick=0;tick<2;++tick) {
        word(g_ram,0xEE80,0x4A00+tick*8);word(g_ram,0xFE04,tick+1);
        for(int y=0;y<224;++y)
            word(v.vram,0xF000+(unsigned)y*4,(unsigned)(-0x49F8-(int)tick*8+(y%3==0)));
        memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.preview_knux=1;
        s_build.camera_x=0x49F8+tick*8;s_build.camera_y=0x160;
        publish_sprites();
        for(int y=0;y<224;++y) {
            scanline(&v,y,native,320,out,796);
            interpolation_capture(&v,y,out,796,320,NULL);
        }
        CHECK(ix_current()->valid);
    }
    CHECK(interpolate(.5,half,796,224));
    CHECK(half[(0x17D-0x160)*796 + 238 + 0x4B8E - 0x49FC]==0xFFFF0000);
    CHECK(half[(0x17D-0x160)*796 + 238 + 0x4B8E - 0x4A00]!=0xFFFF0000);
    interpolation_configure(0);
    memset(&s3_knux_preview_cache,0,sizeof s3_knux_preview_cache);
    CHECK(configure("off"));
}

static void test_interpolation_owned_and_readonly(void)
{
    GVDP v;
    CHECK(configure("off"));interpolation_configure(0);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    s_world_cell=NULL;s_world_publish=NULL;s_actor_overlay=NULL;
    g_ram[0xF600]=12;g_ram[0xFE10]=1;g_ram[0xF711]=1;
    write32(0xB000,0x123456);word(g_ram,0x8000,16);word(g_ram,0x8008,0x8100);
    v.reg[1]=64;v.reg[5]=0x7C;v.reg[12]=1;v.reg[13]=0x3C;
    v.cram[1]=14;
    S3StateIO measure={0};measure.ok=1;s3_video_state(&measure);
    uint8_t *before=(uint8_t*)malloc(measure.pos),*after=(uint8_t*)malloc(measure.pos);
    CHECK(before && after);
    S3StateIO io={before,measure.pos,0,0,1};s3_video_state(&io);CHECK(io.ok);
    uint8_t ram_before[65536];memcpy(ram_before,g_ram,sizeof ram_before);
    M68KState cpu_before=g_cpu;
    interpolation_configure(1);CHECK(!enabled() && s3_video_main_cpu_divisor()==1);
    CHECK(width(1920,1080,320,224)==0);
    s3_video_hook(S3_CAPTURE);s3_video_hook(S3_PUBLISH);
    io=(S3StateIO){after,measure.pos,0,0,1};s3_video_state(&io);
    CHECK(io.ok && !memcmp(before,after,measure.pos));
    CHECK(!memcmp(g_ram,ram_before,sizeof ram_before) && !memcmp(&g_cpu,&cpu_before,sizeof g_cpu));

    /* Two real completed captures own private patterns and per-line colors.
     * Moving one object must move every mapping piece by the same fraction. */
    test_atlas_enabled=test_private_planes=1;memset(test_atlas,0,sizeof test_atlas);
    memset(test_atlas+32,0x11,32);
    memset(s_ix_history,0,sizeof s_ix_history);s_ix_upload_serial=0;
    static uint32_t row[320],half[320*224];
    for(unsigned tick=1;tick<=2;++tick) {
        SceneFrame *f=&s_ix_history[1];memset(f,0,sizeof *f);
        f->serial=tick;f->scene=1;f->count=1;
        f->sprites[0]=(SceneSprite){(int)(100+(tick-1)*8),10,1,0x80,0,256,1};
        f->code[1]=0x123456;f->ox[1]=(int16_t)(100+(tick-1)*8);f->oy[1]=10;
        word(g_ram,0xFE04,tick);
        for(unsigned x=0;x<320;++x)row[x]=0xFF123400u+tick;
        for(int y=0;y<224;++y)interpolation_capture(&v,y,row,320,320,NULL);
    }
    CHECK(ix_current()->valid && ix_previous()->valid);
    memset(test_atlas,0x22,sizeof test_atlas);test_atlas_enabled=test_private_planes=0;
    io=(S3StateIO){before,measure.pos,0,0,1};s3_video_state(&io);
    memcpy(ram_before,g_ram,sizeof ram_before);cpu_before=g_cpu;
    CHECK(interpolate(0,half,320,224) && half[0]==0xFF123401);
    CHECK(interpolate(1,half,320,224) && half[0]==0xFF123402);
    CHECK(interpolate(.5,half,320,224));
    CHECK(interpolation_lerp(32760,-32760,48)==-32768);
    for(int x=100;x<116;++x)CHECK(half[10*320+x]==(x>=104 && x<112?0xFFFF0000u:0xFF000000u));
    /* Normal foreground Y uses the owned fractional VSRAM too, independently
     * of AIZ's special ship band. Distinct rows expose a stepping plane. */
    InterpSnapshot *latest=ix_current(),*prior=ix_previous();
    latest->scene.count=prior->scene.count=0;
    latest->context.fg_y=latest->context.video.vsram[0]=8;prior->context.fg_y=0;
    for(int y=0;y<224;++y) {
        latest->fg_scroll[y]=8;prior->fg_scroll[y]=0;
        for(int n=1;n<=8;++n)latest->cram[y][n]=(uint16_t)((n&7)*2);
    }
    for(unsigned y=0;y<8;++y)memset(latest->context.video.vram+y*4,(int)((y+1)*17),4);
    CHECK(interpolate(.5,half,320,224));
    CHECK(half[0]==genesis_dac_cram_to_argb(latest->cram[0][5],GENESIS_DAC_NORMAL));
    io=(S3StateIO){after,measure.pos,0,0,1};s3_video_state(&io);
    CHECK(io.ok && !memcmp(before,after,measure.pos));
    CHECK(!memcmp(g_ram,ram_before,sizeof ram_before) && !memcmp(&g_cpu,&cpu_before,sizeof g_cpu));
    interpolation_reset();CHECK(!interpolate(.5,half,320,224));
    interpolation_configure(0);free(before);free(after);
}

static void test_s1_interpolation_installed_camera(void)
{
    static GVDP v;static uint32_t row[398],half[398*224];uint32_t native[320]={0};
    /* AIZ intro, fire and act2 must keep their existing camera policy. */
    const unsigned cases[][5]={{0x20,0,0,1},{0x24,0,0,1},{0,0,4,1},
        {0,0,8,1},{0,0,0,0},{0,0,12,0},{0,1,8,0},{0x21,0,0,0},{0,0,8,0,1}};
    for(unsigned z=0;z<sizeof cases/sizeof *cases;++z) {
        CHECK(configure("off"));interpolation_configure(0);
        CHECK(configure("fit"));width(398,224,320,224);interpolation_configure(1);
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        g_ram[0xF600]=12;g_ram[0xFE10]=(uint8_t)cases[z][0];
        g_ram[0xFE11]=(uint8_t)cases[z][1];word(g_ram,0xEEC2,cases[z][2]);write32(0xB000,0x123456);
        word(g_ram,0x8000,16);word(g_ram,0x8008,0x8100);
        for(unsigned i=0;i<4;i++)word(g_ram,0x9008+i*2,2);
        v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
        v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
        if(cases[z][4])v.reg[11]=3;
        v.cram[1]=0xEEE;v.cram[2]=0xE;
        memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);
        s3_video_set_world_cell(deformed_cell);s_world_publish=NULL;
        s_ix_overlay_seen=0;test_atlas_enabled=test_private_planes=0;
        int undeformed=(int)cases[z][3];
        for(int phase=0;phase<2;++phase) {
            /* As in the real spring capture, the RAM camera is ahead of
             * the scroll/SAT currently installed by VBlank. */
            word(g_ram,0xEE80,(unsigned)(66+phase*4));
            word(g_ram,0xEE84,(unsigned)(98+phase*4));word(g_ram,0xFE04,phase+1);
            word(v.vram,0xF000,(unsigned)(-64-phase*4));v.vsram[0]=(uint16_t)(100+phase*4);
            if(cases[z][4])for(unsigned y=1;y<224;++y)
                word(v.vram,0xF000+y*4,(unsigned)(-64-phase*4+(int)(y&1)));
            memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.count=1;
            s_build.camera_x=64+phase*4;s_build.camera_y=100+phase*4;
            s_build.sprites[0]=(SceneSprite){40-phase*4,20-phase*4,0x8001,0,0};
            s_visible_count=0;publish_sprites();
            for(int y=0;y<224;++y) {
                scanline(&v,y,native,320,row,398);
                interpolation_capture(&v,y,row,398,320,NULL);
            }
        }
        CHECK(ix_current()->valid && ix_previous()->valid);
        CHECK(interpolate(.5,half,398,224));
        int left=undeformed?77:75,top=undeformed?18:20;
        for(int y=15;y<30;++y)for(int x=72;x<88;++x)
            CHECK((half[y*398+x]==0xFFFFFFFFu)==(x>=left && x<left+8 && y>=top && y<top+8));
        /* Deformed LZ and the excluded AIZ phases keep the non-plane
         * camera; their scroll deformation is not an actor offset. */
        CHECK(ix_current()->context.fg_x==(undeformed?68:70));
        CHECK(ix_current()->context.fg_y==(undeformed?104:102));
        s3_video_set_world_cell(NULL);interpolation_configure(0);CHECK(configure("off"));
    }
}
/* Original actor deletion is simulated here; render ownership must survive
 * that boundary without keeping a guest slot or borrowing overwritten art. */
static void test_aiz_wave_original_art(void)
{
    uint8_t compressed[]={0,1,0x87,0x71,0,0xFF,0},decoded[32];
    CHECK(art_nem(compressed,sizeof compressed,decoded,sizeof decoded)==32);
    for(unsigned i=0;i<32;++i)CHECK(decoded[i]==0x77);
    compressed[0]=128;CHECK(art_nem(compressed,sizeof compressed,decoded,sizeof decoded)==32);
    for(unsigned y=0;y<8;++y)for(unsigned x=0;x<4;++x)CHECK(decoded[y*4+x]==(y&1?0:0x77));
    CHECK(!art_nem(compressed,sizeof compressed-1,decoded,sizeof decoded));
    CHECK(!art_nem(compressed,sizeof compressed,decoded,sizeof decoded-1));
    static GVDP v;uint32_t native[320]={0},row[796];
    CHECK(configure("off"));CHECK(configure("fit"));width(796,224,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);presentation_reset();
    g_ram[0xF600]=12;write32(0xB000,0x123456);word(g_ram,0x8000,64);word(g_ram,0x8008,0x8100);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xEEE;v.cram[2]=0xE;v.cram[3]=0xEE;
    /* Tile4DE was transparent in the wave, then gets Knuckles' pixels. */
    memset(s_aiz_wave_art,0,sizeof s_aiz_wave_art);s_aiz_wave_art_ready=s_aiz_wave_art_attempted=1;
    s_aiz_wave_art[(0x4DE - 0x3D1)*32]=0x10;
    memset(v.vram+0x4DE*32,0x33,32);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.count=2;s_build.code[1]=S3_AIZ_WAVE;
    s_build.sprites[0]=(SceneSprite){-8,0,0x4DE,0,2,256,1};
    s_build.sprites[1]=(SceneSprite){8,0,0x4DE,0,2,256,1};
    publish_sprites();scanline(&v,0,native,320,row,796);
    CHECK(row[230]==0xFFFFFFFFu && row[231]!=0xFFFFFF00u);
    CHECK(row[246]==0xFFFFFF00u); /* native center keeps installed art */
    /* The pose/pixel ownership survives a new guest pose and art upload. */
    g_ram[0xB022]=99;memset(v.vram+0x4DE*32,0x22,32);
    scanline(&v,0,native,320,row,796);
    CHECK(row[230]==0xFFFFFFFFu && row[246]==0xFFFF0000u);
    CHECK(!memcmp(&s_display_frame.sprites[0],&s_build.sprites[0],sizeof(SceneSprite)));
    s_aiz_wave_art_ready=s_aiz_wave_art_attempted=0;CHECK(configure("off"));
}
static void test_aiz_plane_retirement(void)
{
    static GVDP v;static uint32_t native[320],row[796],half[796*224];
    CHECK(configure("off"));interpolation_configure(0);CHECK(configure("fit"));width(796,224,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);presentation_reset();
    s_world_publish=NULL;s_actor_overlay=NULL;test_atlas_enabled=0;s_actor_interpolation_blocked=0;
    g_ram[0xF600]=12;write32(0xB000,0x123456);word(g_ram,0x8000,64);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEEAA,0x7FF);word(g_ram,0xEE80,1600);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xE;v.cram[3]=0xE0;v.cram[7]=0xE00;
    word(v.vram,0xF000,(uint16_t)-1600);
    /* Minimal original-style mapping frames; the production path uses the
     * owned ROM's complete body, propeller and exhaust mapping tables. */
    for(unsigned frame=0;frame<7;++frame) {
        unsigned offset=16+frame*8;word(g_rom,S3_AIZ_PLANE_MAP+frame*2,offset);
        word(g_rom,S3_AIZ_PLANE_MAP+offset,1);g_rom[S3_AIZ_PLANE_MAP+offset+2]=0;
        g_rom[S3_AIZ_PLANE_MAP+offset+3]=0;word(g_rom,S3_AIZ_PLANE_MAP+offset+4,frame);
        word(g_rom,S3_AIZ_PLANE_MAP+offset+6,0);
    }
    const uint8_t prop[]={0,1,2,3,4,3,2,0xFC},jet[]={0,5,6,0xFC};
    memcpy(g_rom+S3_AIZ_PLANE_PROP_ANIM,prop,sizeof prop);
    memcpy(g_rom+S3_AIZ_PLANE_EXHAUST_ANIM,jet,sizeof jet);
    memset(s_aiz_plane_art,0x11,sizeof s_aiz_plane_art);s_aiz_plane_art_ready=1;
    memset(v.vram+0x529*32,0x11,7*32);
    const unsigned slots[]={0xB1BC,0xB206,0xB250};
    const unsigned code[]={S3_AIZ_PLANE_DEPART,S3_AIZ_PLANE_PROP,S3_AIZ_PLANE_EXHAUST};
    const unsigned frame[]={0,3,5};
    word(g_ram,0xAC00,6);word(g_ram,0xFE04,100);
    for(unsigned n=0;n<3;++n) {
        unsigned o=slots[n];word(g_ram,0xAC02+n*2,o);write32(o,code[n]);
        write32(o+12,S3_AIZ_PLANE_MAP);word(g_ram,o+10,0x529);
        word(g_ram,o+16,35+(n==1?56:n==2?24:0));word(g_ram,o+20,281+(n==1?4:n==2?24:0));
        g_ram[o+0x22]=(uint8_t)frame[n];g_ram[o+0x23]=(uint8_t)(n==1?4:0);
        if(n)word(g_ram,o+0x46,slots[0]);
    }
    word(g_ram,slots[0]+0x1A,0xC0);
    capture_objects();CHECK(s_build.aiz_plane.phase==1 && s_build.aiz_plane.mask==7);
    CHECK(s_build.count==3 && s_build.aiz_plane.object[0].x==-93);
    publish_sprites();
    /* Owned fractional snapshots can interpolate the retirement handover. */
    interpolation_configure(1);s_ix_overlay_seen=0;
    for(int y=0;y<224;++y){scanline(&v,y,native,320,row,796);interpolation_capture(&v,y,row,796,320,NULL);}
    for(unsigned n=0;n<3;++n)write32(slots[n],0);
    word(g_ram,0xAC00,0);word(g_ram,0xFE04,101);
    static uint8_t guest_before[65536];memcpy(guest_before,g_ram,sizeof guest_before);
    capture_objects();publish_sprites();
    CHECK(!memcmp(guest_before,g_ram,sizeof guest_before));
    CHECK(s_build.aiz_plane.phase==2 && s_build.aiz_plane.object[0].x==-97);
    CHECK(s_build.aiz_plane.y_velocity==0xB0 && s_build.aiz_plane.y_fraction==0xB000);
    CHECK(s_build.aiz_plane.object[1].frame==2 && s_build.aiz_plane.object[2].frame==6);
    CHECK(s_build.count==3 && s_build.sprites[0].hud==5);
    AizPlanePose invalid_pose=s_build.aiz_plane;
    invalid_pose.mask=8;CHECK(!aiz_plane_valid(&invalid_pose));invalid_pose=s_build.aiz_plane;
    invalid_pose.object[1].cursor=6;CHECK(!aiz_plane_valid(&invalid_pose));invalid_pose=s_build.aiz_plane;
    invalid_pose.y_velocity=0xC1;CHECK(!aiz_plane_valid(&invalid_pose));
    /* The reused VRAM tile now has unrelated blue pixels. Retiring art is
     * decoded from the original ROM, with the current row's native palette. */
    memset(v.vram+0x529*32,0x77,7*32);
    for(int y=0;y<224;++y){scanline(&v,y,native,320,row,796);interpolation_capture(&v,y,row,796,320,NULL);}
    CHECK(ix_current()->valid && ix_previous()->valid);
    SceneFrame before=s_build;AizPlanePose selected=s_display_frame.aiz_plane;
    GVDP device=v;CHECK(interpolate(.5,half,796,224));
    CHECK(half[153*796+143]==0xFFFF0000u && half[153*796+142]!=0xFFFF0000u);
    CHECK(!memcmp(&before,&s_build,sizeof before) && !memcmp(&device,&v,sizeof v));
    CHECK(!memcmp(guest_before,g_ram,sizeof guest_before));
    CHECK(!memcmp(&selected,&s_display_frame.aiz_plane,sizeof selected));
    for(int x=238;x<558;++x)CHECK(half[153*796+x]!=0xFFFF0000u);
    interpolation_configure(0);scanline(&v,0,native,320,row,796);
    scanline(&v,153,native,320,row,796);CHECK(row[141]==0xFFFF0000u);
    v.cram[1]=6;scanline(&v,153,native,320,row,796);CHECK(row[141]==0xFF770000u);v.cram[1]=14;
    /* Both supported state paths own the complete current pose. Invalid
     * compact metadata is rejected before any part is applied. */
    size_t bytes=presentation_state_save(NULL,0);uint8_t *blob=(uint8_t*)malloc(bytes);CHECK(blob);
    CHECK(presentation_state_save(blob,bytes)==bytes);
    size_t at=sizeof(unsigned)+sizeof(int)+sizeof(double)+offsetof(SceneFrame,aiz_plane)-offsetof(SceneFrame,count);
    unsigned phase=0;memcpy(&phase,blob+at,sizeof phase);unsigned invalid=3;
    memcpy(blob+at,&invalid,sizeof invalid);CHECK(!presentation_state_load(blob,bytes,1));
    CHECK(s_build.aiz_plane.phase==2);memcpy(blob+at,&phase,sizeof phase);
    memset(&s_build.aiz_plane,0,sizeof s_build.aiz_plane);CHECK(presentation_state_load(blob,bytes,1));
    CHECK(s_build.aiz_plane.phase==2 && s_build.aiz_plane.object[0].x==-97);free(blob);
    S3StateIO measure={0};measure.ok=1;s3_video_state(&measure);
    blob=(uint8_t*)malloc(measure.pos);CHECK(blob);
    S3StateIO io={blob,measure.pos,0,0,1};s3_video_state(&io);CHECK(io.ok);
    memset(&s_build.aiz_plane,0,sizeof s_build.aiz_plane);
    io=(S3StateIO){blob,measure.pos,0,2,1};s3_video_state(&io);CHECK(io.ok);
    CHECK(s_build.aiz_plane.phase==2 && s_build.aiz_plane.object[0].x==-97);free(blob);
    /* Original mapping bounds decide retirement, rather than a frame count. */
    unsigned ticks=0;
    while(s_build.aiz_plane.phase && ticks++<100) {
        word(g_ram,0xFE04,102+ticks);capture_objects();
    }
    CHECK(!s_build.aiz_plane.phase && !s_build.count);
    /* Video Off and native-only FPS cannot acquire a retiring plane. */
    CHECK(configure("off"));s_capture_frame=&s_ix_build;s_capture_readonly=1;
    capture_objects();CHECK(!s_ix_build.aiz_plane.phase);s_capture_frame=&s_build;s_capture_readonly=0;
    s_aiz_plane_art_ready=0;
}
static void test_blue_spheres(void)
{
    GVDP v={0};M68KState cpu_before=g_cpu;
    /* Draw_SSSprites reads the 32x32 board at $8000 in S3, and at
     * SStage_layout_buffer+$100 ($F100) in S&K/lock-on. Keep the fixture's
     * source addresses independent of the renderer constants. */
#ifdef SONIC3_STANDALONE
    const unsigned native_board=0x8000;
#else
    const unsigned native_board=0xF100;
#endif
    /* Split GET/PERFECT banners must leave the whole canvas despite their
     * original +/-192px endpoint; only anchors move, never glyph spacing. */
    for(int canvas=320;canvas<=1600;canvas+=320) {
        int x,left,right,second;
        CHECK(ss_banner_x(0xA57B,132,96,canvas,1,&x));CHECK(x==(canvas-320)/2+132);
        CHECK(ss_banner_x(0xA57B,-60,96,canvas,1,&left));CHECK(left+32<=0);
        CHECK(ss_banner_x(0xA583,356,96,canvas,1,&right));CHECK(right>=canvas);
        CHECK(ss_banner_x(0xA55F,32,96,canvas,0,&left));
        CHECK(ss_banner_x(0xA565,64,96,canvas,0,&second));CHECK(second-left==32);
        /* Right GET arrow wraps to -96 in the native 9-bit SAT. */
        CHECK(ss_banner_x(0xAEF8,-96,96,canvas,0,&right));CHECK(right>=canvas);
        CHECK(!ss_banner_x(0xC589,72,8,canvas,0,&x));
    }
    /* Blue Spheres' forward and inverse projections agree on the same
     * surface, including expanded margins. Behind-horizon points are not
     * mistaken for the near intersection. */
    for(int stretch=1;stretch<=6;++stretch)for(int z=0;z<5;++z)for(int x=-3;x<=3;++x) {
        double px,py,d;
        CHECK(ss_project(x,z,stretch,&px,&py,&d));
        SSPoint p=ss_intersect(px,py,stretch);
        CHECK(fabs(p.x-x)<.0001 && fabs(p.z-z)<.0001 && fabs(p.depth-d)<.0001);
    }
    CHECK(!ss_intersect(0,0,1).depth);
    CHECK(ss_intersect(-790,200,5).depth>0);
    double px,py,depth;
    CHECK(ss_project(0,0,1,&px,&py,&depth));
    CHECK(fabs(px)<.001 && fabs(py-(112+ss_focal*ss_ground_lift/ss_distance))<.001);
    /* Original stationary checker boundary: the first lower quadrant is
     * row 163, independent of the expanded canvas width. */
    CHECK(py>162 && py<163);
    CHECK(ss_project(2,1,1,&px,&py,&depth));
    CHECK(fabs(px-155)<3);
    CHECK(!ss_project(100,0,1,&px,&py,&depth));
    /* Full native board, more than 80 host spheres, and no guest writes.
     * Test without copyrighted assets using synthetic mappings/art. */
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    write32(SS_EXTRA+16,0x1000);word(g_ram,SS_EXTRA+20,0x4002);
    for(unsigned i=0;i<16;++i)word(g_rom,0x1000+i*2,32);
    word(g_rom,0x1020,1);g_rom[0x1022]=240;g_rom[0x1023]=15;
    word(g_rom,0x1024,0);word(g_rom,0x1026,65520);
    memset(v.vram+64,0x11,512);memset(g_ram+native_board,2,1024);
#ifdef SONIC3_STANDALONE
    /* Unrelated S3 RAM at the lock-on address must not replace its board. */
    g_ram[0xF100]=2;
#endif
    g_ram[0xF600]=0x34;ss_capture();
    static uint8_t before[65536];memcpy(before,g_ram,sizeof before);
    ss_begin(&v,1603);CHECK(ss_ready && ss_count>80 && ss_margin_count>80);
    CHECK(!memcmp(before,g_ram,sizeof before));
    CHECK(ss_texture[2][0][32*64+32]==33);
    write16(0xE422,512);ss_begin(&v,1603);CHECK(ss_x==0); /* no mixed publication */
    ss_capture();ss_begin(&v,1603);CHECK(ss_x==2);
    ss_begin(&v,398);CHECK(ss_ready && ss_width==398);
    ss_begin(&v,320);CHECK(ss_ready && ss_width==320);
    /* A collected contact marker still has the original blue artwork.
     * The guest changes it to red later; host visibility must not shorten
     * that grace period, including during a turn. */
    memset(g_ram+native_board,0,1024);word(g_ram,0xE422,0);word(g_ram,0xE424,0);
    write32(SS_EXTRA+10*8,0x1000);word(g_ram,SS_EXTRA+10*8+4,0x4002);
    write32(SS_EXTRA+1*8,0x1000);word(g_ram,SS_EXTRA+1*8+4,0x0002);
    uint32_t contact_blue[796],contact_grace[796],contact_palette[64]={0};
    contact_palette[33]=0xFF4488EE;contact_palette[1]=0xFFEE4444;
    g_ram[native_board]=2;ss_capture();ss_begin(&v,796);CHECK(ss_count==1);
    ss_scanline(&v,155,contact_blue,796,contact_palette,contact_palette,0);
    CHECK(contact_blue[398]==contact_palette[33]);
    g_ram[native_board]=10;memcpy(before,g_ram,sizeof before);
    ss_capture();ss_begin(&v,796);CHECK(ss_count==1 && ss_spheres[0].kind==10);
    ss_scanline(&v,155,contact_grace,796,contact_palette,contact_palette,0);
    CHECK(!memcmp(contact_blue,contact_grace,sizeof contact_blue));
    CHECK(!memcmp(before,g_ram,sizeof before));
    g_ram[native_board]=1;ss_capture();ss_begin(&v,796);
    ss_scanline(&v,155,contact_grace,796,contact_palette,contact_palette,0);
    CHECK(contact_grace[398]==contact_palette[1]);
    /* Render_Sprites precedes Draw_SSSprites in the original, so its
     * earlier character entry wins even over a near contact sphere. */
    unsigned saved_sat=v.reg[5];v.reg[5]=0x7C;
    memset(v.vram+0xF800,0,8);word(v.vram,0xF800,128+160);
    word(v.vram,0xF804,0x2780);word(v.vram,0xF806,128+156);
    memset(v.vram+0x780*32,0x33,32);contact_palette[19]=0xFF00FF00;
    g_ram[native_board]=2;word(g_ram,0xE424,32);g_ram[0xE426]=0x80;
    ss_capture();ss_begin(&v,796);
    CHECK(ss_count==1 && ss_spheres[0].depth<ss_distance);
    ss_scanline(&v,160,contact_grace,796,contact_palette,contact_palette,0);
    CHECK(contact_grace[398]==contact_palette[19]);
    /* A ground shadow stays beneath a contact sphere. The character keeps
     * its native priority above both; uncovered ground is still shaded. */
    uint32_t contact_shadow[64];memcpy(contact_shadow,contact_palette,sizeof contact_shadow);
    contact_palette[56]=0xFF886644;contact_palette[60]=0xFFAA8844;
    contact_shadow[56]=0xFF443322;contact_shadow[60]=0xFF554422;
    contact_shadow[33]=0xFF224477;v.reg[12]=9;
    ss_scanline(&v,160,contact_grace,796,contact_palette,contact_shadow,0);
    uint32_t sphere_in_front=contact_grace[392];
    v.vram[0xF803]=1;word(v.vram,0xF808,128+160);
    word(v.vram,0xF80C,0xE781);word(v.vram,0xF80E,128+154);
    memset(v.vram+0x781*32,0xFF,32);
    ss_scanline(&v,160,contact_grace,796,contact_palette,contact_shadow,0);
    CHECK(contact_grace[392]==sphere_in_front);
    CHECK(contact_grace[398]==contact_palette[19]);
    g_ram[native_board]=0;ss_capture();ss_begin(&v,796);
    ss_scanline(&v,160,contact_grace,796,contact_palette,contact_shadow,0);
    CHECK(contact_grace[392]==contact_shadow[56] || contact_grace[392]==contact_shadow[60]);
    memset(v.vram+0xF808,0,8);memset(v.vram+0x781*32,0,32);v.reg[12]=0;
    memset(v.vram+0xF800,0,8);memset(v.vram+0x780*32,0,32);v.reg[5]=(uint8_t)saved_sat;
    /* Preserve the original mapping-center registration while moving,
     * turning and resizing. Opaque distance-frame radii vary; aligning their
     * bottoms instead moves the art relative to the fixed character. */
    uint32_t checker[1600],checker_colors[64]={0};
    checker_colors[56]=0xFF00FFFF;checker_colors[60]=0xFFFF00FF;
    for(unsigned turn=0;turn<8;++turn)for(unsigned motion=0;motion<3;++motion)
    for(int canvas=320;canvas<=1600;canvas+=320) {
        double angle=turn*6.2831853071795864769/8;
        int ix=(int)round(-2*sin(angle)),iy=(int)round(-2*cos(angle));
        memset(g_ram+native_board,0,1024);
        g_ram[native_board+((unsigned)iy&31)*32+((unsigned)ix&31)]=2;
        word(g_ram,0xE422,motion*32);word(g_ram,0xE424,motion*16);g_ram[0xE426]=(uint8_t)(turn*32);
        ss_capture();ss_begin(&v,canvas);CHECK(ss_ready && ss_count>=1);
        double dx=ix-ss_x,dy=iy-ss_y;
        CHECK(ss_project(dx*ss_cos-dy*ss_sin,-dx*ss_sin-dy*ss_cos,ss_stretch,&px,&py,&depth));
        /* Very wide views can see the periodic board again. Select this
         * cell's nearest projected copy, not an arbitrary depth-sort slot. */
        const SSSphere *sphere=NULL;double nearest=1e30;
        for(unsigned n=0;n<ss_count;++n) {
            double distance=fabs(ss_spheres[n].x+ss_spheres[n].w*.5-(px+(canvas-1)*.5));
            if(distance<nearest){nearest=distance;sphere=&ss_spheres[n];}
        }
        CHECK(sphere!=NULL);
        CHECK(fabs(sphere->x+sphere->w*.5-(px+(canvas-1)*.5))<=.501);
        CHECK(fabs(sphere->y+sphere->h*.5-(py-5))<=.501);
        /* Render the four quadrants around this object's board position.
         * Opposite quadrants must match and adjacent ones must differ. This
         * checks the actual checkerboard phase, not just projection algebra. */
        unsigned count=ss_count;ss_count=0;
        for(int qy=0;qy<2;++qy)for(int qx=0;qx<2;++qx) {
            double wx=ix+(qx?.1:-.1)-ss_x,wy=iy+(qy?.1:-.1)-ss_y;
            CHECK(ss_project(wx*ss_cos-wy*ss_sin,-wx*ss_sin-wy*ss_cos,ss_stretch,&px,&py,&depth));
            int col=(int)floor(px+(canvas-1)*.5+.5),row=(int)floor(py+.5);
            CHECK(col>=0 && col<canvas && row>=32 && row<224);
            ss_scanline(&v,row,checker,canvas,checker_colors,checker_colors,0);
            unsigned parity=(ix-(qx==0)+iy-(qy==0))&1;
            CHECK(checker[col]==checker_colors[parity?60:56]);
        }
        ss_count=count;
    }
    CHECK(!memcmp(&cpu_before,&g_cpu,sizeof g_cpu));
    /* Widescreen uses the corrected projection by default. Native Off and
     * a 320-pixel canvas retain the exact completed native composition. */
    CHECK(configure("32:9"));width(796,224,320,224);
    g_ram[0xF600]=0x34;v.reg[1]=64;v.reg[12]=8;
    v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.cram[56]=14;v.cram[60]=0xE0;s3_video_vblank();
    uint32_t native[320],out[796];
    for(unsigned x=0;x<320;++x)native[x]=0xFF123456;
    native_row_calls=0;
    scanline_lazy(&v,0,320,out,796,test_native_row,native,NULL);
    scanline_lazy(&v,180,320,out,796,test_native_row,native,NULL);
    CHECK(ss_ready && native_row_calls==0);
    CHECK(out[0]==0xFFFF0000 || out[0]==0xFF00FF00);
    /* Stage skies inherit SHI priority even where plane A is transparent.
     * Native A coverage extends across the panorama without repeating HUD. */
    v.reg[16]=0x11;v.cram[1]=0xEEE;memset(v.vram+32,0x11,32);
    for(unsigned x=0;x<64;++x) {
        word(v.vram,0xC000+x*2,0x8000);
        word(v.vram,0xE000+x*2,1);
    }
    scanline_lazy(&v,0,320,out,796,test_native_row,native,NULL);
    for(unsigned x=0;x<796;++x)CHECK(out[x]==0xFFFFFFFFu);
    /* The native exit keeps the last board until SHI display retirement. */
    g_ram[0xF600]=0x0C;ss_capture();
    scanline_lazy(&v,0,320,out,796,test_native_row,native,NULL);
    CHECK(s_frame_special && ss_latched && ss_ready);
    CHECK(configure("off") && !enabled());native_row_calls=0;
    scanline_lazy(&v,180,320,out,796,test_native_row,native,NULL);
    CHECK(native_row_calls==1 && out[0]==0xFF000000 && out[238]==native[0]);
    CHECK(configure("fit") && width(320,224,320,224)==320);
    native_row_calls=0;scanline_lazy(&v,0,320,out,320,test_native_row,native,NULL);
    CHECK(native_row_calls==1 && !memcmp(out,native,sizeof native) && !ss_ready);
    /* The native priority-one HUD icon covers plane A where they overlap. */
    memset(&v,0,sizeof v);v.reg[2]=0x30;v.reg[5]=0x7C;
    word(v.vram,0xF800,128+8);v.vram[0xF802]=10;
    word(v.vram,0xF804,0xC589);word(v.vram,0xF806,128+72);
    memset(v.vram+0x589*32,0x33,9*32);
    for(unsigned x=0;x<40;++x)word(v.vram,0xC000+(x+40)*2,2);
    memset(v.vram+64,0x22,32);
    uint32_t hud_colors[64]={0};hud_colors[2]=0xFF112233;hud_colors[35]=0xFFABCDEF;
    ss_count=0;ss_ready=1;ss_color_phase=0;ss_clear=0;
    ss_scanline(&v,10,out,796,hud_colors,hud_colors,0);
    CHECK(out[72]==hud_colors[35] && out[79]==hud_colors[35]);
    /* Retained native actors honor the existing private atlas and palette
     * contract in the projected stage, independently of the sphere artwork. */
    memset(v.vram+0xF800,0,8);word(v.vram,0xF800,128+80);
    word(v.vram,0xF804,0x4001);word(v.vram,0xF806,128+100);v.vram[0xF802]=128;
    memset(test_atlas,0,sizeof test_atlas);memset(test_atlas+32,0x11,32);
    memset(v.vram+32,0x22,32);test_atlas_enabled=test_private_planes=1;
    uint32_t colors[64]={0};colors[33]=0xFFFF0000;colors[34]=0xFF0000FF;
    memset(out,0,sizeof out);ss_native_sprites(&v,80,out,796,colors,colors,1);
    CHECK(!out[337] && !out[346]);
    for(unsigned x=338;x<346;++x)CHECK(out[x]==0xFF00FF00);
    test_atlas_enabled=test_private_planes=0;
    interpolation_reset();CHECK(!ss_latched && !ss_ready);
}

static void test_row_plane_colors(void)
{
    static uint8_t tiles[2048];
    uint32_t palettes[2][64];
    for(unsigned n=0;n<2048;++n)tiles[n]=(uint8_t)(n%4);
    tiles[2047]=255;test_plane_color_tiles=tiles;
    for(unsigned n=0;n<GVDP_EXT_LINES*16;++n) {
        test_row_colors[0][n]=(uint16_t)((n*0x222u)&0xEEEu);
        test_row_colors[1][n]=(uint16_t)(((47u-n)*0x222u^0x202u)&0xEEEu);
    }
    for(unsigned n=0;n<64;++n){palettes[0][n]=0xFF123400u+n;palettes[1][n]=0xFF567800u+n;}
    const int rows[]={0,79,111,112,223};
    const unsigned ids[]={0,1,2,3,7,31,63,2047};
    PlaneColorRow colors;
    for(unsigned r=0;r<sizeof rows/sizeof *rows;++r) {
        plane_color_row_init(&colors);
        for(unsigned flags=0;flags<16;++flags)for(unsigned t=0;t<sizeof ids/sizeof *ids;++t)
            for(unsigned pixel=0;pixel<64;++pixel) {
                uint16_t attr=(uint16_t)(ids[t]|((flags&3u)<<13)|((flags&4u)?0x1800u:0)|((flags&8u)?0x8000u:0));
                const uint32_t *palette=palettes[(pixel+t)&1u];
                CHECK(plane_color_row(&colors,rows[r],attr,pixel,palette)==plane_color(rows[r],attr,pixel,palette));
            }
    }
    test_plane_color_tiles=NULL;plane_color_row_init(&colors);
    for(unsigned pixel=0;pixel<64;++pixel)
        CHECK(plane_color_row(&colors,0,1,pixel,palettes[0])==palettes[0][pixel]);
}
#include "sonic3_aiz_join_test.inc"
static void test_mhz_capsule_waiting_pose(void)
{
#ifndef SONIC3_STANDALONE
    static SceneFrame scene;static uint8_t before[65536];
    uint32_t out[798],palette[64]={0};
    memset(&scene,0,sizeof scene);scene.scene=1;scene.world_tag=0x702;
    memset(s_world_frame,0,sizeof s_world_frame);s_world_frame[0xFE10]=7;s_world_frame[0xFE11]=1;
    longword(s_world_frame,0xB128,0x76164);
    s_frame_level=1;s_frame_zone=7;s_frame_act=1;s_display=&scene;
    s_camera=0x4420;s_camera_y=0x280;
    word(g_rom,S3_CAPSULE_MAP,24);word(g_rom,S3_CAPSULE_MAP+10,32);
    word(g_rom,S3_CAPSULE_MAP+24,1);g_rom[S3_CAPSULE_MAP+26]=252;
    g_rom[S3_CAPSULE_MAP+27]=0;word(g_rom,S3_CAPSULE_MAP+28,0);word(g_rom,S3_CAPSULE_MAP+30,65532);
    word(g_rom,S3_CAPSULE_MAP+32,1);g_rom[S3_CAPSULE_MAP+34]=0;
    g_rom[S3_CAPSULE_MAP+35]=0;word(g_rom,S3_CAPSULE_MAP+36,1);word(g_rom,S3_CAPSULE_MAP+38,65532);
    memset(&s_native_art_cache[4],0,sizeof s_native_art_cache[4]);
    s_native_art_cache[4].attempted=s_native_art_cache[4].ready=1;
    memset(s_native_art_cache[4].pixels,0x11,32);memset(s_native_art_cache[4].pixels+32,0x22,32);
    palette[1]=0xFFFF0000;palette[2]=0xFF00FF00;
    if(s_priority_capacity<796){s_priority=realloc(s_priority,796);CHECK(s_priority);s_priority_capacity=796;}
    memcpy(before,s_world_frame,sizeof before);
    for(unsigned test=0;test<5;++test) {
        for(unsigned x=0;x<798;++x)out[x]=0xDEADBEEF;
        memset(s_priority,0,796);
        s_camera=test==2?0x45C0:test==3?0x46C0:0x4420;
        if(test==4)memset(s_priority,2,796); /* real sprites keep priority */
        int line=test==1?124:156;
        boss_capsule_preview_scanline(line,out+1,796,238,palette);
        int px=238+0x4640-s_camera-4;
        for(int x=0;x<796;++x) {
            int drawn=test!=2 && test!=4 && x>=px && x<px+8 && (x<238 || x>=558);
            CHECK(out[x+1]==(drawn?palette[test==1?2:1]:0xDEADBEEF));
        }
        CHECK(out[0]==0xDEADBEEF && out[797]==0xDEADBEEF);
        CHECK(!memcmp(before,s_world_frame,sizeof before));
    }
    CHECK(boss_capsule_preview_needed(s_world_frame,&scene));
    scene.count=1;scene.sprites[0].slot=5u<<8;CHECK(!boss_capsule_preview_needed(s_world_frame,&scene));scene.count=0;
    longword(s_world_frame,0xB128,0x75FD4);CHECK(!boss_capsule_preview_needed(s_world_frame,&scene));
    longword(s_world_frame,0xB128,0x85668);longword(s_world_frame,0xB15C,0x761B2);CHECK(boss_capsule_preview_needed(s_world_frame,&scene));
    longword(s_world_frame,0xB15C,0x761B0);CHECK(!boss_capsule_preview_needed(s_world_frame,&scene));
    longword(s_world_frame,0xB128,0x761E8);s_world_frame[0xFE11]=0;CHECK(!boss_capsule_preview_needed(s_world_frame,&scene));
    s_world_frame[0xFE10] = 5;
    s_world_frame[0xFE11] = 1;
    scene.world_tag = 0x502;
    longword(s_world_frame, 0xB128, 0x85668);
    longword(s_world_frame, 0xB15C, 0x71D80);
    CHECK(boss_capsule_preview_needed(s_world_frame, &scene));
    longword(s_world_frame, 0xB128, 0x8488A);
    longword(s_world_frame, 0xB15C, 0x71D9E);
    CHECK(boss_capsule_preview_needed(s_world_frame, &scene));
    scene.count = 1;
    CHECK(!boss_capsule_preview_needed(s_world_frame, &scene));
    scene.count = 0;
    longword(s_world_frame, 0xB15C, 0x71D80);
    CHECK(!boss_capsule_preview_needed(s_world_frame, &scene));
    memset(&s_native_art_cache[4],0,sizeof s_native_art_cache[4]);s_display=NULL;
#endif
}
#ifndef SONIC3_STANDALONE
static unsigned mhz_band_foreground;
static int mhz_band_cell(const uint8_t *ram,int x,int y,int background,uint16_t *cell)
{
    (void)ram;(void)x;(void)y;*cell=background?2:mhz_band_foreground;return 1;
}
#endif
static void test_mhz_arena_installed_band(void)
{
#ifndef SONIC3_STANDALONE
    static GVDP v,untouched;static uint8_t before[65536];
    uint32_t native[320],out[798];
    CHECK(configure("off"));CHECK(configure("32:9"));width(796,224,320,224);
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    g_ram[0xF600]=12;g_ram[0xF711]=1;word(g_ram,0xFE10,0x701);write32(0xB000,0x1234);
    word(g_ram,0x8000,160);word(g_ram,0x8002,8);word(g_ram,0x8008,0x8100);
    word(g_ram,0xEE80,0x4180);word(g_ram,0xEE84,0x280);word(g_ram,0xEE90,0x180);
    word(g_ram,0xEEC0,8);word(g_ram,0xEEC2,24);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[11]=3;v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.vsram[0]=0x280;v.vsram[1]=0x180;
    memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);
    memset(v.vram+96,0x33,32);memset(v.vram+128,0x44,32);memset(v.vram+160,0x55,32);
    v.cram[1]=0xE;v.cram[2]=0xE0;v.cram[3]=0xE00;v.cram[4]=0xEEE;v.cram[5]=0xEE0;
    for(unsigned n=0;n<4;++n){word(g_ram,0x9008+n*2,2);word(g_ram,0x9010+n*2,3);}
    for(unsigned n=0;n<64*32;++n){word(v.vram,0xC000+n*2,1);word(v.vram,0xE000+n*2,(n&1)?4:5);}
    for(unsigned y=0;y<224;++y){word(v.vram,0xF000+y*4,(uint16_t)-3);word(v.vram,0xF002+y*4,(uint16_t)-5);}
    memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
    memcpy(v.vram+0xF800,g_ram+0xF800,640);s3_video_set_world_cell(mhz_band_cell);
    for(unsigned fg=0;fg<2;++fg)for(unsigned active=0;active<4;++active) {
        mhz_band_foreground=fg;
        g_ram[0xEED2]=(active&1)?255:0;g_ram[0xEED3]=(active&2)?255:0;
        memcpy(before,g_ram,sizeof before);memcpy(&untouched,&v,sizeof v);
        for(unsigned row=0;row<3;++row) {
            int line=row==0?0:row==1?47:48;
            out[0]=out[797]=0xDEADBEEF;scanline(&v,line,native,320,out+1,796);
            for(int x=0;x<796;++x) {
                int a=line<48 && (active&1);
                int b=line<48 && (active&2);
                int bx=x-238+5;
                uint32_t expected=a?0xFFFF0000u:fg?0xFF00FF00u:
                    b?(((bx>>3)&1)?0xFFFFFFFFu:0xFF00FFFFu):0xFF0000FFu;
                CHECK(out[x+1]==expected);
            }
            CHECK(out[0]==0xDEADBEEF && out[797]==0xDEADBEEF);
        }
        CHECK(!memcmp(before,g_ram,sizeof before) && !memcmp(&untouched,&v,sizeof v));
    }
    /* Retirement and other acts keep their ordinary world, even if an
     * unrelated event happens to leave these scratch bytes nonzero. */
    mhz_band_foreground=1;g_ram[0xEED2]=g_ram[0xEED3]=255;
    word(g_ram,0xEEC2,36);scanline(&v,0,native,320,out+1,796);
    for(int x=0;x<796;++x)CHECK(out[x+1]==0xFF00FF00u);
    word(g_ram,0xEEC2,24);word(g_ram,0xFE10,0x700);
    scanline(&v,0,native,320,out+1,796);
    for(int x=0;x<796;++x)CHECK(out[x+1]==0xFF00FF00u);
    s3_video_set_world_cell(NULL);CHECK(configure("off"));
    for(unsigned x=0;x<320;++x)native[x]=0xFF000000u+x;
    scanline(&v,0,native,320,out,320);CHECK(!memcmp(native,out,sizeof native));
#endif
}
static void test_mhz_arena_canvas_repeats(void)
{
#ifndef SONIC3_STANDALONE
    /* The relative positions of the retiring and incoming formations
     * each advance a few pixels during the guest's 512px camera rebase. */
    const unsigned rows[]={47,40,30,17};
    const int outgoing[]={-12,-20,-33,-49},incoming[]={333,348,371,400};
    for(unsigned n=0;n<4;++n) {
        CHECK(mhz_arena_barrier_x(0x427E,rows[n])==outgoing[n]);
        CHECK(mhz_arena_barrier_x(0x4082,rows[n])==incoming[n]);
        int tail=mhz_arena_barrier_x(0x4082 + 0x200,rows[n]);
        int lead=mhz_arena_barrier_x(0x427E - 0x200,rows[n]);
        CHECK(tail<outgoing[n] && tail>=outgoing[n]-4);
        CHECK(lead>incoming[n] && lead<=incoming[n]+4);
    }
    static SceneFrame frame,original;static GVDP v;static uint8_t before[65536];
    uint32_t expanded[1595],native[1595],palette[64]={0};
    CHECK(configure("off"));CHECK(configure("32:9"));
    s_requested_width=796;s_capture_frame=&frame;frame.scene=1;
    memset(g_ram,0,sizeof g_ram);word(g_ram,0xFE10,0x701);g_ram[0xEED3]=255;
    word(g_ram,0xA80A,0xB128);
    CHECK(mhz_arena_object(0xB128,0x55908,0x557C8));
    CHECK(!mhz_arena_object(0xB172,0x55908,0x557C8));
    CHECK(!mhz_arena_object(0xB128,0x5590A,0x557C8));
    CHECK(!mhz_arena_object(0xB128,0x55908,0x5582E));
    g_ram[0xEEC5]=255;g_ram[0xEED3]=0;CHECK(!mhz_arena_object(0xB128,0x55908,0x557C8));g_ram[0xEED3]=255;
    frame.scene=0;CHECK(!mhz_arena_object(0xB128,0x55908,0x557C8));frame.scene=1;
    s_requested_width=320;CHECK(!mhz_arena_object(0xB128,0x55908,0x557C8));s_requested_width=796;
    memcpy(before,g_ram,sizeof before);memset(&v,0,sizeof v);
    memset(v.vram+0x3AF*32,0x11,128);palette[1]=0xFF123456;
    s_frame_level=1;s_frame_zone=7;s_frame_act=1;s_camera=s_camera_y=0;
    s_interpolating=0;test_atlas_enabled=test_private_planes=0;test_plane_color_tiles=NULL;
    if(s_priority_capacity<1593){s_priority=realloc(s_priority,1593);CHECK(s_priority);s_priority_capacity=1593;}
    const int canvases[]={796,1593};
    for(unsigned c=0;c<2;++c) {
        int canvas=canvases[c],origin=(canvas-320)/2;
        memset(&frame,0,sizeof frame);frame.scene=1;frame.world_tag=0x702;frame.count=3;
        frame.sprites[0]=(SceneSprite){-8,0,0x3AF,5,0,256,SPRITE_MHZ_ARENA<<8};
        frame.sprites[1]=(SceneSprite){-8,0,0x3AF,5,0,256,SPRITE_MHZ_ARENA_COPY<<8};
        frame.sprites[2]=(SceneSprite){313,0,0x3AF,5,0,256,SPRITE_MHZ_ARENA_COPY<<8};
        memcpy(&original,&frame,sizeof original);
        original.count=1;original.sprites[0].slot=1;
        for(int x=0;x<canvas+2;++x)expanded[x]=native[x]=0xDEADBEEF;
        memset(s_priority,0,(size_t)canvas);s_display=&original;
        draw_scene_sprites(&v,0,native+1,canvas,origin,palette);
        memset(s_priority,0,(size_t)canvas);s_display=&frame;
        draw_scene_sprites(&v,0,expanded+1,canvas,origin,palette);
        for(int x=0;x<canvas;++x) {
            int sx=x-origin;
            if(sx>=0 && sx<320)CHECK(expanded[x+1]==native[x+1]);
            else CHECK(expanded[x+1]==((sx>=-8 && sx<0) || (sx>=320 && sx<329)?palette[1]:0xDEADBEEF));
        }
        CHECK(expanded[0]==0xDEADBEEF && expanded[canvas+1]==0xDEADBEEF);
        CHECK(!memcmp(before,g_ram,sizeof before));
    }
    /* Both fixed sleeves stay in view through the camera rebase. The first
     * room has no outgoing sleeve and the final room has no incoming one. */
    uint8_t saved_mapping[10];
    memcpy(saved_mapping,g_rom+0x55908,sizeof saved_mapping);
    word(g_rom,0x55908,2);word(g_rom,0x5590A,1);
    memset(g_rom+0x5590C,0,6);
    memset(&frame,0,sizeof frame);frame.scene=1;frame.world_tag=0x702;
    s_capture_frame=&frame;
    frame.mhz_arena_lap=1;frame.camera_x=0x427E;
    capture_mhz_arena_sleeve(0x3AF,4,0x4238-frame.camera_x,0,24,-238,558);
    CHECK(frame.count==2 && frame.sprites[0].x==-70 && frame.sprites[1].x==442);
    s_display=&frame;s_camera=0x4082;
    memset(s_priority,0,796);memset(expanded,0,796*sizeof *expanded);
    draw_scene_sprites(&v,0,expanded,796,238,palette);
    CHECK(expanded[164]==palette[1] && expanded[676]==palette[1]);
    CHECK(expanded[163]==0 && expanded[172]==0 && expanded[675]==0 && expanded[684]==0);
    frame.count=0;frame.mhz_arena_lap=2;frame.camera_x=0x4082;
    capture_mhz_arena_sleeve(0x3AF,4,0x4238-frame.camera_x,0,24,-238,558);
    CHECK(frame.count==2 && frame.sprites[0].x==-74 && frame.sprites[1].x==438);
    frame.count=0;frame.mhz_arena_lap=1;
    capture_mhz_arena_sleeve(0x3AF,4,438,0,24,-238,558);
    CHECK(frame.count==1 && frame.sprites[0].x==438);
    frame.count=0;frame.mhz_arena_lap=2;frame.mhz_arena_final=1;
    capture_mhz_arena_sleeve(0x3AF,4,-70,0,24,-238,558);
    CHECK(frame.count==1 && frame.sprites[0].x==-70);
    memcpy(g_rom+0x55908,saved_mapping,sizeof saved_mapping);
    /* Native slots retain their native 512px lift. Projected formations
     * have an independent pose and do not interpolate an unrelated slot. */
    static SceneFrame saved_a,saved_b;
    static uint8_t saved_world[65536];
    SceneFrame *a=&ix_previous()->scene,*b=&ix_current()->scene;
    memcpy(&saved_a,a,sizeof saved_a);memcpy(&saved_b,b,sizeof saved_b);
    memcpy(saved_world,ix_current()->context.world,sizeof saved_world);
    int saved_width=ix_current()->width;
    double saved_phase=s_interpolation_phase;
    memset(a,0,sizeof *a);memset(b,0,sizeof *b);
    memset(ix_current()->context.world,0,65536);
    uint8_t *world=ix_current()->context.world;
    unsigned slot=1+(0xB128-0xB000)/0x4A;
    word(world,0xA80A,0xB128);world[0xEED3]=255;
    longword(world,0xB128+12,0x55908);
    b->scene=1;b->world_tag=0x702;ix_current()->width=796;
    s_interpolation_phase=.5;
    for(unsigned code=0;code<2;++code)for(unsigned reverse=0;reverse<2;++reverse) {
        a->code[slot]=b->code[slot]=code?0x557C8:0x5576A;
        a->ox[slot]=reverse?0:506;b->ox[slot]=reverse?506:0;
        a->oy[slot]=50;b->oy[slot]=54;
        SceneSprite moving={0,0,0,0,0,256,(uint16_t)(slot|(SPRITE_MHZ_ARENA<<8))};
        int dx=0,dy=0;presentation_object_delta(&moving,&dx,&dy);
        CHECK(dx==(reverse?3:-3) && dy==-2);
        ix_current()->width=320;dx=dy=0;presentation_object_delta(&moving,&dx,&dy);
        CHECK(dx==0 && dy==-2);ix_current()->width=796;
        word(world,0xA80A,0);dx=dy=0;presentation_object_delta(&moving,&dx,&dy);
        CHECK(dx==0 && dy==-2);word(world,0xA80A,0xB128);
        moving.slot=SPRITE_MHZ_ARENA_COPY<<8;
        dx=dy=0;presentation_object_delta(&moving,&dx,&dy);
        CHECK(dx==0 && dy==0);
    }
    memcpy(a,&saved_a,sizeof *a);memcpy(b,&saved_b,sizeof *b);
    memcpy(world,saved_world,sizeof saved_world);ix_current()->width=saved_width;
    s_interpolation_phase=saved_phase;
    s_display=NULL;s_capture_frame=&s_build;CHECK(configure("off"));
#endif
}
static void test_mhz_custom_publication(void)
{
#ifndef SONIC3_STANDALONE
    static GVDP v,before_video;static uint8_t before_ram[65536];
    uint32_t native[320]={0},out[798];
    CHECK(configure("off"));CHECK(configure("32:9"));
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    memset(&s_mhz_custom,0,sizeof s_mhz_custom);
    s_mhz_custom.attempted=s_mhz_custom.ready=1;
    s_mhz_custom.chunks_size=128;s_mhz_custom.blocks_size=8;
    for(unsigned n=0;n<64;++n)word(s_mhz_custom.chunks,n*2,0x165);
    for(unsigned n=0;n<4;++n)word(s_mhz_custom.blocks,n*2,0x222);
    memset(s_mhz_custom.tiles,0x22,sizeof s_mhz_custom.tiles);
    g_ram[0xF600]=12;g_ram[0xF711]=1;word(g_ram,0xFE10,0x701);
    word(g_ram,0xEEC2,16);word(g_ram,0x8000,128);word(g_ram,0x8002,4);
    for(unsigned row=0;row<32;++row) {
        word(g_ram,0x8008+row*4,0x8100);word(g_ram,0x800A+row*4,0x8180);
    }
    memset(g_ram+0x8100,0x45,128);
    for(unsigned n=0;n<64;++n)word(g_ram,0x2280+n*2,0x165);
    for(unsigned n=0;n<4;++n)word(g_ram,0x9B28+n*2,3);
    memcpy(g_rom+0xA8044,g_ram+0x8000,0x1000);
    word(g_ram,0xFF0E,0x8001);longword(g_ram,0xFF40,0x1A1B38);longword(g_ram,0xFF44,0xFFFF9B2A);
    word(g_ram,0xEE78,1024);word(g_ram,0xEE80,1024);word(g_ram,0xEEAA,0xFFF);
    write32(0xB000,0x1234);
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xE;v.cram[2]=0xE0;v.cram[3]=0xE00;
    memset(v.vram+32,0x11,32);memset(v.vram+96,0x33,32);
    for(unsigned n=0;n<64*32;++n)word(v.vram,0xC000+n*2,1);
    word(v.vram,0xF000,(uint16_t)-1024);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;s_build.world_tag=0x702;
    publish_sprites();memcpy(v.vram+0xF800,g_ram+0xF800,640);
    memcpy(before_ram,g_ram,sizeof g_ram);memcpy(&before_video,&v,sizeof v);
    out[0]=out[797]=0xDEADBEEF;
    scanline(&v,0,native,320,out+1,796);
    CHECK(s_render->mhz_custom && out[0]==0xDEADBEEF && out[797]==0xDEADBEEF);
    for(int x=0;x<796;++x)CHECK(out[x+1]==(x>=s_native_x && x<s_native_x+320?0xFFFF0000u:0xFF00FF00u));
    CHECK(!memcmp(g_ram,before_ram,sizeof g_ram) && !memcmp(&v,&before_video,sizeof v));
    /* Unrelated module work, another layout/act and a completed queue do
     * not acquire this bank. The module's own native source is sufficient
     * after its RAM chunk/block jobs have left the decompression queue. */
    word(g_ram,0xFF0E,0);g_ram[0xFF60]=0x81;longword(g_ram,0xFF64,0x1A26D8);
    CHECK(mhz_custom_pending(g_ram));
    longword(g_ram,0xFF64,0x1B0000);CHECK(!mhz_custom_pending(g_ram));
    g_ram[0xFF60]=0;CHECK(!mhz_custom_pending(g_ram));
    word(g_ram,0xFF0E,1);longword(g_ram,0xFF44,0xFFFF9B28);
    g_ram[0x8009]^=1;CHECK(!mhz_custom_pending(g_ram));g_ram[0x8009]^=1;
    g_ram[0xFE11]=0;CHECK(!mhz_custom_pending(g_ram));
    memset(&s_mhz_custom,0,sizeof s_mhz_custom);CHECK(configure("off"));
#endif
}
int main(int argc,char **argv)
{
    /* Correctness tests retain the complete native-reference comparisons. */
    s_reference_checks=1;
    test_row_plane_colors();
    if(argc==2) {
        FILE *rom=fopen(argv[1],"rb");CHECK(rom);
        CHECK(fread(g_rom,1,sizeof g_rom,rom)==S3_ART_BANK+0x200000u);fclose(rom);
        CHECK(load_menu_map());
        for(unsigned n=0;n<40*28;n++)CHECK((s_menu_map[n]&2047u)<0x29Fu);
        s_menu_map_ready=0;
        load_aiz_art();CHECK(s_aiz_art_ready);
        CHECK(aiz_join_load());
        CHECK(lbz_waiting_load(0));CHECK(lbz_waiting_load(1));
        CHECK(load_aiz_monkey_art());
        /* The miniboss can overwrite both reservations in live VRAM. The
         * expanded view must resolve them from the same original stage art. */
        CHECK(hcz1_secondary_tiles_ready());
        unsigned hcz_terrain=2166136261u;
        for(unsigned n=(HCZ1_STATIC_TERRAIN_TILE-HCZ1_SECONDARY_TILE)*32u;
            n<sizeof s_hcz1_secondary_tiles;++n)
            hcz_terrain=(hcz_terrain^s_hcz1_secondary_tiles[n])*16777619u;
        CHECK(hcz_terrain==0xF2149BF7u);
        unsigned hcz_base=native_art_owner(S3_ART_BANK+0x2E76Cu);
        CHECK(hcz_base==SPRITE_HCZ_FAN_BASE);
        unsigned hcz_pixels=2166136261u;
        for(unsigned tile=0x3D4;tile<0x3E4;++tile)
            for(int y=0;y<8;++y)for(int x=0;x<8;++x) {
                uint8_t pixel;
                CHECK(native_art_pixel(hcz_base,0x4000u|tile,x,y,&pixel));
                hcz_pixels=(hcz_pixels^pixel)*16777619u;
            }
        CHECK(hcz_pixels==0x4FF6C80Au);
#ifndef SONIC3_STANDALONE
        CHECK(mhz_custom_load());
        /* Native ST Events_bg+1 selects the arena, not Events_fg_4. */
        CHECK(scene_read32(0x553AE)==0x50F8EED3u);
        {uint8_t pixel;CHECK(native_art_pixel(5,0x494,0,0,&pixel));}
        printf("MHZ complete custom chunks/blocks/patterns: %zu/%zu/%zu\n",
            s_mhz_custom.chunks_size,s_mhz_custom.blocks_size,sizeof s_mhz_custom.tiles);
#endif
        printf("AIZ joined original-map caches: %zu bytes\n",sizeof s_aiz_join_map+sizeof s_aiz_join_second);
        const uint8_t *sources[]={s_aiz_intro.blocks,s_aiz_main.blocks,s_aiz_intro.video.vram,s_aiz_main.video.vram};
        const unsigned sizes[]={0x1800,0x1800,0x10000,0x10000};
        const unsigned expected[]={0x6994E873u,0x81D9433Bu,0x0D697F52u,0xFF50471Du};
        for(unsigned j=0;j<4;++j) {
            unsigned hash=2166136261u;
            for(unsigned k=0;k<sizes[j];++k)hash=(hash^sources[j][k])*16777619u;
            printf("AIZ asset %u: %08x\n",j,hash);
            CHECK(hash==expected[j]);
        }
        printf("palette %04x %04x\n",s_aiz_intro.colors[2],s_aiz_main.colors[2]);
        return 0;
    }
    test_act_handoff_framing();
    test_campaign_background_edges();
    /* Bounded host decoding: literals, overlapping dictionary matches,
     * truncation, a reference before the output and insufficient capacity. */
    const uint8_t compressed[]={0xAF,0,'A','B','C','D',0xFC,0xFA,0,0xF8,0};
    uint8_t decoded[8];size_t used=0;
    CHECK(art_kos(compressed,sizeof compressed,decoded,sizeof decoded,&used)==8);
    CHECK(used==sizeof compressed && !memcmp(decoded,"ABCDABCD",8));
    CHECK(!art_kos(compressed,sizeof compressed-1,decoded,sizeof decoded,&used));
    CHECK(!art_kos(compressed,sizeof compressed,decoded,7,&used));
    const uint8_t invalid[]={2,0,0xFF,0xFA};
    CHECK(!art_kos(invalid,sizeof invalid,decoded,sizeof decoded,&used));
    CHECK(!enabled());CHECK(!width(2560,720,320,224));CHECK(s3_video_main_cpu_divisor()==1);
    write32(0xB000,0x123456);g_ram[0xF600]=12;g_ram[0xF711]=1;
    word(g_ram,0x8000,16);word(g_ram,0x8002,4);
    CHECK(stage_width()==2048);CHECK(configure("fit"));CHECK(width(4000,500,320,224)==1792);
    CHECK(s3_video_main_cpu_divisor()==8);
    g_ram[S3_COMPETITION+1]=1;CHECK(s3_video_main_cpu_divisor()==1);g_ram[S3_COMPETITION+1]=0;
    g_ram[0xF600]=0x8C;CHECK(s3_video_main_cpu_divisor()==1);g_ram[0xF600]=12;
    CHECK(configure("16:9"));CHECK(width(1,1,320,224)==398);
    CHECK(configure("21:9"));CHECK(width(1,1,320,224)==523);
    CHECK(configure("32:9"));CHECK(width(1,1,320,224)==796);
    CHECK(configure("64:9"));CHECK(width(1,1,320,224)==1593);
    CHECK(configure("stage"));CHECK(width(1,1,320,224)==2048);
    CHECK(!configure("32:0"));CHECK(!configure("nan:9"));CHECK(!configure("inf:1"));
    word(g_ram,0x8008,0x8100);word(g_ram,0x800A,0x8140);g_ram[0x8100]=g_ram[0x8140]=1;
    CHECK(level_ready());g_ram[0xF711]=0;CHECK(level_ready());
    g_ram[0xF600]=0x8C;CHECK(!level_ready());g_ram[0xF600]=12;g_ram[0xF711]=1;
    word(g_ram,0x8008,0);CHECK(!level_ready());word(g_ram,0x8008,0x8100);
    word(g_ram,128,3);for(unsigned n=0;n<4;++n)word(g_ram,0x9018+n*2,100+n);
    CHECK(world_attr(g_ram,0,0,0)==100);CHECK(world_attr(g_ram,8,8,0)==103);
    CHECK(world_attr(g_ram,0,0,1)==100);CHECK(world_attr(g_ram,2048,0,0)==0);
    /* Native Get_ChunkRow addresses signed guard chunks before a BG row,
     * rather than wrapping to the last chunk of that row. */
    g_ram[0x813F]=1;word(g_ram,128+14,3);
    CHECK(world_attr(g_ram,-1,0,1)==101);CHECK(world_attr(g_ram,-1,0,0)==0);
    word(g_ram,128,0xC03);CHECK(world_attr(g_ram,0,0,0)==(103^0x1800));
    /* Expansion terrain uses the same block flips and palette/priority bits
     * as native cells, and checks the published frame's stage identity. */
    s3_video_set_world_cell(extended_cell);g_ram[0xFE10]=0x34;
    CHECK(world_attr(g_ram,4096,128,1)==(103^0x1800));
    g_ram[0xFE10]=0x20;CHECK(world_attr(g_ram,0,0,0)==(103^0x1800));
    s3_video_set_world_cell(NULL);g_ram[0xFE10]=0;
    /* Sorted placements, native respawn pointers and matching activation cells. */
    longword(g_rom,S3_PLACEMENTS,0x100000);word(g_rom,0x100000,640);word(g_rom,0x100002,0x8060);
    g_rom[0x100004]=1;word(g_rom,0x100006,1000);word(g_rom,0x100008,0xE060);
    g_rom[0x10000A]=2;word(g_rom,0x10000C,65535);
    write32(0xEF5A,0x110000);longword(g_rom,0x110004,0x123456);longword(g_rom,0x110008,0x234567);
    longword(g_rom,0x5CC9A,0x123456);longword(g_rom,0x5CC9E,0x234567);
    CHECK(configure("20:9"));width(1,1,320,224);
    s3_video_hook(S3_LOAD_INIT);g_ram[0xF76C]=4;write16(0xEE78,128);
    CHECK(!s3_video_hook(S3_LOAD_UPDATE));CHECK(!ram16(0xB0DE));
    /* Cross a real activation cell, then replay it with restored WRAM and
     * placement-table identity. No future host residency latch may hide it. */
    static uint8_t loader_ram[65536],loaded_ram[65536];
    static uint8_t loader_blob[sizeof s_placements+sizeof s_collapsed_platforms+4*sizeof(unsigned)];
    memcpy(loader_ram,g_ram,sizeof loader_ram);
    S3StateIO loader_io={loader_blob,sizeof loader_blob,0,0,1};
    s3_video_rb_state(&loader_io);CHECK(loader_io.ok);
    size_t loader_bytes=loader_io.pos;
    write16(0xEE78,0);CHECK(!s3_video_hook(S3_LOAD_UPDATE));
    CHECK(!scene_read32(0xFFB0DE));
    CHECK(scene_read32(0xFFB128)==0x123456 && ram16(0xB138)==640 && ram16(0xB170)==0xEB00);
    memcpy(loaded_ram,g_ram,sizeof loaded_ram);
    CHECK(g_ram[0xEB00]&128);
    memcpy(g_ram,loader_ram,sizeof loader_ram);
    loader_io=(S3StateIO){loader_blob,loader_bytes,0,1,1};
    s3_video_rb_state(&loader_io);CHECK(loader_io.ok && !memcmp(g_ram,loader_ram,sizeof loader_ram));
    loader_io=(S3StateIO){loader_blob,loader_bytes,0,2,1};
    s3_video_rb_state(&loader_io);CHECK(loader_io.ok && !memcmp(g_ram,loader_ram,sizeof loader_ram));
    presentation_reset();write16(0xEE78,0);CHECK(!s3_video_hook(S3_LOAD_UPDATE));
    CHECK(!memcmp(loaded_ram,g_ram,sizeof loaded_ram));
    g_cpu.D[0]=640-ram16(0xF7DA);s3_video_hook(0x1B594);CHECK((uint16_t)g_cpu.D[0]<=640);
    CHECK(configure("32:9"));width(1,1,320,224);s3_video_hook(S3_LOAD_UPDATE);
    CHECK(scene_read32(0xFFB172)==0x234567 && g_ram[0xB176]==3 && g_ram[0xB19C]==3);
    /* AIZ's art-loading miniboss cutscene must not enter the expanded
     * activation margin: its VRAM bank still belongs to a stage PLC. */
    word(g_rom,0x10000C,0x3020);word(g_rom,0x10000E,0x8060);g_rom[0x100010]=3;
    word(g_rom,0x100012,65535);
    /* HCZ fan/gate initialization changes global tunnel/palette state.
     * Loading either in a margin can disable a current before its approach. */
    const unsigned hcz_scripted[]={S3_HCZ_LARGE_FAN,S3_HCZ_WATER_RUSH};
    for(unsigned i=0;i<2;++i) {
        longword(g_rom,0x11000C,hcz_scripted[i]);
        longword(g_rom,0x5CCA2,hcz_scripted[i]);
        word(g_ram,0x8000,256);s_placement_count=0;g_ram[0xEB02]=0;
        write16(0xEE78,0x2D80);s3_video_hook(S3_LOAD_UPDATE);
        CHECK(!(g_ram[0xEB02]&128));
        write16(0xEE78,0x2E00);CHECK(!s3_video_hook(S3_LOAD_UPDATE));
        CHECK(!(g_ram[0xEB02]&128)); /* Handed to the native cursor, not duplicated. */
    }
    g_ram[0xEB02]=0;
    longword(g_rom,0x11000C,S3_AIZ_MINIBOSS_CUTSCENE);
    longword(g_rom,0x5CCA2,S3_AIZ_MINIBOSS_CUTSCENE);
    word(g_ram,0x8000,256);
    s_placement_count=0;
    write16(0xEE78,0x2D80);s3_video_hook(S3_LOAD_UPDATE);
    CHECK(!(g_ram[0xEB02]&128));
    write16(0xEE78,0x2E00);CHECK(!s3_video_hook(S3_LOAD_UPDATE));
    CHECK(!(g_ram[0xEB02]&128));
    /* A placed capsule must survive an approach/backtrack before the boss
     * locks the camera. Native deletion intentionally keeps its loaded bit. */
    word(g_rom,0x100012,0x4560);word(g_rom,0x100014,0x8060);g_rom[0x100016]=4;
    word(g_rom,0x100018,65535);
    longword(g_rom,0x110010,S3_EGG_CAPSULE);longword(g_rom,0x5CCA6,S3_EGG_CAPSULE);
    s_placement_count=0;
    write16(0xEE78,16919);s3_video_hook(S3_LOAD_UPDATE);
    CHECK(!(g_ram[0xEB03]&128));
    write16(0xEE78,16886);s3_video_hook(S3_LOAD_UPDATE);
    CHECK(!(g_ram[0xEB03]&128));
    write16(0xEE78,0x4390);CHECK(!s3_video_hook(S3_LOAD_UPDATE));
    CHECK(!(g_ram[0xEB03]&128));
    /* Both object loaders must leave HCZ1's fixed splash slot free. Fill
     * the two earlier slots and verify a real placement goes past it. */
    write32(0xB172,0);write32(0xB1BC,0);
    longword(g_rom,S3_PLACEMENTS+8,0x100000); /* HCZ1 placement table */
    word(g_rom,0x100000,640);word(g_rom,0x100002,0x8060);
    word(g_rom,0x100006,65535);
    g_rom[0x100004]=1;g_ram[0xEB00]=0;
    word(g_ram,0xFE10,0x100);write16(0xEE78,0);s_placement_count=0;
    s3_video_hook(S3_LOAD_UPDATE);
    CHECK(!scene_read32(0xFFB172));
    CHECK(scene_read32(0xFFB1BC)==0x123456);
    word(g_ram,0xFE10,0);
    word(g_ram,0x8000,16);
    CHECK(configure("off"));g_cpu.D[0]=12345;s3_video_hook(0x1B594);CHECK(g_cpu.D[0]==12345);
    /* AIZ's x=$1870 platform can enter the extended window while its
     * original rounded distance ($300) still exceeds the native $280.
     * All three variable-range platform families must survive that early
     * load, and still retire after leaving their matching active window. */
    CHECK(configure("32:9"));width(1,1,320,224);
    word(g_ram,0x8000,256);write16(0xEE78,0x1580);write16(0xF7DA,0x1500);
    g_cpu.A[0]=0xFFFFB000u;
    const unsigned platform_culls[]={S3_MOVING_PLATFORM_CULL,S3_FLOATING_PLATFORM_CULL,S3_SWING_PLATFORM_CULL};
    for(unsigned n=0;n<3;n++)for(unsigned limit=640;limit<=896;limit+=256) {
        write16(0xB042,limit);
        g_cpu.D[0]=0xA5A50300u;s3_video_hook(platform_culls[n]);
        CHECK((g_cpu.D[0]&0xFFFF0000u)==0xA5A50000u && (uint16_t)g_cpu.D[0]<=limit);
        CHECK(ram16(0xB042)==limit); /* Never change the object's saved motion/range. */
        int lo,hi;activation_bounds(0x1580,796,&lo,&hi);
        if(limit>640)hi+=(int)limit-640;
        const int anchors[]={lo-128,lo,hi-128,hi};
        for(unsigned k=0;k<4;k++) {
            g_cpu.D[0]=0xA5A50000u|(uint16_t)(anchors[k]-0x1500);
            s3_video_hook(platform_culls[n]);
            CHECK(((uint16_t)g_cpu.D[0]>limit)==(k==0 || k==3));
            CHECK((g_cpu.D[0]&0xFFFF0000u)==0xA5A50000u);
        }
        CHECK(configure("off"));g_cpu.D[0]=0xA5A50300u;
        s3_video_hook(platform_culls[n]);CHECK(g_cpu.D[0]==0xA5A50300u);
        CHECK(configure("32:9"));width(1,1,320,224);
    }
    word(g_ram,0x8000,16);
    /* Front-buffer retention through partial SAT DMA / producer rollover. */
    CHECK(configure("32:9"));write16(0xEE80,0);g_ram[0xF711]=1;
    static GVDP v;v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;v.cram[1]=0xE;
    memset(v.vram+32,0x11,32);uint32_t native[320]={0},out[796];
    s_build.count=2;s_build.scene=1;s_build.camera_x=s_build.camera_y=0;
    s_build.sprites[0]=(SceneSprite){16,0,0x8001,0,1};
    s_build.sprites[1]=(SceneSprite){700,0,0x8001,0,0};
    publish_sprites();memcpy(v.vram+0xF800,g_ram+0xF800,640);
    scanline(&v,0,native,320,out,796);CHECK(out[16]==0xFFFF0000 && out[700]==0xFFFF0000);
    v.vram[0xF806]^=1;scanline(&v,0,native,320,out,796);
    CHECK(out[16]==0xFFFF0000 && out[700]==0xFFFF0000 && s_scene_holds==1);
    word(g_ram,0xEE80,500);word(v.vram,0xF000,(uint16_t)-500);
    scanline(&v,0,native,320,out,796);CHECK(out[16]==0xFFFF0000 && out[438]==0xFFFF0000);
    CHECK(configure("off"));CHECK(configure("fit"));CHECK(!s_display_frame.serial);
    /* S3's low-ROM title-card routines have a zero high word, not an empty
     * object slot. Six-byte static mappings must still be captured. */
    g_ram[0xF711]=0;word(g_ram,0xAC00,2);word(g_ram,0xAC02,0xB172);
    write32(0xB172,0x9000);write32(0xB17E,0x2000);write16(0xB182,144);write16(0xB186,136);
    g_ram[0xB176]=32;word(g_rom,0x2002,1);word(g_rom,0x2004,0);
    capture_objects();CHECK(s_build.count==1 && s_build.sprites[0].x==16 && s_build.sprites[0].hud==2);
    /* Never sample a half-decompressed outgoing intro background. */
    g_ram[0xF711]=1;word(g_ram,0xEEC2,0);word(g_ram,0xEEC6,0);
    scanline(&v,0,native,320,out,796);unsigned old=s_background_frame[128];
    word(g_ram,0xEEC6,0xFF00);g_ram[128]^=1;
    scanline(&v,0,native,320,out,796);CHECK(s_background_frame[128]==old);
    word(g_ram,0xEEC2,4);word(g_ram,0xEEC6,0);
    scanline(&v,0,native,320,out,796);CHECK(s_background_frame[128]==g_ram[128]);
    /* AIZ2 streams a 512px BG canvas at X=0, then scrolls/repeats it.
     * Put a green unrelated bank after it: large scroll offsets must still
     * draw the red canvas, including the extended margins. */
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    write32(0xB000,0x123456);g_ram[0xF600]=12;g_ram[0xF711]=1;
    g_ram[0xFE11]=1;word(g_ram,0xEEC2,12);
    word(g_ram,0x8000,16);word(g_ram,0x8002,32);
    word(g_ram,0x8008,0x8100);word(g_ram,0x800A,0x8140);
    memset(g_ram+0x8140,2,32);memset(g_ram+0x8140,1,4);
    for(unsigned n=0;n<64;++n){word(g_ram,128+n*2,1);word(g_ram,256+n*2,2);}
    for(unsigned n=0;n<4;++n){word(g_ram,0x9008+n*2,1);word(g_ram,0x9010+n*2,2);}
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xE;v.cram[2]=0xE0;
    memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);
    for(unsigned n=0;n<64;++n)word(v.vram,0xE000+n*2,1);
    word(v.vram,0xF002,(uint16_t)-1024);
    memset(&s_build,0,sizeof s_build);s_build.scene=1;
    publish_sprites();memcpy(v.vram+0xF800,g_ram+0xF800,640);
    scanline(&v,0,native,320,out,796);
    for(unsigned x=0;x<796;++x)CHECK(out[x]==0xFFFF0000);
    CHECK(s_bg_checks>0 && s_bg_errors==0);
    /* Optional reference work must never alter pixels or guest state, and
     * disabled comparisons must not report samples as checked. */
    static uint32_t diagnostic_pixels[796];
    static uint8_t diagnostic_ram[sizeof g_ram];
    memcpy(diagnostic_pixels,out,sizeof diagnostic_pixels);
    memcpy(diagnostic_ram,g_ram,sizeof diagnostic_ram);
    s_reference_checks=0;
    scanline(&v,0,native,320,out,796);
    CHECK(!memcmp(diagnostic_pixels,out,sizeof diagnostic_pixels));
    CHECK(!memcmp(diagnostic_ram,g_ram,sizeof diagnostic_ram));
    CHECK(!s_terrain_checks && !s_terrain_errors && !s_bg_checks && !s_bg_errors);
    s_reference_checks=1;
    scanline(&v,0,native,320,out,796);
    CHECK(s_bg_checks>0 && s_bg_errors==0);
    /* SOZ1 uses the same 512px desert canvas, never its later pyramid
     * layout. This regression uses the unrelated green bank above. */
    const unsigned canvases[][3]={{8,0,0},{3,0,0},{3,1,8},{22,0,0}};
    for(unsigned c=0;c<sizeof canvases/sizeof canvases[0];++c) {
        g_ram[0xFE10]=(uint8_t)canvases[c][0];g_ram[0xFE11]=(uint8_t)canvases[c][1];
        word(g_ram,0xEEC2,canvases[c][2]);
        scanline(&v,0,native,320,out,796);
        for(unsigned x=0;x<796;++x)CHECK(out[x]==0xFFFF0000);
        /* At the bounded desert and city edges B keeps its centered
         * parallax. Check that the diagnostic skips displaced columns. */
        if(c<3)CHECK(s_bg_unstreamed>0 && s_bg_errors==0);
        else CHECK(s_bg_checks>0 && s_bg_errors==0);
    }
    /* LBZ1 draws its lower band from X=0 (HScroll_table+$004), while the
     * finer water deformation scrolls through it. Repeat that 512px canvas
     * only below the authored $D0 split; the upper Death Egg world remains
     * spatial. A second layout bank here is deliberately unrelated green. */
    g_ram[0xFE10]=6;g_ram[0xFE11]=0;word(g_ram,0xEEC2,0);
    word(g_ram,0x800E,0x8140);
    for(unsigned n=0;n<64*32;++n)word(v.vram,0xE000+n*2,1);
    scanline(&v,0,native,320,out,796);
    for(unsigned x=0;x<796;++x)CHECK(out[x]==0xFF00FF00);
    word(g_ram,0xEE90,0xD0);v.vsram[1]=0xD0;
    scanline(&v,0,native,320,out,796);
    for(unsigned x=0;x<796;++x)CHECK(out[x]==0xFFFF0000);
    /* At the clamped foreground edge, native same-column B samples are
     * not the centered panorama's oracle. Every output pixel is checked. */
    CHECK(s_bg_unstreamed>0 && s_bg_errors==0);
    word(g_ram,0xEE90,0);v.vsram[1]=0;
    /* HPZ can update its fine/coarse position before the next tile-column
     * streamer runs. Compare only the last Draw_BG interval: A802=$10,
     * not the pending A800=$20. The stale rightmost native tile is red,
     * while the authored expanded world and all streamed cells are green. */
    g_ram[0xFE10]=22;g_ram[0xFE11]=1;
    memset(g_ram+0x8140,2,32);word(g_ram,0x8016,0x8140);
    word(g_ram,0xA800,32);word(g_ram,0xA802,16);
    word(g_ram,0xEE90,506);v.vsram[1]=506;
    word(v.vram,0xF002,(uint16_t)-40);
    for(unsigned n=0;n<64*32;++n)word(v.vram,0xE000+n*2,2);
    word(v.vram,0xE000+31*128+44*2,1);
    scanline(&v,0,native,320,out,796);
    CHECK(s_bg_checks>0 && s_bg_errors==0 && s_bg_unstreamed>0);
    s3_video_vblank();
    word(g_ram,0xA802,32); /* next queue prepared after the displayed V-int */
    scanline(&v,0,native,320,out,796);
    CHECK(s_bg_checks>0 && s_bg_errors==0 && s_bg_unstreamed>0);
    g_ram[0xF600]=4;s3_video_vblank();g_ram[0xF600]=12;
    /* Without a matching scene, the displayed native viewport is copied
     * from hardware. Discarded provisional world samples are not errors. */
    memset(s_history,0,sizeof s_history);memset(&s_display_frame,0,sizeof s_display_frame);
    for(unsigned x=0;x<320;++x)native[x]=0xFF123456;
    scanline(&v,0,native,320,out,796);
    CHECK(!s_display && !s_bg_checks && !s_terrain_checks);
    CHECK(!memcmp(out+s_native_x,native,sizeof native));
    memset(&s_build,0,sizeof s_build);s_build.scene=1;publish_sprites();
    memcpy(v.vram+0xF800,g_ram+0xF800,640);
    word(g_ram,0xEE90,0);v.vsram[1]=0;
    word(v.vram,0xF002,(uint16_t)-1024);
    /* FBZ's indoors/outdoors wipes publish mixed rows/columns. Keep that
     * exact plane throughout either act and every background event; do
     * not choose a complete bank early or repeat the combined layout. */
    for(unsigned n=0;n<64*32;++n)word(v.vram,0xE000+n*2,n%64<32?1:2);
    g_ram[0xFE10]=4;
    /* B=1024 aliases native phase zero modulo512 at camera0. This is a
     * canvas-ownership check; use a coherent camera away from the clamp. */
    word(g_ram,0xEE78,512);word(g_ram,0xEE80,512);
    word(v.vram,0xF000,(uint16_t)-512);s_build.camera_x=512;publish_sprites();
    for(unsigned act=0;act<2;++act)for(unsigned event=0;event<=16;event+=4) {
#ifndef SONIC3_STANDALONE
        if(act && event==16)continue; /* The boss owns the opposite planes. */
#endif
        g_ram[0xFE11]=(uint8_t)act;word(g_ram,0xEEC2,event);
        scanline(&v,0,native,320,out,796);
        int bg_anchor=act?s_native_x:238;
        for(int x=0;x<796;++x)
            CHECK(out[x]==(((x-bg_anchor+1024)&511)<256?0xFFFF0000:0xFF00FF00));
    }
    g_ram[0xFE10]=0;
    /* The AIZ fire curtain lives in the uploaded name table while RAM
     * changes to the incoming stage. Its 16px columns have independent
     * vertical scroll. Use red/green rows over unrelated blue world art,
     * including negative native columns and more than 20 screen columns. */
    memset(g_ram+0x8100,3,16);memset(g_ram+0x8140,3,32);
    for(unsigned n=0;n<64;++n)word(g_ram,384+n*2,3);
    for(unsigned n=0;n<4;++n)word(g_ram,0x9018+n*2,3);
    v.cram[3]=0xE00;memset(v.vram+96,0x33,32);
    memset(v.vram+32,0x11,16);memset(v.vram+48,0x22,16);
    for(unsigned n=0;n<64*32;++n)word(v.vram,0xE000+n*2,0x8001);
    v.reg[11]=4;
    for(unsigned col=0;col<20;++col)v.vsram[col*2+1]=col%8;
    word(v.vram,0xF000,(uint16_t)-512);word(v.vram,0xF002,(uint16_t)-0x1060);
    word(g_ram,0xEE80,512);
    const unsigned phases[][2]={{0,12},{0,16},{0,20},{1,0},{1,4},{1,8}};
    for(unsigned phase=0;phase<sizeof phases/sizeof phases[0];++phase) {
        g_ram[0xFE11]=(uint8_t)phases[phase][0];word(g_ram,0xEEC2,phases[phase][1]);
        scanline(&v,0,native,320,out,796);
        CHECK(s_native_x==238);
        for(int x=0;x<796;++x) {
            int nx=x-238;
            unsigned column=((unsigned)nx>>4)&7;
            CHECK(out[x]==(column<4?0xFFFF0000:0xFF00FF00));
        }
    }
    /* High-priority tree canopy in the added margins must stay behind
     * opaque flames. The native viewport retains the VDP's A-over-B tie.
     * During art replacement, the staged Plane A overrides garbage RAM. */
    for(unsigned n=0;n<4;++n)word(g_ram,0x9018+n*2,0x8003);
    for(unsigned n=0;n<64*32;++n)word(v.vram,0xC000+n*2,0x8002);
    for(unsigned phase=0;phase<sizeof phases/sizeof phases[0];++phase) {
        g_ram[0xFE11]=(uint8_t)phases[phase][0];word(g_ram,0xEEC2,phases[phase][1]);
        int staged=phase==1 || phase==2 || phase==3;
        scanline(&v,0,native,320,out,796);
        for(int x=0;x<796;++x) {
            int nx=x-238;
            unsigned column=((unsigned)nx>>4)&7;
            uint32_t expected=nx>=0 && nx<320?(staged?0xFF00FF00:0xFF0000FF):
                column<4?0xFFFF0000:0xFF00FF00;
            CHECK(out[x]==expected);
        }
    }
    /* Transparent flame pixels reveal foreground even in the margins. */
    memset(v.vram+32,0,32);
    scanline(&v,0,native,320,out,796);
    for(unsigned x=0;x<796;++x)CHECK(out[x]==0xFF0000FF);
    /* Once the staged BG redraw ends, return to the incoming world. */
    word(g_ram,0xEEC2,12);v.reg[11]=0;
    scanline(&v,0,native,320,out,796);
    for(unsigned x=0;x<796;++x)CHECK(out[x]==0xFF0000FF);
    /* AIZ's hollow tree reveals individual blocks in Plane A before it
     * edits complete layout chunks. Keep its uploaded mask/priority while
     * drawing the surrounding expanded world from the layout. */
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    write32(0xB000,0x123456);g_ram[0xF600]=12;g_ram[0xF711]=1;
    word(g_ram,0x8000,128);word(g_ram,0x8002,128);
    for(unsigned row=0;row<32;++row) {
        word(g_ram,0x8008+row*4,0x8200);word(g_ram,0x800A+row*4,0x8300);
    }
    memset(g_ram+0x8200,1,128);memset(g_ram+0x8300,2,128);
    for(unsigned n=0;n<64;++n){word(g_ram,128+n*2,1);word(g_ram,256+n*2,2);}
    for(unsigned n=0;n<4;++n){word(g_ram,0x9008+n*2,0x8003);word(g_ram,0x9010+n*2,2);}
    v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;v.reg[5]=0x7C;
    v.reg[12]=1;v.reg[13]=0x3C;v.reg[16]=1;
    v.cram[1]=0xE;v.cram[2]=0xE0;v.cram[3]=0xE00;
    memset(v.vram+32,0x11,32);memset(v.vram+64,0x22,32);memset(v.vram+96,0x33,32);
    for(unsigned n=0;n<64*32;++n) {
        word(v.vram,0xC000+n*2,n&1?0:0x8001);
        word(v.vram,0xE000+n*2,2);
    }
    word(g_ram,0xEEC2,8);word(g_ram,0xEEC4,17);
    word(g_ram,0xEE84,0x380);v.vsram[0]=0x380;
    memset(&s_build,0,sizeof s_build);s_build.scene=1;
    publish_sprites();memcpy(v.vram+0xF800,g_ram+0xF800,640);
    for(int camera=0x2C54;camera<=0x2C60;camera+=12) {
        word(g_ram,0xEE80,camera);word(v.vram,0xF000,(uint16_t)-camera);
        scanline(&v,0,native,320,out,796);
        for(int x=0;x<796;++x) {
            int wx=camera+x-s_native_x;
            uint32_t expected=wx>=0x2C80 && wx<0x2D80?
                (wx&8?0xFF00FF00:0xFFFF0000):0xFF0000FF;
            CHECK(out[x]==expected);
        }
    }
    /* Finished reveal, another act/zone, and rows outside the tree keep
     * normal terrain. */
    for(unsigned case_id=0;case_id<4;++case_id) {
        word(g_ram,0xEEC4,case_id==0?0:17);
        g_ram[0xFE10]=case_id==1;g_ram[0xFE11]=case_id==2;
        word(g_ram,0xEE84,case_id==3?0x480:0x380);v.vsram[0]=case_id==3?0x480:0x380;
        scanline(&v,0,native,320,out,796);
        for(unsigned x=0;x<796;++x)CHECK(out[x]==0xFF0000FF);
    }
    /* A queued title plane survives native 4:3 sprite culling. Paint only
     * its extensions; the authoritative native title pixels stay intact. */
    CHECK(configure("off"));CHECK(configure("32:9"));
    memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
    g_ram[0xF600]=4;v.reg[1]=64;v.reg[2]=0x30;v.reg[4]=7;
    v.reg[5]=0x7C;v.reg[12]=1;v.reg[16]=1;v.cram[1]=0xE;
    memset(v.vram+32,0x11,32);
    for(unsigned n=0;n<320;++n)native[n]=0xFF123456;
    write32(0xB172,0x1234);write32(0xB17E,S3_TITLE_PLANE_MAP);
    word(g_ram,0xB182,128);word(g_ram,0xB186,128);
    word(g_ram,0xAC00,2);word(g_ram,0xAC02,0xB172);
    word(g_rom,S3_TITLE_PLANE_MAP,2);word(g_rom,S3_TITLE_PLANE_MAP+2,1);
    word(g_rom,S3_TITLE_PLANE_MAP+4,0);word(g_rom,S3_TITLE_PLANE_MAP+6,1);
    word(g_rom,S3_TITLE_PLANE_MAP+8,65532);
    capture_objects();CHECK(s_build.count==1 && s_build.sprites[0].hud==3);
    s_build.sprites[1]=s_build.sprites[0];s_build.sprites[1].x=316;
    s_build.sprites[2]=(SceneSprite){-20,0,1,0,2};s_build.count=3;
    publish_sprites();memcpy(v.vram+0xF800,g_ram+0xF800,640);
    scanline(&v,0,native,320,out,796);
    for(int x=0;x<796;++x) {
        uint32_t expected=x>=238 && x<558?0xFF123456:
            ((x>=234 && x<238)||(x>=558 && x<562))?0xFFFF0000:0xFF000000;
        CHECK(out[x]==expected);
    }
    /* Missing projection metadata falls back to the complete native row at
     * every canvas size. Both interfaces preserve sprites/operators/HUD; the
     * lazy interface fetches the native composition exactly once. Valid wide
     * data and native-sized output are exercised by test_blue_spheres. */
    static const int ss_canvases[]={320,398,523,796,1603};
    uint32_t ss_native[320],ss_output[1605],ss_eager[1603];
    static uint8_t before[65536];
    for(unsigned mode=0;mode<2;++mode)for(unsigned size=0;size<5;++size) {
        int canvas=ss_canvases[size],origin=(canvas-320)/2;
        memset(g_ram,0,sizeof g_ram);memset(&v,0,sizeof v);
        g_ram[0xF600]=(uint8_t)(mode?0x48:0x34);
        v.reg[1]=64;v.reg[12]=8;v.cram[1]=14;
        memcpy(before,g_ram,sizeof before);
        for(int y=0;y<224;++y) {
            for(int x=0;x<320;++x)ss_native[x]=0xFF000000u|((unsigned)y<<16)|((unsigned)x*193u);
            ss_output[0]=ss_output[canvas+1]=0xDEADBEEFu;
            native_row_calls=0;
            scanline_lazy(&v,y,320,ss_output+1,canvas,test_native_row,ss_native,NULL);
            CHECK(native_row_calls==1 && ss_output[0]==0xDEADBEEFu && ss_output[canvas+1]==0xDEADBEEFu);
            scanline(&v,y,ss_native,320,ss_eager,canvas);
            CHECK(!memcmp(ss_eager,ss_output+1,(size_t)canvas*sizeof *ss_eager));
            for(int x=0;x<canvas;++x)
                CHECK(ss_output[x+1]==(x>=origin && x<origin+320?ss_native[x-origin]:0xFF000000u));
        }
        CHECK(!memcmp(before,g_ram,sizeof before));
        /* The original globe remains visible while native video retains
         * shadow/highlight during the special-stage exit fade. */
        g_ram[0xF600]=0x0C;
        scanline_lazy(&v,0,320,ss_output+1,canvas,test_native_row,ss_native,NULL);
        CHECK(s_frame_special);
    }
    test_sprite_atlas();test_aiz_monkey_owned_art();test_hcz_turbo_spiker_art();test_hcz_surface_extent();test_hcz_rush_extent();test_icz_exit_snow_extent();test_hcz_brick_palette();test_hcz_world_brick_colors();test_hcz_brick_fractional_phase();test_object_zoom();test_level_select_word_edges();test_file_select();test_competition_character_palette();test_competition_race();test_competition_pre_cull();test_competition_margin_sprites();test_results_margin_sprites();test_menu_layers();test_world_snapshot();test_hud_mapping();test_first_hud_fade();
    test_deformation_keeps_actors_still();test_hcz2_panorama_scroll();test_hcz2_panorama_art();test_streamed_background_sources();test_icz_partial_background_rows();test_icz_outdoor_snow_edge();test_s3_ending_margin_ownership();test_lbz_incoming_margin();test_lbz_rocket_margin();test_rocket_motion();test_native_vertical_layout_wrap();test_cnz_boss_background_band();test_mgz2_falling_arena();test_lbz1_falling_columns();test_mgz2_perspective_owner();test_native_sprite_art_ownership();test_waiting_knuckles_palette();
    test_s1_undeformed_installed_camera();test_imported_pylon_wrap();test_doomsday_scrolling_viewport();test_death_egg_boss_runway();test_uploaded_scene_camera();
    test_screen_actor_priority();
    test_private_art_tile_rows();test_aiz_margin_palette_cycle();test_private_art_render_translation_count();test_aiz_intro_canvas_edge();test_aiz_intro_live_palette();test_aiz_cached_native_fade();test_aiz_tree_palette_boundary();test_hcz_tunnel_palette_retirement();test_hcz_boss_foreground_palette();test_aiz_intro_owned_pose();
    test_aiz_wave_original_art();test_aiz_plane_retirement();
    test_aiz2_retired_grove();test_aiz2_ship_cameras();test_mhz2_ship_cameras();test_mhz2_rotor_margins();
#ifndef SONIC3_STANDALONE
    test_ordinary_capture_provider_scope();
#endif
    test_private_plane_colors();
    test_mhz_custom_publication();
    test_mhz_arena_canvas_repeats();
    test_mhz_arena_installed_band();
    test_mhz_capsule_waiting_pose();
    test_hud_object_anchor();
    test_bonus_hud_position();test_native_bonus();test_bonus_margins();test_gumball_authored_extent();test_bonus_authored_planes();test_glowing_ring_ownership();test_slots_complete_board();test_bonus_entry_publication();test_native_demo_publication();
    test_fbz_entrance_margin_ownership();test_fbz_physical_stage_edge();test_title_card_edges();test_fbz_title_card_ownership();test_fbz_boss_plane_ownership();test_fbz_preboss_art_ownership();
    test_knux_preview_publication();
    test_knux_preview_installed_scroll();
    test_interpolation_owned_and_readonly();
    test_s1_interpolation_installed_camera();
    test_three_digit_lives();test_life_interpolation();
    test_time_minute_tens();test_time_interpolation();
    test_presentation_restore_before_tick();test_native_state_keeps_restored_publication();
    test_bounded_parallax_projection();test_hcz1_bounded_deformation();test_mhz_published_camera_phase();
    test_mhz_departure_relocation();test_fbz_bounded_camera_and_wind();
    test_mhz_animation_dma_projection();
    test_desert_snow_bounded_view();
    test_icz_cave_original_dma_rows();test_icz_first_cave_spatial_margins();test_icz_cave_partial_tile_edges();
    test_icz_outgoing_cave_background();
#ifdef SONIC3_STANDALONE
    test_icz_cave_preview_owns_its_palette();
#endif
    test_aiz_interpolated_background_source_rows();
    test_restored_background_edges_and_reload();
    test_local_presentation_state();
    test_lbz_waiting_actors();test_blue_spheres();
    test_aiz_join();
    test_native_placement_residency();
#ifndef SONIC3_STANDALONE
    test_incomplete_aiz_vine();
#endif
    puts("Sonic 3 video terrain, activation, publication, file select, Blue Spheres and immutable interpolation PASS");
    return 0;
}
