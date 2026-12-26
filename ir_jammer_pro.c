#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_infrared.h>
#include <furi_hal_random.h>
#include <gui/gui.h>
#include <input/input.h>
#include <notification/notification_messages.h>

typedef enum {
    JamModeSweep = 0,
    JamMode38k,
    JamMode36k,
    JamMode40k,
    JamMode56k,
    JamModeCount
} JamMode;

static const char* mode_names[JamModeCount] = {
    "< AUTO SWEEP (ALL) >",
    "< FIXED: 38.0 kHz >",
    "< FIXED: 36.0 kHz >",
    "< FIXED: 40.0 kHz >",
    "< FIXED: 56.0 kHz >",
};

static const uint32_t sweep_freqs[4] = {38000, 36000, 40000, 56000};

typedef struct {
    bool is_jamming;
    bool running;
    JamMode mode;
    uint8_t anim_frame;
    uint32_t current_freq;
} AppState;

static void render_callback(Canvas* canvas, void* ctx) {
    AppState* state = (AppState*)ctx;
    canvas_clear(canvas);

    // Внешняя рамка и шапка
    canvas_draw_rframe(canvas, 0, 0, 128, 64, 3);
    canvas_draw_box(canvas, 0, 0, 128, 13);
    canvas_set_color(canvas, ColorWhite);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 7, AlignCenter, AlignCenter, "IR JAMMER PRO");
    canvas_set_color(canvas, ColorBlack);

    // Блок выбора режима (стрелки влево/вправо)
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 64, 21, AlignCenter, AlignCenter, mode_names[state->mode]);

    // Центральный статус-блок
    if(state->is_jamming) {
        canvas_draw_rbox(canvas, 8, 29, 112, 19, 2);
        canvas_set_color(canvas, ColorWhite);
        canvas_set_font(canvas, FontPrimary);

        char status_buf[32];
        snprintf(status_buf, sizeof(status_buf), "JAMMING: %lu kHz", state->current_freq / 1000);
        canvas_draw_str_aligned(canvas, 64, 36, AlignCenter, AlignCenter, status_buf);

        // Анимированная полоса помех
        for(int x = 12; x < 116; x += 6) {
            if(((x / 6) + state->anim_frame) % 2 == 0) {
                canvas_draw_box(canvas, x, 43, 4, 3);
            }
        }
        canvas_set_color(canvas, ColorBlack);
    } else {
        canvas_draw_rframe(canvas, 8, 29, 112, 19, 2);
        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str_aligned(canvas, 64, 39, AlignCenter, AlignCenter, "READY TO BLOCK");
    }

    // Нижняя панель подсказок
    canvas_set_font(canvas, FontSecondary);
    if(state->is_jamming) {
        canvas_draw_str_aligned(canvas, 64, 56, AlignCenter, AlignCenter, "[OK] Stop    [Back] Exit");
    } else {
        canvas_draw_str_aligned(canvas, 64, 56, AlignCenter, AlignCenter, "[OK] Start   [</>] Freq");
    }
}

static void input_callback(InputEvent* input_event, void* ctx) {
    FuriMessageQueue* event_queue = (FuriMessageQueue*)ctx;
    furi_message_queue_put(event_queue, input_event, FuriWaitForever);
}

// Генератор рваных псевдослучайных импульсов (сбивает АРУ фотоприёмника ТВ)
static FuriHalInfraredTxGetDataState ir_tx_callback(void* context, uint32_t* duration, bool* level) {
    UNUSED(context);
    static bool current_level = true;
    static uint32_t lfsr = 0xACE1u;

    // Быстрый сдвиговый регистр для случайной длительности от 60 до 440 мкс
    uint32_t bit = ((lfsr >> 0) ^ (lfsr >> 2) ^ (lfsr >> 3) ^ (lfsr >> 5)) & 1;
    lfsr = (lfsr >> 1) | (bit << 15);

    *duration = 60 + (lfsr % 380);
    *level = current_level;
    current_level = !current_level;
    return FuriHalInfraredTxGetDataStateOk;
}

static uint32_t get_target_freq(AppState* state, uint8_t sweep_idx) {
    switch(state->mode) {
    case JamMode38k:
        return 38000;
    case JamMode36k:
        return 36000;
    case JamMode40k:
        return 40000;
    case JamMode56k:
        return 56000;
    case JamModeSweep:
    default:
        return sweep_freqs[sweep_idx % 4];
    }
}

static void start_tx(uint32_t freq) {
    if(furi_hal_infrared_is_busy()) {
        furi_hal_infrared_async_tx_stop();
    }
    furi_hal_infrared_async_tx_set_data_isr_callback(ir_tx_callback, NULL);
    // Скважность 0.50 даёт максимальную среднюю мощность ИК-диода без перегрева
    furi_hal_infrared_async_tx_start(freq, 0.50f);
}

int32_t ir_jammer_pro_app(void* p) {
    UNUSED(p);
    AppState state = {
        .is_jamming = false,
        .running = true,
        .mode = JamModeSweep,
        .anim_frame = 0,
        .current_freq = 38000,
    };

    FuriMessageQueue* event_queue = furi_message_queue_alloc(8, sizeof(InputEvent));
    ViewPort* view_port = view_port_alloc();
    view_port_draw_callback_set(view_port, render_callback, &state);
    view_port_input_callback_set(view_port, input_callback, event_queue);

    Gui* gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(gui, view_port, GuiLayerFullscreen);
    NotificationApp* notifications = furi_record_open(RECORD_NOTIFICATION);

    InputEvent event;
    uint8_t sweep_idx = 0;

    while(state.running) {
        if(furi_message_queue_get(event_queue, &event, 40) == FuriStatusOk) {
            if(event.type == InputTypeShort) {
                if(event.key == InputKeyOk) {
                    if(!state.is_jamming) {
                        sweep_idx = 0;
                        state.current_freq = get_target_freq(&state, sweep_idx);
                        start_tx(state.current_freq);
                        state.is_jamming = true;
                        notification_message(notifications, &sequence_set_red_255);
                    } else {
                        furi_hal_infrared_async_tx_stop();
                        state.is_jamming = false;
                        notification_message(notifications, &sequence_reset_red);
                    }
                } else if(event.key == InputKeyLeft) {
                    state.mode = (state.mode == 0) ? (JamModeCount - 1) : (state.mode - 1);
                    if(state.is_jamming) {
                        state.current_freq = get_target_freq(&state, sweep_idx);
                        start_tx(state.current_freq);
                    }
                } else if(event.key == InputKeyRight) {
                    state.mode = (state.mode + 1) % JamModeCount;
                    if(state.is_jamming) {
                        state.current_freq = get_target_freq(&state, sweep_idx);
                        start_tx(state.current_freq);
                    }
                } else if(event.key == InputKeyBack) {
                    state.running = false;
                }
            }
        }

        if(state.is_jamming) {
            state.anim_frame++;
            if(state.mode == JamModeSweep) {
                sweep_idx = (sweep_idx + 1) % 4;
                state.current_freq = sweep_freqs[sweep_idx];
                start_tx(state.current_freq);
            }
        }

        view_port_update(view_port);
    }

    if(state.is_jamming) {
        furi_hal_infrared_async_tx_stop();
        notification_message(notifications, &sequence_reset_red);
    }

    gui_remove_view_port(gui, view_port);
    view_port_free(view_port);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    furi_message_queue_free(event_queue);

    return 0;
}