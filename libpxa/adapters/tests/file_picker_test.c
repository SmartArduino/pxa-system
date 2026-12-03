/* SPDX-License-Identifier: MIT */
#include "pxa/lvgl/pxa_lvgl_file_picker.h"
#include "pxa/ui.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static unsigned notifications;
static char current_path[1025];
static size_t current_skip;
static uint64_t current_epoch;
static void overlay(lv_obj_t *object,int action) {(void)object;(void)action;}
static void changed(void *context) {(void)context;++notifications;}
static pxa_status_t browse(void *context,uint64_t epoch,const char *path,const char *filter,size_t skip,
    pxa_file_picker_entry_t *entries,size_t capacity,size_t *count,uint8_t *more) {
    (void)context;(void)capacity;assert(!strcmp(filter,"gb,gbc"));*more=0;*count=0;
    strcpy(current_path,path);current_skip=skip;current_epoch=epoch;
    if(skip)return 0;
    if(!epoch) {entries[0]=(pxa_file_picker_entry_t){42,2,strdup("Storage")};*count=1;return 0;}
    assert(epoch==42);
    if(!*path) {
        entries[0]=(pxa_file_picker_entry_t){0,1,"one.gb"};
        entries[1]=(pxa_file_picker_entry_t){0,1,"two.gbc"};
        entries[2]=(pxa_file_picker_entry_t){0,2,"Folder"};*count=3;
    } else {assert(!strcmp(path,"Folder"));entries[0]=(pxa_file_picker_entry_t){0,1,"three.gb"};*count=1;}
    for(size_t i=0;i<*count;++i)entries[i].name=strdup(entries[i].name);
    return 0;
}
static void press(pxa_lvgl_file_picker_t *p,uint32_t key) {
    static uint64_t clock=1;pxa_lvgl_file_picker_controller(p,key,clock++);
    pxa_lvgl_file_picker_controller(p,0,clock++);
}
static void flush(lv_display_t *display,const lv_area_t *area,uint8_t *data) {
    (void)area;(void)data;lv_display_flush_ready(display);
}
static lv_obj_t *find_text(lv_obj_t *root,const char *text) {
    if(lv_obj_has_class(root,&lv_label_class) && !strcmp(lv_label_get_text(root),text))return root;
    for(uint32_t i=0;i<lv_obj_get_child_count(root);++i) {
        lv_obj_t *found=find_text(lv_obj_get_child(root,(int32_t)i),text);if(found)return found;
    }
    return NULL;
}
static void click_text(const char *text) {
    lv_obj_t *label=find_text(lv_layer_top(),text);assert(label);
    lv_obj_send_event(lv_obj_get_parent(label),LV_EVENT_CLICKED,NULL);
}
static void test(unsigned multiple) {
    pxa_lvgl_file_picker_config_t config={.browse=browse,.changed=changed,.multiple=multiple,
        .app_name="Test",.purpose="Copy ROMs",.extensions="gb,gbc"};
    config.style.label_font=LV_FONT_DEFAULT;config.style.spacing=3;config.style.radius=3;
    pxa_lvgl_file_picker_t *p=pxa_lvgl_file_picker_create(&config);assert(p);
    press(p,PXA_UI_CONTROLLER_A); /* volume */
    press(p,PXA_UI_CONTROLLER_A); /* one.gb */
    size_t count;const pxa_file_choice_t *choices=pxa_lvgl_file_picker_selection(p,&count);
    assert(count==1 && !strcmp(choices[0].path,"one.gb"));
    press(p,PXA_UI_CONTROLLER_DOWN);press(p,PXA_UI_CONTROLLER_A); /* two.gbc */
    choices=pxa_lvgl_file_picker_selection(p,&count);
    assert(count==(multiple?2u:1u));
    assert(lv_obj_has_state(lv_obj_get_parent(find_text(lv_layer_top(),"one.gb")),LV_STATE_CHECKED)==!!multiple);
    lv_obj_t *second=lv_obj_get_parent(find_text(lv_layer_top(),"two.gbc"));
    assert(lv_obj_get_child_count(second)==1 && lv_obj_has_state(second,LV_STATE_CHECKED));
    if(!multiple)assert(!strcmp(choices[0].path,"two.gbc"));
    press(p,PXA_UI_CONTROLLER_DOWN);press(p,PXA_UI_CONTROLLER_A); /* folder */
    press(p,PXA_UI_CONTROLLER_A); /* three.gb */
    choices=pxa_lvgl_file_picker_selection(p,&count);
    assert(count==(multiple?3u:1u) && !strcmp(choices[count-1].path,"Folder/three.gb"));
    press(p,PXA_UI_CONTROLLER_B); /* back preserves selection */
    assert(!current_path[0] && current_epoch==42);
    /* A re-enters the exact folder we just left: Back restored its focus. */
    press(p,PXA_UI_CONTROLLER_A);assert(!strcmp(current_path,"Folder"));
    click_text("Up");assert(!current_path[0] && current_epoch==42);
    choices=pxa_lvgl_file_picker_selection(p,&count);assert(count==(multiple?3u:1u));
    press(p,PXA_UI_CONTROLLER_START);assert(pxa_lvgl_file_picker_state(p)==1);
    pxa_lvgl_file_picker_progress(p,1,count,8192);
    press(p,PXA_UI_CONTROLLER_B);assert(pxa_lvgl_file_picker_state(p)==2);
    pxa_lvgl_file_picker_destroy(p);
}
static pxa_status_t paged(void *context,uint64_t epoch,const char *path,const char *filter,size_t skip,
    pxa_file_picker_entry_t *entries,size_t capacity,size_t *count,uint8_t *more) {
    if(!epoch)return browse(context,epoch,path,filter,skip,entries,capacity,count,more);
    strcpy(current_path,path);current_skip=skip;current_epoch=epoch;*count=0;*more=0;
    if(*path)return PXA_STATUS_UNAVAILABLE;
    if(skip==0) {
        *count=capacity;*more=1;
        for(size_t i=0;i<capacity;++i) {char name[32];snprintf(name,sizeof(name),"game-%zu.gb",i);
            entries[i]=(pxa_file_picker_entry_t){0,1,strdup(name)};}
    } else {assert(skip==PXA_FILE_PICKER_PAGE);*count=2;
        entries[0]=(pxa_file_picker_entry_t){0,1,strdup("last.gb")};
        entries[1]=(pxa_file_picker_entry_t){0,2,strdup("Unavailable")};}
    return 0;
}
static void test_paging(void) {
    pxa_lvgl_file_picker_config_t config={.browse=paged,.app_name="Test",.purpose="Copy ROMs",.extensions="gb,gbc"};
    config.style.spacing=config.style.radius=4;
    pxa_lvgl_file_picker_t *p=pxa_lvgl_file_picker_create(&config);assert(p);
    press(p,PXA_UI_CONTROLLER_A);click_text("Next page");assert(current_skip==12);
    click_text("Unavailable");assert(!strcmp(current_path,"Unavailable"));
    /* Empty/error pages retain a reachable, clearly named parent action. */
    assert(find_text(lv_layer_top(),"Up"));pxa_lvgl_file_picker_back(p);
    assert(current_skip==12 && !current_path[0]);
    press(p,PXA_UI_CONTROLLER_A);assert(!strcmp(current_path,"Unavailable"));
    pxa_lvgl_file_picker_back(p);click_text("Storage");assert(!current_epoch);
    pxa_lvgl_file_picker_back(p);assert(pxa_lvgl_file_picker_state(p)==2);
    pxa_lvgl_file_picker_destroy(p);
}
#if LV_USE_SNAPSHOT
/* The row snapshot includes focus padding on some displays. Compare the ink
 * with its actual painted checkbox, independently of that extra padding. */
