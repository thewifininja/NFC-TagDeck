#include "tagdeck_deck.h"
#include "tagdeck_emulator.h"

#include <dialogs/dialogs.h>
#include <gui/gui.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>
#include <gui/view.h>
#include <gui/view_dispatcher.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>
#include <storage/storage.h>

#include <string.h>

#include <tagdeck_icons.h>

#define TAGDECK_DEFAULT_FOLDER EXT_PATH("nfc")

typedef enum {
    TagDeckEventPrevious = 1,
    TagDeckEventNext,
    TagDeckEventToggle,
    TagDeckEventRandomizeUid,
    TagDeckEventMenuLoad = 100,
    TagDeckEventMenuAbout,
} TagDeckEvent;

typedef enum {
    TagDeckViewDeck,
    TagDeckViewMenu,
    TagDeckViewAbout,
} TagDeckView;

typedef enum {
    TagDeckActionMenu,
    TagDeckActionBrowse,
    TagDeckActionExit,
} TagDeckAction;

typedef struct {
    size_t index;
    size_t count;
    bool running;
    char name[40];
    char protocol[24];
    char status[28];
} TagDeckViewModel;

typedef struct {
    Gui* gui;
    DialogsApp* dialogs;
    Storage* storage;
    NotificationApp* notifications;
    ViewDispatcher* dispatcher;
    View* view;
    Submenu* submenu;
    Widget* about;
    TagDeckDeck* deck;
    TagDeckEmulator* emulator;
    FuriString* path;
    size_t index;
    char status[28];
    TagDeckView current_view;
    TagDeckAction action;
} TagDeckApp;

static void tagdeck_set_emulation_light(TagDeckApp* app, bool enabled) {
    notification_message(
        app->notifications, enabled ? &sequence_blink_start_magenta : &sequence_blink_stop);
}

static void tagdeck_copy_text(char* destination, size_t size, const char* source) {
    strlcpy(destination, source ? source : "", size);
}

static void tagdeck_pretty_name(char* destination, size_t size, const char* filename) {
    tagdeck_copy_text(destination, size, filename);
    const size_t length = strlen(destination);
    if((length >= 4) && (strcasecmp(destination + length - 4, ".nfc") == 0)) {
        destination[length - 4] = '\0';
    }
    for(char* cursor = destination; *cursor; cursor++) {
        if(*cursor == '_') *cursor = ' ';
    }
}

static void tagdeck_refresh(TagDeckApp* app) {
    with_view_model(
        app->view,
        TagDeckViewModel * model,
        {
            model->index = app->index;
            model->count = app->deck->count;
            model->running = tagdeck_emulator_is_running(app->emulator);
            tagdeck_pretty_name(
                model->name,
                sizeof(model->name),
                app->deck->count ? tagdeck_deck_name(app->deck, app->index) : "");
            tagdeck_copy_text(
                model->protocol,
                sizeof(model->protocol),
                tagdeck_emulator_protocol_name(app->emulator));
            tagdeck_copy_text(model->status, sizeof(model->status), app->status);
        },
        true);
}

static void tagdeck_draw_callback(Canvas* canvas, void* context) {
    TagDeckViewModel* model = context;
    canvas_clear(canvas);

    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 11, "TagDeck");
    char counter[20];
    snprintf(counter, sizeof(counter), "%u / %u", (unsigned)(model->index + 1), (unsigned)model->count);
    canvas_draw_str_aligned(canvas, 126, 11, AlignRight, AlignBottom, counter);
    canvas_draw_line(canvas, 0, 14, 127, 14);

    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 3, 29, model->name);
    canvas_draw_str(canvas, 3, 41, model->protocol);
    canvas_draw_str(canvas, 3, 53, model->status);
    canvas_draw_str_aligned(
        canvas,
        125,
        63,
        AlignRight,
        AlignBottom,
        model->running ? "OK Pause" : "OK Resume");
    canvas_draw_str(canvas, 2, 63, "U/D Cycle  > UID");
}

static bool tagdeck_input_callback(InputEvent* event, void* context) {
    TagDeckApp* app = context;
    if((event->type != InputTypeShort) && (event->type != InputTypeRepeat)) return false;

    uint32_t custom_event = 0;
    if(event->key == InputKeyUp) {
        custom_event = TagDeckEventPrevious;
    } else if(event->key == InputKeyDown) {
        custom_event = TagDeckEventNext;
    } else if((event->key == InputKeyOk) && (event->type == InputTypeShort)) {
        custom_event = TagDeckEventToggle;
    } else if((event->key == InputKeyRight) && (event->type == InputTypeShort)) {
        custom_event = TagDeckEventRandomizeUid;
    }
    if(custom_event) {
        view_dispatcher_send_custom_event(app->dispatcher, custom_event);
        return true;
    }
    return false;
}

