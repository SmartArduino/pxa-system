/* SPDX-License-Identifier: MIT */
#include "pxa/lvgl/pxa_lvgl_file_picker.h"
#include "pxa/lvgl/pxa_lvgl_file_icon.h"
#include "pxa/lvgl/pxa_lvgl_symbol.h"
#include "pxa/ui.h"
#include "src/misc/lv_area_private.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { size_t skip,row; int32_t scroll; } picker_location_t;
struct pxa_lvgl_file_picker {
    pxa_lvgl_file_picker_config_t config;
    lv_obj_t *mask,*panel,*list,*path_label,*folder_label,*status,*use,*up,*cancel,*current_name,*progress;
    char *volume_name;
    lv_group_t *group;
    lv_obj_t *single_checked_row;
    lv_style_t row_style, active_style, focus_style;
    pxa_file_picker_entry_t entries[PXA_FILE_PICKER_PAGE];
    pxa_file_choice_t *choices;
    picker_location_t *history;
    size_t count,capacity,entry_count,skip,depth,history_capacity;
    uint64_t epoch,repeat_at;
    uint32_t previous;
    uint32_t progress_at;
    size_t progress_done;
    unsigned state;
    uint8_t directory_ready;
    int32_t unit,row_height,action_height,icon_size,indicator_size;
    char path[PXA_FS_SCOPED_MAX_PATH_BYTES+1];
    char extensions[PXA_FS_IMPORT_FILTER_MAX+1];
    char purpose[PXA_FS_IMPORT_PURPOSE_MAX+1];
};
static void render(pxa_lvgl_file_picker_t *p,const picker_location_t *restore);
static const char *tr(pxa_lvgl_file_picker_t *p,const char *zh,const char *en) {
    return p->config.chinese?zh:en;
}
static void changed(pxa_lvgl_file_picker_t *p) {
    if(p->config.changed)p->config.changed(p->config.context);
}
static void refresh_overlay(pxa_lvgl_file_picker_t *p) {
    if(p->config.overlay)p->config.overlay(p->mask,0);
}
static void notice(pxa_lvgl_file_picker_t *p,const char *text) {
    lv_obj_set_hidden(p->status,false);
    lv_label_set_text(p->status,text);refresh_overlay(p);
}
static void cancel(lv_event_t *e) {
    pxa_lvgl_file_picker_t *p=lv_event_get_user_data(e);p->state=2;changed(p);
}
static void ascend(pxa_lvgl_file_picker_t *p) {
    if(p->state)return;
    if(!p->epoch) {p->state=2;changed(p);return;}
    picker_location_t restore={0};
    if(p->depth)restore=p->history[--p->depth];
    p->skip=restore.skip;
    char *slash=strrchr(p->path,'/');
    if(!p->path[0])p->epoch=0;
    else if(slash)*slash=0;
    else p->path[0]=0;
    render(p,&restore);
}
static void up(lv_event_t *e) {ascend(lv_event_get_user_data(e));}
static void key(lv_event_t *e) {
    if(lv_event_get_key(e)==LV_KEY_ESC) {
        lv_event_stop_bubbling(e);pxa_lvgl_file_picker_back(lv_event_get_user_data(e));
    }
}
static lv_obj_t *label(lv_obj_t *parent,const lv_font_t *font) {
    lv_obj_t *l=lv_label_create(parent);
    lv_obj_set_style_text_font(l,font,0);lv_obj_set_style_text_line_space(l,0,0);
    lv_obj_set_height(l,font->line_height);lv_label_set_long_mode(l,LV_LABEL_LONG_DOT);
    return l;
}
static lv_obj_t *box(lv_obj_t *parent,lv_flex_flow_t flow,int32_t gap) {
    lv_obj_t *b=lv_obj_create(parent);lv_obj_remove_style_all(b);
    lv_obj_set_width(b,LV_PCT(100));lv_obj_set_height(b,LV_SIZE_CONTENT);
    lv_obj_set_scrollable(b,false);lv_obj_set_flex_flow(b,flow);
    lv_obj_set_style_pad_row(b,gap,0);lv_obj_set_style_pad_column(b,gap,0);
    return b;
}
static lv_obj_t *button(pxa_lvgl_file_picker_t *p,lv_obj_t *parent,const char *text,lv_event_cb_t cb) {
    lv_obj_t *b=lv_button_create(parent);
    pxa_lvgl_dialog_action_style(b,&p->config.style,PXA_LVGL_ACTION_SECONDARY);
    lv_obj_set_height(b,p->action_height);
    lv_obj_t *l=label(b,p->config.style.label_font);lv_obj_set_width(l,LV_PCT(100));
    lv_label_set_text(l,text);lv_obj_center(l);
    lv_obj_add_event_cb(b,cb,LV_EVENT_CLICKED,p);lv_obj_add_event_cb(b,key,LV_EVENT_KEY,p);
    return b;
}
static void selected_text(pxa_lvgl_file_picker_t *p) {
    lv_obj_t *text=lv_obj_get_child(p->use,0);
    lv_obj_set_hidden(p->status,!p->purpose[0]);
    if(strcmp(lv_label_get_text(p->status),p->purpose)) lv_label_set_text(p->status,p->purpose);
    if(p->config.mode==PXA_FILE_PICKER_DIRECTORY) {
        lv_label_set_text(text,tr(p,"选择此文件夹","Select folder"));
        if(p->directory_ready)lv_obj_remove_state(p->use,LV_STATE_DISABLED);
        else lv_obj_add_state(p->use,LV_STATE_DISABLED);
        return;
    }
    if(p->count) {
        lv_label_set_text_fmt(text,tr(p,"导入 (%u)","Import (%u)"),(unsigned)p->count);
        lv_obj_remove_state(p->use,LV_STATE_DISABLED);
    } else {
        lv_label_set_text(text,tr(p,"导入","Import"));lv_obj_add_state(p->use,LV_STATE_DISABLED);
    }
}
static int full_path(pxa_lvgl_file_picker_t *p,const char *name,char *out,size_t capacity) {
    int n=snprintf(out,capacity,"%s%s%s",p->path,p->path[0]?"/":"",name);
    return n>=0 && (size_t)n<capacity && (!p->config.max_path_bytes || n<=p->config.max_path_bytes);
}
static size_t selection_index(pxa_lvgl_file_picker_t *p,const char *path) {
    size_t i;
    for(i=0;i<p->count;++i)if(p->choices[i].epoch==p->epoch && !strcmp(p->choices[i].path,path))break;
    return i;
}
static int remember(pxa_lvgl_file_picker_t *p,size_t row) {
    if(p->depth==p->history_capacity) {
        size_t capacity=p->history_capacity?p->history_capacity*2:8;
        if(capacity>SIZE_MAX/sizeof(*p->history))return 0;
        void *memory=realloc(p->history,capacity*sizeof(*p->history));
        if(!memory) {notice(p,tr(p,"内存不足","Not enough memory"));return 0;}
        p->history=memory;p->history_capacity=capacity;
    }
    p->history[p->depth++]=(picker_location_t){p->skip,row,lv_obj_get_scroll_y(p->list)};
    return 1;
}
static void open_entry(lv_event_t *e) {
    pxa_lvgl_file_picker_t *p=lv_event_get_user_data(e);
    lv_obj_t *row=lv_event_get_current_target(e);size_t index=(size_t)(uintptr_t)lv_obj_get_user_data(row);
    char path[sizeof(p->path)];
    if(p->state || index>=p->entry_count)return;
    pxa_file_picker_entry_t *entry=&p->entries[index];
    if(!p->epoch) {
        char *name=malloc(strlen(entry->name)+1);if(!name)return;
        if(!remember(p,index)) {free(name);return;}
        strcpy(name,entry->name);free(p->volume_name);p->volume_name=name;
        p->epoch=entry->epoch;p->path[0]=0;p->skip=0;render(p,NULL);return;
    }
    if(!full_path(p,entry->name,path,sizeof(path))) {notice(p,tr(p,"路径过长","Path too long"));return;}
    if(entry->kind==PXA_FS_KIND_DIRECTORY) {
        if(!remember(p,index))return;
        strcpy(p->path,path);p->skip=0;render(p,NULL);return;
    }
    if(p->config.mode==PXA_FILE_PICKER_DIRECTORY)return;
    size_t i=selection_index(p,path);
    const bool selecting=i==p->count;
    if(!selecting) {free(p->choices[i].path);p->choices[i]=p->choices[--p->count];}
    else {
        if(p->count==p->capacity) {
            size_t capacity=p->capacity?p->capacity*2:8;
            if(capacity<p->capacity || capacity>UINT32_MAX || capacity>SIZE_MAX/sizeof(*p->choices))return;
            void *choices=realloc(p->choices,capacity*sizeof(*p->choices));
            if(!choices) {notice(p,tr(p,"内存不足","Not enough memory"));return;}
            p->choices=choices;p->capacity=capacity;
        }
        char *copy=malloc(strlen(path)+1);
        if(!copy) {notice(p,tr(p,"内存不足","Not enough memory"));return;}
        strcpy(copy,path);
        if(!p->config.multiple && p->count) {free(p->choices[0].path);p->count=0;}
        p->choices[p->count++]=(pxa_file_choice_t){p->epoch,copy};
    }
    if(!p->config.multiple) {
        if(p->single_checked_row && p->single_checked_row!=row)
            lv_obj_remove_state(p->single_checked_row,LV_STATE_CHECKED);
        p->single_checked_row=selecting?row:NULL;
    }
    lv_obj_set_state(row,LV_STATE_CHECKED,selecting);
    selected_text(p);refresh_overlay(p);
}
static void next_page(lv_event_t *e) {
    pxa_lvgl_file_picker_t *p=lv_event_get_user_data(e);p->skip+=p->entry_count;render(p,NULL);
}
static void previous_page(lv_event_t *e) {
    pxa_lvgl_file_picker_t *p=lv_event_get_user_data(e);
    p->skip=p->skip>PXA_FILE_PICKER_PAGE?p->skip-PXA_FILE_PICKER_PAGE:0;render(p,NULL);
}
static void refresh_scroll(lv_event_t *e) {refresh_overlay(lv_event_get_user_data(e));}
static void confirm(lv_event_t *e) {
    pxa_lvgl_file_picker_t *p=lv_event_get_user_data(e);
    if(p->config.mode==PXA_FILE_PICKER_DIRECTORY) {
        if(p->state || !p->epoch || !p->directory_ready)return;
        if(p->config.check_directory && p->config.check_directory(p->config.context,p->epoch,p->path)!=PXA_STATUS_OK) {
            p->directory_ready=0;selected_text(p);
            notice(p,tr(p,"此文件夹已不可用，请返回重选","Folder unavailable. Go up and choose again."));return;
        }
        char *path=malloc(strlen(p->path)+1);
        pxa_file_choice_t *choice=malloc(sizeof(*choice));
        if(!path || !choice) {free(path);free(choice);notice(p,tr(p,"内存不足","Not enough memory"));return;}
        strcpy(path,p->path);*choice=(pxa_file_choice_t){p->epoch,path};
        p->choices=choice;p->capacity=p->count=1;p->state=1;
        lv_obj_add_state(p->up,LV_STATE_DISABLED);lv_obj_add_state(p->use,LV_STATE_DISABLED);
        changed(p);return;
    }
    if(p->state || !p->count)return;
    p->state=1;p->single_checked_row=NULL;lv_obj_clean(p->list);
    p->current_name=label(p->list,p->config.body_font);lv_obj_set_width(p->current_name,LV_PCT(100));
    lv_label_set_long_mode(p->current_name,LV_LABEL_LONG_WRAP);lv_obj_set_height(p->current_name,LV_SIZE_CONTENT);
    p->progress=lv_bar_create(p->list);lv_obj_remove_style_all(p->progress);
    lv_obj_set_size(p->progress,LV_PCT(100),p->unit*2);lv_bar_set_range(p->progress,0,1000);
    lv_obj_set_style_radius(p->progress,p->config.style.radius,0);
    lv_obj_set_style_bg_color(p->progress,p->config.style.outline,0);lv_obj_set_style_bg_opa(p->progress,LV_OPA_COVER,0);
    lv_obj_set_style_radius(p->progress,p->config.style.radius,LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(p->progress,p->config.style.primary,LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(p->progress,LV_OPA_COVER,LV_PART_INDICATOR);
    lv_obj_add_state(p->use,LV_STATE_DISABLED);lv_obj_add_state(p->up,LV_STATE_DISABLED);
    if(p->group)lv_group_focus_obj(p->cancel);
    lv_label_set_text(p->folder_label,tr(p,"正在导入","Importing files"));
    lv_obj_set_hidden(p->path_label,false);
    lv_label_set_text(p->path_label,tr(p,"取消会保留已完成的文件","Cancel keeps completed files"));
    lv_obj_set_hidden(p->status,false);
    p->progress_done=SIZE_MAX;
    pxa_lvgl_file_picker_progress(p,0,p->count,0);changed(p);
}
static void init_row_styles(pxa_lvgl_file_picker_t *p) {
    const pxa_lvgl_dialog_style_t *s=&p->config.style;
    lv_style_init(&p->row_style);
    lv_style_set_width(&p->row_style,LV_PCT(100));
    lv_style_set_height(&p->row_style,p->row_height);
    lv_style_set_pad_left(&p->row_style,p->unit*4+p->icon_size);
    lv_style_set_pad_right(&p->row_style,p->unit*4+p->indicator_size);
    lv_style_set_text_color(&p->row_style,s->text);
    lv_style_set_radius(&p->row_style,s->radius*2);
    lv_style_init(&p->active_style);
    lv_style_set_bg_opa(&p->active_style,LV_OPA_COVER);
    lv_style_set_bg_color(&p->active_style,s->primary_container);
    lv_style_set_text_color(&p->active_style,s->on_primary_container);
    lv_style_init(&p->focus_style);
    lv_style_set_outline_width(&p->focus_style,2);
    lv_style_set_outline_pad(&p->focus_style,-2);
    lv_style_set_outline_color(&p->focus_style,s->primary);
}

static void draw_entry(lv_event_t *event) {
    pxa_lvgl_file_picker_t *p=lv_event_get_user_data(event);
    lv_obj_t *row=lv_event_get_current_target(event);
    const size_t index=(size_t)(uintptr_t)lv_obj_get_user_data(row);
    const pxa_lvgl_dialog_style_t *s=&p->config.style;
    const bool directory=p->entries[index].kind==PXA_FS_KIND_DIRECTORY;
    const bool checked=lv_obj_has_state(row,LV_STATE_CHECKED);
    lv_layer_t *layer=lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(row,&area);
    const int32_t center=(area.y1+area.y2+1)/2;
    const int32_t left=area.x1+p->unit*2;
    const int32_t top=center-p->icon_size/2;
    const lv_area_t icon={left,top,left+p->icon_size-1,top+p->icon_size-1};
    if(lv_area_is_on(&icon,&layer->_clip_area))
        pxa_lvgl_draw_file_icon(layer,&icon,directory,checked?s->on_primary_container:s->primary);
    if(index>0) {
        const lv_area_t rule={icon.x2+1+p->unit*2,area.y1,area.x2-p->unit*2,area.y1};
        if(lv_area_is_on(&rule,&layer->_clip_area)) {
            lv_draw_fill_dsc_t fill;
            lv_draw_fill_dsc_init(&fill);
            fill.color=lv_color_mix(s->outline,s->surface,LV_OPA_60);
            lv_draw_fill(layer,&fill,&rule);
        }
    }
    const int32_t size=p->indicator_size;
    const int32_t end=area.x2-p->unit*2;
    const lv_area_t marker={end-size+1,center-size/2,end,center-size/2+size-1};
    if(!lv_area_is_on(&marker,&layer->_clip_area)) return;
    if(!directory) {
        lv_draw_rect_dsc_t box;
        lv_draw_rect_dsc_init(&box);
        box.radius=p->config.multiple?s->radius:LV_RADIUS_CIRCLE;
        box.border_width=checked?0:LV_MAX(1,(p->unit+2)/4);
        box.border_color=s->muted;
        box.bg_opa=checked?LV_OPA_COVER:LV_OPA_TRANSP;
        box.bg_color=s->primary;
        lv_draw_rect(layer,&box,&marker);
        if(!checked) return;
    }
    pxa_lvgl_draw_symbol(layer,&marker,(size*3+2)/4,
        directory?PXA_LVGL_SYMBOL_RIGHT:PXA_LVGL_SYMBOL_CHECK,directory?s->muted:s->on_primary);
}

static void row(pxa_lvgl_file_picker_t *p,size_t index) {
    const pxa_file_picker_entry_t *entry=&p->entries[index];
    lv_obj_t *r=lv_button_create(p->list);
    lv_obj_remove_style_all(r);
    lv_obj_set_scrollable(r,false);
    lv_obj_add_style(r,&p->row_style,0);
    lv_obj_add_style(r,&p->active_style,LV_STATE_PRESSED);
    lv_obj_add_style(r,&p->active_style,LV_STATE_CHECKED);
    lv_obj_add_style(r,&p->focus_style,LV_STATE_FOCUS_KEY);
    lv_obj_add_style(r,&p->focus_style,LV_STATE_EDITED);
    lv_obj_set_user_data(r,(void*)(uintptr_t)index);
    lv_obj_add_event_cb(r,draw_entry,LV_EVENT_DRAW_MAIN,p);
    lv_obj_add_event_cb(r,open_entry,LV_EVENT_CLICKED,p);
    lv_obj_add_event_cb(r,key,LV_EVENT_KEY,p);
    lv_obj_t *name=label(r,p->config.body_font);
    lv_obj_set_width(name,LV_PCT(100));
    lv_label_set_text(name,entry->name);
    lv_obj_align(name,LV_ALIGN_LEFT_MID,0,0);
    if(p->count && entry->kind==PXA_FS_KIND_REGULAR) {
        char path[sizeof(p->path)];
        if(full_path(p,entry->name,path,sizeof(path)) && selection_index(p,path)<p->count) {
            lv_obj_add_state(r,LV_STATE_CHECKED);
            if(!p->config.multiple) p->single_checked_row=r;
        }
    }
    if(p->group) lv_group_add_obj(p->group,r);
}
static void empty(pxa_lvgl_file_picker_t *p,const char *message) {
    lv_obj_t *text=label(p->list,p->config.body_font);lv_obj_set_width(text,LV_PCT(100));
    lv_obj_set_height(text,LV_SIZE_CONTENT);lv_label_set_long_mode(text,LV_LABEL_LONG_WRAP);
    lv_label_set_text(text,message);lv_obj_set_style_text_color(text,p->config.style.muted,0);
}
static void render(pxa_lvgl_file_picker_t *p,const picker_location_t *restore) {
    uint8_t more=0;
    p->single_checked_row=NULL;
    if(p->group)lv_group_remove_all_objs(p->group);
    lv_obj_clean(p->list);
    for(size_t i=0;i<p->entry_count;++i) {free(p->entries[i].name);p->entries[i].name=NULL;}
    p->entry_count=0;p->directory_ready=0;selected_text(p);
    const char *leaf=strrchr(p->path,'/');
    lv_label_set_text(p->folder_label,!p->epoch?tr(p,"选择存储设备","Choose storage"):
        p->path[0]?(leaf?leaf+1:p->path):p->volume_name);
    lv_obj_set_hidden(p->path_label,!p->path[0]);
    if(p->path[0]) lv_label_set_text_fmt(p->path_label,"%s / %s",p->volume_name,p->path);
    lv_label_set_text(lv_obj_get_child(p->up,0),p->epoch && !p->path[0]?tr(p,"存储设备","Storage"):tr(p,"上一级","Up"));
    lv_obj_set_hidden(p->up,!p->epoch);
    if(p->epoch)lv_obj_remove_state(p->up,LV_STATE_DISABLED);else lv_obj_add_state(p->up,LV_STATE_DISABLED);
    if(p->group)lv_group_add_obj(p->group,p->up);
    pxa_status_t status=p->config.browse(p->config.context,p->epoch,p->path,p->extensions,p->skip,
        p->entries,PXA_FILE_PICKER_PAGE,&p->entry_count,&more);
    if(status!=PXA_STATUS_OK) {
        for(size_t i=0;i<p->entry_count;++i) {free(p->entries[i].name);p->entries[i].name=NULL;}
        p->entry_count=0;empty(p,tr(p,"目录不可用\n请返回上一级重新选择","Folder unavailable.\nGo up and choose again."));
    } else {
        if(p->config.mode==PXA_FILE_PICKER_DIRECTORY && p->epoch) {
            p->directory_ready=!p->config.check_directory ||
                p->config.check_directory(p->config.context,p->epoch,p->path)==PXA_STATUS_OK;
            selected_text(p);
            if(!p->directory_ready) {
                lv_obj_set_hidden(p->status,false);
                lv_label_set_text(p->status,tr(p,"此位置不可授权，请选择其他文件夹","This location cannot be shared. Choose another folder."));
            }
        }
        if(!p->entry_count) {
            const char *message=!p->epoch?tr(p,"没有可用的存储设备","No storage available."):
                p->config.mode!=PXA_FILE_PICKER_DIRECTORY?
                tr(p,"没有匹配的文件\n可以返回上一级继续查找","No matching files.\nGo up to another folder."):
                p->directory_ready?tr(p,"没有子文件夹\n可选择当前文件夹","No subfolders.\nYou can select this folder."):
                tr(p,"没有子文件夹\n请返回上一级重新选择","No subfolders.\nGo up and choose again.");
            empty(p,message);
        }
        for(size_t i=0;i<p->entry_count;++i)row(p,i);
        if(p->skip) {
            lv_obj_t *b=button(p,p->list,tr(p,"上一页","Previous page"),previous_page);
            lv_obj_set_width(b,LV_PCT(100));if(p->group)lv_group_add_obj(p->group,b);
        }
        if(more) {
            lv_obj_t *b=button(p,p->list,tr(p,"下一页","Next page"),next_page);
            lv_obj_set_width(b,LV_PCT(100));if(p->group)lv_group_add_obj(p->group,b);
        }
    }
    if(p->group) {lv_group_add_obj(p->group,p->cancel);lv_group_add_obj(p->group,p->use);}
    /* Also preselect the restored row for the native board's existing group.
     * It will recollect new rows without selecting or clicking a held key. */
    size_t index=restore && restore->row<p->entry_count?restore->row:0;
    lv_obj_t *focus=p->entry_count?lv_obj_get_child(p->list,(int32_t)index):p->epoch?p->up:p->cancel;
    lv_group_t *group=p->group?p->group:lv_obj_get_group(p->up);
    if(group) {
        if(lv_obj_get_group(focus)!=group)lv_group_add_obj(group,focus);
        lv_group_focus_obj(focus);
    }
    lv_obj_update_layout(p->panel);
    lv_obj_scroll_to_y(p->list,restore?restore->scroll:0,LV_ANIM_OFF);
    if(restore && p->entry_count)lv_obj_scroll_to_view(focus,LV_ANIM_OFF);
    refresh_overlay(p);
}
pxa_lvgl_file_picker_t *pxa_lvgl_file_picker_create(const pxa_lvgl_file_picker_config_t *c) {
    if(!c || !c->browse || !c->extensions || strlen(c->extensions)>PXA_FS_IMPORT_FILTER_MAX ||
        (c->purpose && strlen(c->purpose)>PXA_FS_IMPORT_PURPOSE_MAX) ||
        (c->mode!=PXA_FILE_PICKER_IMPORT && c->mode!=PXA_FILE_PICKER_DIRECTORY) ||
        (c->mode==PXA_FILE_PICKER_DIRECTORY && c->multiple) ||
        c->max_path_bytes>PXA_FS_SCOPED_MAX_PATH_BYTES)return NULL;
    pxa_lvgl_file_picker_t *p=calloc(1,sizeof(*p));if(!p)return NULL;
    p->config=*c;strcpy(p->extensions,c->extensions);strcpy(p->purpose,c->purpose?c->purpose:"");
    p->unit=c->style.spacing>0?c->style.spacing:4;
    if(!p->config.body_font)p->config.body_font=LV_FONT_DEFAULT;
    if(!p->config.title_font)p->config.title_font=p->config.body_font;
    if(!p->config.caption_font)p->config.caption_font=p->config.body_font;
    if(!p->config.style.label_font)p->config.style.label_font=p->config.body_font;
    p->config.style.spacing=p->unit;
    const int32_t w=lv_display_get_horizontal_resolution(NULL),h=lv_display_get_vertical_resolution(NULL);
    const int compact=h<80*p->unit;
    const bool fullscreen=w<=120*p->unit && h<=120*p->unit;
    const int32_t margin=p->unit*(compact?2:3),padding=p->unit*(compact?2:3),gap=p->unit*(compact?1:2);
    p->action_height=p->config.style.label_font->line_height+p->unit*(compact?4:5);
    /* The shell's four-pixel spacing unit gives a 30 px leading icon
     * and an 18 px trailing control at the base density. */
    p->icon_size=(p->unit*15+1)/2;
    p->indicator_size=(p->unit*9+1)/2;
    p->row_height=LV_MAX(p->icon_size,p->config.body_font->line_height)+p->unit*(compact?3:4);
    init_row_styles(p);
    if(!c->overlay)p->group=lv_group_create();
    p->mask=lv_obj_create(lv_layer_top());lv_obj_remove_style_all(p->mask);
    lv_obj_set_size(p->mask,LV_PCT(100),LV_PCT(100));lv_obj_set_scrollable(p->mask,false);
    lv_obj_set_style_bg_color(p->mask,fullscreen?c->style.panel:lv_color_black(),0);
    lv_obj_set_style_bg_opa(p->mask,fullscreen?LV_OPA_COVER:LV_OPA_60,0);
    lv_obj_set_click_focusable(p->mask,false);lv_obj_set_clickable(p->mask,true);
    p->panel=box(p->mask,LV_FLEX_FLOW_COLUMN,gap);pxa_lvgl_dialog_panel_style(p->panel,&p->config.style);
    const int32_t width=fullscreen?w:w-2*margin,height=fullscreen?h:h-2*margin;
    lv_obj_set_size(p->panel,width>120*p->unit?120*p->unit:width,height>140*p->unit?140*p->unit:height);
    if(fullscreen) {
        lv_obj_set_style_radius(p->panel,0,0);
        lv_obj_set_style_bg_opa(p->panel,LV_OPA_TRANSP,0);
    }
    lv_obj_center(p->panel);lv_obj_set_style_pad_all(p->panel,padding,0);lv_obj_set_style_pad_row(p->panel,gap,0);
    lv_obj_set_style_text_font(p->panel,p->config.body_font,0);
    lv_obj_t *header=box(p->panel,LV_FLEX_FLOW_ROW,p->unit*2);
    lv_obj_set_flex_align(header,LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_CENTER);
    lv_obj_t *title=label(header,p->config.title_font);lv_label_set_text(title,
        c->mode==PXA_FILE_PICKER_DIRECTORY?tr(p,"选择文件夹","Choose folder"):tr(p,"导入文件","Import files"));
    lv_obj_t *app=label(header,p->config.caption_font);lv_obj_set_width(app,0);lv_obj_set_flex_grow(app,1);
    lv_obj_set_style_text_align(app,LV_TEXT_ALIGN_RIGHT,0);lv_obj_set_style_text_color(app,c->style.muted,0);
    lv_label_set_text(app,c->app_name?c->app_name:"");
    p->status=label(p->panel,p->config.caption_font);lv_obj_set_width(p->status,LV_PCT(100));
    if(h>=16*p->config.caption_font->line_height) {
        lv_label_set_long_mode(p->status,LV_LABEL_LONG_WRAP);
        lv_obj_set_height(p->status,LV_SIZE_CONTENT);
        lv_obj_set_style_max_height(p->status,2*p->config.caption_font->line_height,0);
    }
    lv_obj_set_style_text_color(p->status,c->style.muted,0);
    lv_obj_t *navigation=box(p->panel,LV_FLEX_FLOW_ROW,p->unit*2);
    lv_obj_set_flex_align(navigation,LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_CENTER);
    p->up=button(p,navigation,tr(p,"上一级","Up"),up);
    lv_obj_set_width(p->up,p->config.style.label_font->line_height*4+p->unit*4);
    lv_obj_t *location=box(navigation,LV_FLEX_FLOW_COLUMN,0);lv_obj_set_width(location,0);lv_obj_set_flex_grow(location,1);
    p->folder_label=label(location,p->config.body_font);lv_obj_set_width(p->folder_label,LV_PCT(100));
    p->path_label=label(location,p->config.caption_font);lv_obj_set_width(p->path_label,LV_PCT(100));
    lv_obj_set_style_text_color(p->path_label,c->style.muted,0);
    p->list=box(p->panel,LV_FLEX_FLOW_COLUMN,0);lv_obj_set_height(p->list,0);lv_obj_set_flex_grow(p->list,1);
    lv_obj_set_scrollable(p->list,true);lv_obj_set_scroll_dir(p->list,LV_DIR_VER);
    lv_obj_set_scrollbar_mode(p->list,LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_pad_all(p->list,p->unit,0);lv_obj_set_style_radius(p->list,c->style.radius*2,0);
    lv_obj_set_style_border_width(p->list,0,0);
    lv_obj_set_style_bg_color(p->list,c->style.surface,0);lv_obj_set_style_bg_opa(p->list,LV_OPA_COVER,0);
    lv_obj_set_style_width(p->list,p->unit>2?p->unit/2:1,LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(p->list,c->style.outline,LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(p->list,LV_OPA_60,LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(p->list,LV_RADIUS_CIRCLE,LV_PART_SCROLLBAR);
    lv_obj_add_event_cb(p->list,refresh_scroll,LV_EVENT_SCROLL_END,p);
    lv_obj_t *footer=box(p->panel,LV_FLEX_FLOW_ROW,p->unit*2);
    p->cancel=button(p,footer,tr(p,"取消","Cancel"),cancel);
    p->use=button(p,footer,tr(p,"导入","Import"),confirm);
    pxa_lvgl_dialog_action_style(p->use,&p->config.style,PXA_LVGL_ACTION_PRIMARY);
    lv_obj_set_width(p->cancel,0);lv_obj_set_flex_grow(p->cancel,1);
    lv_obj_set_width(p->use,0);lv_obj_set_flex_grow(p->use,2);
    p->config.overlay=NULL;
    render(p,NULL);
    p->config.overlay=c->overlay;
    if(c->overlay)c->overlay(p->mask,1);
    return p;
}
void pxa_lvgl_file_picker_destroy(pxa_lvgl_file_picker_t *p) {
    if(!p)return;
    if(p->config.overlay)p->config.overlay(p->mask,-1);
    lv_obj_delete(p->mask);if(p->group)lv_group_delete(p->group);
    lv_style_reset(&p->row_style);lv_style_reset(&p->active_style);lv_style_reset(&p->focus_style);
    for(size_t i=0;i<p->entry_count;++i)free(p->entries[i].name);
    for(size_t i=0;i<p->count;++i)free(p->choices[i].path);
    free(p->history);free(p->volume_name);free(p->choices);free(p);
}
unsigned pxa_lvgl_file_picker_state(const pxa_lvgl_file_picker_t *p) {return p?p->state:2;}
const pxa_file_choice_t *pxa_lvgl_file_picker_selection(const pxa_lvgl_file_picker_t *p,size_t *count) {
    *count=p->count;return p->choices;
}
void pxa_lvgl_file_picker_progress(pxa_lvgl_file_picker_t *p,size_t done,size_t total,uint64_t bytes) {
    if(!p || p->state!=1 || p->config.mode!=PXA_FILE_PICKER_IMPORT)return;
    const uint32_t now=lv_tick_get();
    const bool next_file=done!=p->progress_done;
    if(!next_file && lv_tick_elaps(p->progress_at)<100) return;
    p->progress_at=now;
    p->progress_done=done;
    if(next_file && done<p->count) {
        const char *name=strrchr(p->choices[done].path,'/');
        lv_label_set_text(p->current_name,name?name+1:p->choices[done].path);
    }
    lv_label_set_text_fmt(p->status,tr(p,"已完成 %u/%u · %llu KiB","Copied %u/%u · %llu KiB"),
        (unsigned)done,(unsigned)total,(unsigned long long)(bytes/1024));
    lv_bar_set_value(p->progress,total?(int32_t)((uint64_t)done*1000/total):0,LV_ANIM_OFF);
    refresh_overlay(p);
}
void pxa_lvgl_file_picker_back(pxa_lvgl_file_picker_t *p) {
    if(!p)return;
    if(p->state) {p->state=2;changed(p);}else ascend(p);
}
void pxa_lvgl_file_picker_controller(pxa_lvgl_file_picker_t *p,uint32_t buttons,uint64_t now) {
    if(!p || !p->group)return;
    uint32_t pressed=buttons&~p->previous;p->previous=buttons;
    const uint32_t dirs=PXA_UI_CONTROLLER_UP|PXA_UI_CONTROLLER_DOWN|PXA_UI_CONTROLLER_LEFT|PXA_UI_CONTROLLER_RIGHT;
    if(pressed&dirs)p->repeat_at=now+350000;
    else if((buttons&dirs) && now>=p->repeat_at) {pressed|=buttons&dirs;p->repeat_at=now+90000;}
    if(pressed&PXA_UI_CONTROLLER_B) {pxa_lvgl_file_picker_back(p);return;}
    if(pressed&(PXA_UI_CONTROLLER_UP|PXA_UI_CONTROLLER_LEFT))lv_group_focus_prev(p->group);
    else if(pressed&(PXA_UI_CONTROLLER_DOWN|PXA_UI_CONTROLLER_RIGHT))lv_group_focus_next(p->group);
    if(pressed&PXA_UI_CONTROLLER_A) {
        lv_obj_t *focused=lv_group_get_focused(p->group);
        if(focused && !lv_obj_has_state(focused,LV_STATE_DISABLED))lv_obj_send_event(focused,LV_EVENT_CLICKED,NULL);
    }
    if(pressed&PXA_UI_CONTROLLER_START)lv_obj_send_event(p->use,LV_EVENT_CLICKED,NULL);
}