static void assert_check_centered(lv_obj_t *row) {
    lv_draw_buf_t *image=lv_snapshot_take(row,LV_COLOR_FORMAT_RGB888);
    assert(image);
    const int w=image->header.w,h=image->header.h;
    lv_area_t box={w,h,-1,-1},ink=box;
    for(int y=0;y<h;++y) {
        const lv_color_t *pixels=(const lv_color_t *)(image->data+y*image->header.stride);
        for(int x=0;x<w;++x) {
            const lv_color_t c=pixels[x];
            lv_area_t *bounds;
            if(c.green==255 && c.red==0 && c.blue==0) bounds=&box;
            else if(c.red>180 && c.blue>180 && c.green<75) bounds=&ink;
            else continue;
            bounds->x1=LV_MIN(bounds->x1,x);bounds->x2=LV_MAX(bounds->x2,x);
            bounds->y1=LV_MIN(bounds->y1,y);bounds->y2=LV_MAX(bounds->y2,y);
        }
    }
    lv_draw_buf_destroy(image);
    assert(ink.x2>ink.x1 && ink.y2>ink.y1);
    assert(ink.x1>box.x1 && ink.x2<box.x2 && ink.y1>box.y1 && ink.y2<box.y2);
    assert(abs((ink.x1-box.x1)-(box.x2-ink.x2))<=2);
    assert(abs((ink.y1-box.y1)-(box.y2-ink.y2))<=2);
}
#endif
static void test_geometry(lv_display_t *display,int width,int height,unsigned chinese,unsigned light,int dpi,int unit) {
    lv_display_set_dpi(display,dpi);
    lv_display_set_resolution(display,width,height);
    pxa_lvgl_file_picker_config_t c={.browse=browse,.app_name="Test emulator",.purpose="Select game files",.extensions="gb,gbc",
        .body_font=&lv_font_montserrat_16,.title_font=&lv_font_montserrat_20,.caption_font=&lv_font_montserrat_14,.chinese=chinese};
    c.style.spacing=c.style.radius=unit;c.style.label_font=&lv_font_montserrat_14;
    if (dpi >= 240) {
        c.body_font = dpi >= 300 ? &lv_font_montserrat_24 : &lv_font_montserrat_20;
        c.title_font = dpi >= 300 ? &lv_font_montserrat_28 : &lv_font_montserrat_24;
        c.caption_font = &lv_font_montserrat_16;
        c.style.label_font = dpi >= 300 ? &lv_font_montserrat_20 : &lv_font_montserrat_16;
    }
    c.style.panel=lv_color_hex(light?0xf5f5f5:0x202830);c.style.text=lv_color_hex(light?0x202830:0xf5f5f5);
    c.style.primary=lv_color_hex(0x00ff00);c.style.on_primary=lv_color_hex(0xff00ff);c.style.outline=lv_color_hex(0x667788);
    pxa_lvgl_file_picker_t *p=pxa_lvgl_file_picker_create(&c);assert(p);
    lv_obj_t *title=find_text(lv_layer_top(),chinese?"导入文件":"Import files");assert(title);
    lv_obj_t *panel=lv_obj_get_parent(lv_obj_get_parent(title));lv_obj_update_layout(panel);
    lv_area_t bounds;lv_obj_get_coords(panel,&bounds);
    const bool fullscreen=width<=120*unit && height<=120*unit;
    if(fullscreen) assert(bounds.x1==0 && bounds.y1==0 && bounds.x2==width-1 && bounds.y2==height-1);
    else assert(bounds.x1>0 && bounds.y1>0 && bounds.x2<width-1 && bounds.y2<height-1);
    assert(lv_obj_get_style_radius(panel,0)==(fullscreen?0:unit*4));
    assert(lv_obj_get_style_border_width(panel,0)==0);
    assert(lv_color_eq(lv_obj_get_style_bg_color(panel,0),c.style.panel));
    assert(lv_obj_get_style_text_font(title,0)==c.title_font);
    lv_obj_t *action=find_text(panel,chinese?"导入":"Import");assert(action);
    lv_obj_t *button=lv_obj_get_parent(action);lv_area_t area;lv_obj_get_coords(button,&area);
    assert(area.x1>bounds.x1 && area.x2<bounds.x2 && area.y1>bounds.y1 && area.y2<bounds.y2);
    assert(lv_obj_get_height(button)>=c.style.label_font->line_height+unit*4);
    assert(lv_obj_get_style_text_font(action,0)==c.style.label_font);
    assert(lv_obj_has_state(button,LV_STATE_DISABLED));
    lv_obj_t *volume=find_text(panel,"Storage");
    assert(volume);
    lv_obj_t *row=lv_obj_get_parent(volume);
    assert(lv_obj_get_height(row)>=c.body_font->line_height+unit*3);
    const int32_t leading=lv_obj_get_style_pad_left(row,0)-unit*4;
    const int32_t trailing=lv_obj_get_style_pad_right(row,0)-unit*4;
    assert(leading>=unit*7 && leading<=unit*8);
    assert(trailing>=unit*4 && trailing<=unit*5);
    assert(lv_obj_get_width(volume)>trailing);
    press(p,PXA_UI_CONTROLLER_A);press(p,PXA_UI_CONTROLLER_A);
    assert(!lv_obj_has_state(button,LV_STATE_DISABLED));
    assert(lv_color_eq(lv_obj_get_style_bg_color(button,0),c.style.primary));
#if LV_USE_SNAPSHOT
    assert_check_centered(lv_obj_get_parent(find_text(panel,"one.gb")));
#endif
    pxa_lvgl_file_picker_destroy(p);
}
static unsigned directory_available=1;
static pxa_status_t directory_check(void *context,uint64_t epoch,const char *path) {
    (void)context;assert(epoch==42);
    return !directory_available?PXA_STATUS_UNAVAILABLE:!strcmp(path,"Protected")?PXA_STATUS_DENIED:PXA_STATUS_OK;
}
static pxa_status_t directories(void *context,uint64_t epoch,const char *path,const char *filter,size_t skip,
    pxa_file_picker_entry_t *entries,size_t capacity,size_t *count,uint8_t *more) {
    (void)context;(void)filter;(void)capacity;assert(!skip);*count=0;*more=0;
    if(!epoch) {entries[0]=(pxa_file_picker_entry_t){42,2,strdup("Storage")};*count=1;return 0;}
    if(!*path) {
        entries[0]=(pxa_file_picker_entry_t){0,2,strdup("Empty")};
        entries[1]=(pxa_file_picker_entry_t){0,2,strdup("Protected")};*count=2;
    }
    return 0;
}
static void test_directory(void) {
    pxa_lvgl_file_picker_config_t c={.browse=directories,.check_directory=directory_check,
        .app_name="Reader",.purpose="Choose a library folder",.extensions="",.mode=PXA_FILE_PICKER_DIRECTORY};
    pxa_lvgl_file_picker_t *p=pxa_lvgl_file_picker_create(&c);assert(p);
    lv_obj_t *choose=find_text(lv_layer_top(),"Select folder");assert(choose);
    assert(lv_obj_has_state(lv_obj_get_parent(choose),LV_STATE_DISABLED));
    press(p,PXA_UI_CONTROLLER_A);click_text("Protected");press(p,PXA_UI_CONTROLLER_START);
    assert(pxa_lvgl_file_picker_state(p)==0); /* denied directory cannot confirm */
    pxa_lvgl_file_picker_back(p);click_text("Empty");
    directory_available=0;press(p,PXA_UI_CONTROLLER_START);assert(pxa_lvgl_file_picker_state(p)==0);
    directory_available=1;pxa_lvgl_file_picker_back(p);click_text("Empty");
    assert(find_text(lv_layer_top(),"No subfolders.\nYou can select this folder."));
    press(p,PXA_UI_CONTROLLER_START);assert(pxa_lvgl_file_picker_state(p)==1);
    size_t count;const pxa_file_choice_t *choice=pxa_lvgl_file_picker_selection(p,&count);
    assert(count==1 && choice[0].epoch==42 && !strcmp(choice[0].path,"Empty"));
    pxa_lvgl_file_picker_destroy(p);
    p=pxa_lvgl_file_picker_create(&c);press(p,PXA_UI_CONTROLLER_A);press(p,PXA_UI_CONTROLLER_START);
    choice=pxa_lvgl_file_picker_selection(p,&count);assert(count==1 && choice[0].epoch==42 && !choice[0].path[0]);
    pxa_lvgl_file_picker_destroy(p);
    c.max_path_bytes=4;p=pxa_lvgl_file_picker_create(&c);assert(p);
    press(p,PXA_UI_CONTROLLER_A);click_text("Empty");press(p,PXA_UI_CONTROLLER_START);
    choice=pxa_lvgl_file_picker_selection(p,&count);assert(count==1 && !choice[0].path[0]);
    pxa_lvgl_file_picker_destroy(p); /* overlong child was rejected, never truncated */
    c.multiple=1;assert(!pxa_lvgl_file_picker_create(&c));
}
static void test_directory_geometry(lv_display_t *display,int width,int height,int chinese) {
    lv_display_set_resolution(display,width,height);
    pxa_lvgl_file_picker_config_t c={.browse=directories,.extensions="",
        .body_font=&lv_font_montserrat_16,.title_font=&lv_font_montserrat_20,
        .caption_font=&lv_font_montserrat_14,.mode=PXA_FILE_PICKER_DIRECTORY,.chinese=chinese};
    c.style.spacing=c.style.radius=4;c.style.label_font=&lv_font_montserrat_16;
    pxa_lvgl_file_picker_t *p=pxa_lvgl_file_picker_create(&c);assert(p);
    lv_obj_t *title=find_text(lv_layer_top(),chinese?"选择文件夹":"Choose folder");assert(title);
    lv_obj_t *panel=lv_obj_get_parent(lv_obj_get_parent(title));lv_obj_update_layout(panel);
    lv_obj_t *action=find_text(panel,chinese?"选择此文件夹":"Select folder");assert(action);
    lv_area_t bounds,button;lv_obj_get_coords(panel,&bounds);lv_obj_get_coords(lv_obj_get_parent(action),&button);
    if(width<=480 && height<=480)
        assert(bounds.x1==0 && bounds.y1==0 && bounds.x2==width-1 && bounds.y2==height-1);
    else assert(bounds.x1>0 && bounds.y1>0 && bounds.x2<width-1 && bounds.y2<height-1);
    assert(button.x1>bounds.x1 && button.x2<bounds.x2 && button.y2<bounds.y2);
    pxa_lvgl_file_picker_destroy(p);
}
int main(void) {
    lv_init();lv_display_t *display=lv_display_create(320,240);assert(display);
    static uint8_t pixels[320*40*4];lv_display_set_buffers(display,pixels,NULL,sizeof(pixels),LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display,flush);
    test(0);test(1);assert(notifications==4);
    /* Native shells route Back independently of the desktop focus group. */
    pxa_lvgl_file_picker_config_t config={.browse=browse,.changed=changed,.overlay=overlay,
        .app_name="Native",.purpose="Copy ROMs",.extensions="gb,gbc"};
    pxa_lvgl_file_picker_t *picker=pxa_lvgl_file_picker_create(&config);assert(picker);
    pxa_lvgl_file_picker_back(picker);assert(pxa_lvgl_file_picker_state(picker)==2);
    assert(notifications==5);pxa_lvgl_file_picker_destroy(picker);
    test_paging();
    test_geometry(display,320,240,1,0,160,4);test_geometry(display,240,320,0,1,160,4);
    test_geometry(display,480,320,0,1,160,4);test_geometry(display,800,480,1,0,305,6);
    test_geometry(display,480,480,1,0,305,6);test_geometry(display,480,480,0,1,240,5);
    test_directory();
    test_directory_geometry(display,320,240,1);test_directory_geometry(display,240,320,0);
    test_directory_geometry(display,480,320,0);test_directory_geometry(display,800,480,1);
    lv_display_delete(display);lv_deinit();
    puts("PASS: single/multi/directory, empty/root folders, grant recheck, parent navigation, page/focus, errors, Back, theme/fonts, compact/large geometry and 160/240/305 DPI");
}