static void tagdeck_start_index(TagDeckApp* app, size_t index) {
    tagdeck_set_emulation_light(app, false);
    app->index = index;
    tagdeck_deck_make_path(app->deck, app->index, app->path);
    const TagDeckEmulatorResult result = tagdeck_emulator_load_and_start(
        app->emulator, furi_string_get_cstr(app->path));
    if(result == TagDeckEmulatorResultOk) {
        tagdeck_copy_text(app->status, sizeof(app->status), "Emulating");
        tagdeck_set_emulation_light(app, true);
    } else if(result == TagDeckEmulatorResultLoadFailed) {
        tagdeck_copy_text(app->status, sizeof(app->status), "Load failed");
    } else {
        tagdeck_copy_text(app->status, sizeof(app->status), "Protocol unsupported");
    }
    tagdeck_refresh(app);
}

static void tagdeck_menu_callback(void* context, uint32_t index) {
    TagDeckApp* app = context;
    view_dispatcher_send_custom_event(app->dispatcher, index);
}

static bool tagdeck_custom_event_callback(void* context, uint32_t event) {
    TagDeckApp* app = context;
    if(event == TagDeckEventMenuLoad) {
        app->action = TagDeckActionBrowse;
        view_dispatcher_stop(app->dispatcher);
        return true;
    } else if(event == TagDeckEventMenuAbout) {
        app->current_view = TagDeckViewAbout;
        view_dispatcher_switch_to_view(app->dispatcher, TagDeckViewAbout);
        return true;
    } else if((event == TagDeckEventPrevious) || (event == TagDeckEventNext)) {
        size_t index = app->index;
        if(event == TagDeckEventPrevious) {
            index = index ? index - 1 : app->deck->count - 1;
        } else {
            index = (index + 1) % app->deck->count;
        }
        tagdeck_start_index(app, index);
        return true;
    } else if(event == TagDeckEventToggle) {
        if(tagdeck_emulator_is_running(app->emulator)) {
            tagdeck_emulator_stop(app->emulator);
            tagdeck_set_emulation_light(app, false);
            tagdeck_copy_text(app->status, sizeof(app->status), "Paused");
        } else if(tagdeck_emulator_resume(app->emulator)) {
            tagdeck_copy_text(app->status, sizeof(app->status), "Emulating");
            tagdeck_set_emulation_light(app, true);
        }
        tagdeck_refresh(app);
        return true;
    } else if(event == TagDeckEventRandomizeUid) {
        const TagDeckRandomizeResult result =
            tagdeck_emulator_randomize_amiibo(app->emulator, app->storage);
        if(result == TagDeckRandomizeResultOk) {
            tagdeck_copy_text(app->status, sizeof(app->status), "New serial - emulating");
        } else if(result == TagDeckRandomizeResultKeyMissing) {
            tagdeck_copy_text(app->status, sizeof(app->status), "Missing key_retail.bin");
        } else if(result == TagDeckRandomizeResultKeyInvalid) {
            tagdeck_copy_text(app->status, sizeof(app->status), "Invalid key_retail.bin");
        } else if(result == TagDeckRandomizeResultAuthenticationFailed) {
            tagdeck_copy_text(app->status, sizeof(app->status), "Amiibo auth failed");
        } else {
            tagdeck_copy_text(app->status, sizeof(app->status), "Not an NTAG215 Amiibo");
        }
        tagdeck_set_emulation_light(
            app, tagdeck_emulator_is_running(app->emulator));
        tagdeck_refresh(app);
        return true;
    }
    return false;
}

static bool tagdeck_navigation_callback(void* context) {
    TagDeckApp* app = context;
    if(app->current_view == TagDeckViewAbout) {
        app->current_view = TagDeckViewMenu;
        view_dispatcher_switch_to_view(app->dispatcher, TagDeckViewMenu);
    } else if(app->current_view == TagDeckViewDeck) {
        tagdeck_emulator_stop(app->emulator);
        tagdeck_set_emulation_light(app, false);
        app->action = TagDeckActionBrowse;
        view_dispatcher_stop(app->dispatcher);
    } else {
        app->action = TagDeckActionExit;
        view_dispatcher_stop(app->dispatcher);
    }
    return true;
}

