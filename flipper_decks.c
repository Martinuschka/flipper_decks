#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <dialogs/dialogs.h>
#include <storage/storage.h>
#include <stdlib.h>
#include <string.h>

#define FLIPPER_DECKS_MAX_HISTORY 4096
#define FLIPPER_DECKS_LINE_SIZE 256
#define FLIPPER_DECKS_APP_DATA_PATH "/ext/apps_data/flipper_decks"

typedef struct {
    char* front;
    char* back;
} DeckCard;

typedef struct {
    Gui* gui;
    ViewPort* view_port;
    DeckCard* cards;
    size_t card_count;
    size_t card_capacity;
    size_t* history;
    size_t history_count;
    size_t history_position;
    size_t made_count;
    bool answer_visible;
    bool should_exit;
} App;

static void app_draw_text_wrapped(
    Canvas* canvas,
    const char* text,
    int32_t y,
    bool primary,
    size_t max_lines) {
    if(!text || !text[0]) return;

    canvas_set_font(canvas, primary ? FontPrimary : FontSecondary);

    char line[FLIPPER_DECKS_LINE_SIZE];
    const char* start = text;
    int32_t current_y = y;
    size_t rendered_lines = 0;

    while(*start && rendered_lines < max_lines) {
        size_t char_count = 0;
        size_t byte_count = 0;
        size_t last_space_bytes = 0;
        size_t last_space_chars = 0;

        for(size_t i = 0; start[i] != '\0';) {
            unsigned char c = (unsigned char)start[i];
            size_t char_bytes = 1;
            if((c & 0xE0) == 0xC0) char_bytes = 2;
            if((c & 0xF0) == 0xE0) char_bytes = 3;
            if((c & 0xF8) == 0xF0) char_bytes = 4;

            if(byte_count + char_bytes >= sizeof(line)) break;

            memcpy(line + byte_count, start + i, char_bytes);
            byte_count += char_bytes;
            i += char_bytes;
            line[byte_count] = '\0';

            if(c == ' ' || c == '\t') {
                last_space_bytes = byte_count;
                last_space_chars = char_count + 1;
            }
            char_count++;

            if(canvas_string_width(canvas, line) > 124) {
                break;
            }
        }

        if(start[byte_count] != '\0' &&
           canvas_string_width(canvas, line) > 124 &&
           last_space_chars > 0) {
            byte_count = last_space_bytes;
            line[byte_count] = '\0';
        } else if(start[byte_count] != '\0' && line[byte_count] == '\0') {
            // Keep the current prefix at the widest pixel-fit.
        }

        if(byte_count == 0) byte_count = 1;
        line[byte_count] = '\0';

        canvas_draw_str(canvas, 2, current_y, line);
        start += byte_count;
        if(*start == ' ' || *start == '\t') start++;
        current_y += primary ? 12 : 11;
        rendered_lines++;
    }
}

static void app_draw(Canvas* canvas, void* context) {
    App* app = context;
    canvas_clear(canvas);

    if(app->card_count == 0) {
        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str(canvas, 2, 20, "No cards loaded");
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str(canvas, 2, 36, "Select a deck from SD card");
    } else {
        size_t card_index = app->history[app->history_position];
        DeckCard* card = &app->cards[card_index];
        app_draw_text_wrapped(canvas, card->front, 18, true, 2);

        if(app->answer_visible) {
            canvas_draw_line(canvas, 0, 36, 128, 36);
            app_draw_text_wrapped(canvas, card->back, 46, false, 1);
        } else {
            canvas_set_font(canvas, FontSecondary);
            canvas_draw_str(canvas, 2, 46, "OK / Up/Down to reveal");
        }

        canvas_draw_line(canvas, 0, 52, 128, 52);
    }

    canvas_set_font(canvas, FontSecondary);
    char status[32];
    snprintf(status, sizeof(status), "Questions: %zu", app->made_count);
    canvas_draw_str(canvas, 2, 62, status);
}

static void app_input(InputEvent* event, void* context) {
    App* app = context;
    if(event->type != InputTypeShort) return;

    if(event->key == InputKeyBack) {
        app->should_exit = true;
        return;
    }

    if(app->card_count == 0) return;

    if(event->key == InputKeyUp || event->key == InputKeyDown ||
       event->key == InputKeyOk) {
        app->answer_visible = true;
    } else if(event->key == InputKeyRight) {
        size_t next;
        do {
            next = furi_hal_random_get() % app->card_count;
        } while(app->card_count > 1 &&
                next == app->history[app->history_position]);

        app->history_position++;
        if(app->history_position >= FLIPPER_DECKS_MAX_HISTORY) {
            app->history_position = 0;
        }

        app->history[app->history_position] = next;
        app->history_count = app->history_position + 1;
        app->made_count++;
        app->answer_visible = false;
    } else if(event->key == InputKeyLeft) {
        if(app->history_position > 0) {
            app->history_position--;
            app->answer_visible = false;
        }
    }

    view_port_update(app->view_port);
}