static bool tagdeck_select_folder(TagDeckApp* app, size_t* selected_index) {
    DialogsFileBrowserOptions options;
    dialog_file_browser_set_basic_options(&options, ".nfc", &I_Nfc_10px);
    options.base_path = EXT_PATH("");
    options.hide_dot_files = true;

    if(furi_string_empty(app->path)) {
        furi_string_set(app->path, TAGDECK_DEFAULT_FOLDER);
    }
    if(!dialog_file_browser_show(app->dialogs, app->path, app->path, &options)) return false;

    const char* selected_path = furi_string_get_cstr(app->path);
    const char* slash = strrchr(selected_path, '/');
    if(!slash || !slash[1]) return false;

    FuriString* folder = furi_string_alloc();
    furi_string_set_strn(folder, selected_path, slash - selected_path);
    const bool scanned =
        tagdeck_deck_scan(app->deck, app->storage, furi_string_get_cstr(folder));
    if(scanned) *selected_index = tagdeck_deck_find(app->deck, slash + 1);
    furi_string_free(folder);
    return scanned;
}

static TagDeckApp* tagdeck_app_alloc(void) {
    TagDeckApp* app = malloc(sizeof(TagDeckApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->dialogs = furi_record_open(RECORD_DIALOGS);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->deck = tagdeck_deck_alloc();
    app->emulator = tagdeck_emulator_alloc();
    app->path = furi_string_alloc();
    app->index = 0;
    app->status[0] = '\0';
    app->current_view = TagDeckViewMenu;
    app->action = TagDeckActionMenu;

    app->dispatcher = view_dispatcher_alloc();
    view_dispatcher_set_event_callback_context(app->dispatcher, app);
    view_dispatcher_set_custom_event_callback(app->dispatcher, tagdeck_custom_event_callback);
    view_dispatcher_set_navigation_event_callback(app->dispatcher, tagdeck_navigation_callback);

    app->view = view_alloc();
    view_allocate_model(app->view, ViewModelTypeLocking, sizeof(TagDeckViewModel));
    view_set_context(app->view, app);
    view_set_draw_callback(app->view, tagdeck_draw_callback);
    view_set_input_callback(app->view, tagdeck_input_callback);
    view_dispatcher_add_view(app->dispatcher, TagDeckViewDeck, app->view);

    app->submenu = submenu_alloc();
    submenu_set_header(app->submenu, "TagDeck");
    submenu_add_item(
        app->submenu,
        "Load files",
        TagDeckEventMenuLoad,
        tagdeck_menu_callback,
        app);
    submenu_add_item(
        app->submenu,
        "About",
        TagDeckEventMenuAbout,
        tagdeck_menu_callback,
        app);
    view_dispatcher_add_view(
        app->dispatcher, TagDeckViewMenu, submenu_get_view(app->submenu));

    app->about = widget_alloc();
    widget_add_text_scroll_element(
        app->about,
        0,
        0,
        128,
        64,
        "TagDeck NFC carousel\n\n"
        "Choose any .nfc file to load its folder as a deck.\n\n"
        "Up/Down: cycle files\n"
        "OK: pause/resume\n"
        "Right: new Amiibo serial\n"
        "Back: file browser\n\n"
        "Amiibo randomization needs key_retail.bin in the TagDeck app-data folder.");
    view_dispatcher_add_view(
        app->dispatcher, TagDeckViewAbout, widget_get_view(app->about));
    return app;
}

static void tagdeck_app_free(TagDeckApp* app) {
    tagdeck_set_emulation_light(app, false);
    tagdeck_emulator_free(app->emulator);
    view_dispatcher_remove_view(app->dispatcher, TagDeckViewAbout);
    widget_free(app->about);
    view_dispatcher_remove_view(app->dispatcher, TagDeckViewMenu);
    submenu_free(app->submenu);
    view_dispatcher_remove_view(app->dispatcher, TagDeckViewDeck);
    view_free(app->view);
    view_dispatcher_free(app->dispatcher);
    furi_string_free(app->path);
    tagdeck_deck_free(app->deck);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_DIALOGS);
    furi_record_close(RECORD_GUI);
    free(app);
}

int32_t tagdeck_app(void* p) {
    UNUSED(p);
    TagDeckApp* app = tagdeck_app_alloc();
    view_dispatcher_attach_to_gui(
        app->dispatcher, app->gui, ViewDispatcherTypeFullscreen);

    while(app->action != TagDeckActionExit) {
        if(app->action == TagDeckActionMenu) {
            app->current_view = TagDeckViewMenu;
            view_dispatcher_switch_to_view(app->dispatcher, TagDeckViewMenu);
            view_dispatcher_run(app->dispatcher);
        } else if(app->action == TagDeckActionBrowse) {
            size_t selected_index = 0;
            if(!tagdeck_select_folder(app, &selected_index)) {
                app->action = TagDeckActionMenu;
                continue;
            }

            tagdeck_start_index(app, selected_index);
            app->current_view = TagDeckViewDeck;
            view_dispatcher_switch_to_view(app->dispatcher, TagDeckViewDeck);
            view_dispatcher_run(app->dispatcher);
        }
    }
    tagdeck_app_free(app);
    return 0;
}