static char* duplicate_trimmed(const char* source) {
    if(!source) return NULL;

    size_t start = 0;
    size_t end = strlen(source);
    while(start < end && (source[start] == ' ' || source[start] == '\t')) start++;
    while(end > start &&
          (source[end - 1] == ' ' || source[end - 1] == '\t' ||
           source[end - 1] == '\r' || source[end - 1] == '\n')) {
        end--;
    }

    size_t length = end - start;
    char* result = malloc(length + 1);
    if(!result) return NULL;
    memcpy(result, source + start, length);
    result[length] = '\0';
    return result;
}

static bool app_load_deck(App* app, const char* path) {
    Storage* storage = furi_record_open(RECORD_STORAGE);
    if(!storage) return false;

    File* file = storage_file_alloc(storage);
    bool success = false;

    if(storage_file_open(file, path, FSAM_READ, FSOM_OPEN_EXISTING)) {
        uint64_t file_size = storage_file_size(file);
        if(file_size > 0 && file_size < 16 * 1024 * 1024) {
            char* data = malloc((size_t)file_size + 1);
            if(data) {
                size_t read_size = storage_file_read(file, data, (size_t)file_size);
                data[read_size] = '\0';

                char* line = data;
                while(*line) {
                    char* newline = strchr(line, '\n');
                    if(newline) *newline = '\0';

                    if(*line != '#' && *line != '\0') {
                        char* tab = strchr(line, '\t');
                        if(tab) {
                            *tab = '\0';
                            char* front = duplicate_trimmed(line);
                            char* back = duplicate_trimmed(tab + 1);
                            if(front && back && front[0] && back[0]) {
                                if(app->card_count >= app->card_capacity) {
                                    size_t new_capacity =
                                        app->card_capacity ? app->card_capacity * 2 : 128;
                                    DeckCard* resized =
                                        realloc(app->cards, new_capacity * sizeof(DeckCard));
                                    if(resized) {
                                        app->cards = resized;
                                        app->card_capacity = new_capacity;
                                    }
                                }

                                if(app->card_count < app->card_capacity) {
                                    app->cards[app->card_count].front = front;
                                    app->cards[app->card_count].back = back;
                                    app->card_count++;
                                    front = NULL;
                                    back = NULL;
                                }
                            }
                            free(front);
                            free(back);
                        }
                    }

                    if(!newline) break;
                    line = newline + 1;
                }
                free(data);
                success = app->card_count > 0;
            }
        }
    }

    storage_file_close(file);
    storage_file_free(file);
    furi_record_close(RECORD_STORAGE);
    return success;
}

int32_t flipper_decks_app(void* p) {
    UNUSED(p);

    App* app = calloc(1, sizeof(App));
    if(!app) return 0;
    app->history = calloc(FLIPPER_DECKS_MAX_HISTORY, sizeof(size_t));
    if(!app->history) {
        free(app);
        return 0;
    }

    DialogsApp* dialogs = furi_record_open(RECORD_DIALOGS);
    FuriString* result_path = furi_string_alloc_set_str(FLIPPER_DECKS_APP_DATA_PATH);
    FuriString* base_path = furi_string_alloc_set_str(FLIPPER_DECKS_APP_DATA_PATH);
    DialogsFileBrowserOptions browser_options;
    dialog_file_browser_set_basic_options(&browser_options, ".tsv", NULL);
    browser_options.base_path = FLIPPER_DECKS_APP_DATA_PATH;
    browser_options.skip_assets = true;
    browser_options.hide_dot_files = true;

    if(dialogs && dialog_file_browser_show(
                      dialogs, result_path, base_path, &browser_options)) {
        app_load_deck(app, furi_string_get_cstr(result_path));
    }

    furi_string_free(base_path);
    furi_string_free(result_path);
    if(dialogs) furi_record_close(RECORD_DIALOGS);

    furi_hal_random_init();
    if(app->card_count > 0) {
        app->history[0] = furi_hal_random_get() % app->card_count;
        app->history_count = 1;
        app->history_position = 0;
        app->made_count = 1;
    }

    app->gui = furi_record_open(RECORD_GUI);
    app->view_port = view_port_alloc();
    view_port_draw_callback_set(app->view_port, app_draw, app);
    view_port_input_callback_set(app->view_port, app_input, app);
    gui_add_view_port(app->gui, app->view_port, GuiLayerFullscreen);

    while(!app->should_exit) {
        furi_delay_ms(20);
    }

    gui_remove_view_port(app->gui, app->view_port);
    view_port_free(app->view_port);
    furi_record_close(RECORD_GUI);

    for(size_t i = 0; i < app->card_count; i++) {
        free(app->cards[i].front);
        free(app->cards[i].back);
    }
    free(app->cards);
    free(app->history);
    free(app);

    return 0;
}
