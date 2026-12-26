#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_infrared.h>
#include <gui/gui.h>
#include <gui/view_port.h>

/* ---------- глушилка ---------- */

static void ir_jam_all(volatile bool* running) {
    furi_assert(running);

    FuriHalInfrared* ir = furi_hal_infrared_acquire();
    furi_hal_infrared_set_tx(ir);

    while(*running) {
        switch(furi_rand32_max(4)) {

        case 0: /* залив: сажаем АРУ приёмника, потом короткий просвет */
            furi_hal_infrared_async_tx_start(ir, furi_rand32_minmax(34000, 42000), 0.33f);
            furi_delay_us(furi_rand32_minmax(15000, 60000));
            furi_hal_infrared_async_tx_stop(ir);
            furi_delay_us(furi_rand32_minmax(150, 900));
            break;

        case 1: /* быстрая пила: ломаем кадровую синхронизацию */
            for(uint32_t i = furi_rand32_minmax(8, 24); i > 0 && *running; i--) {
                furi_hal_infrared_async_tx_start(
                    ir, furi_rand32_minmax(30000, 58000), (float)furi_rand32_minmax(20, 50) / 100.0f);
                furi_delay_us(furi_rand32_minmax(90, 700));
                furi_hal_infrared_async_tx_stop(ir);
                furi_delay_us(furi_rand32_minmax(40, 350));
            }
            break;

        case 2: /* свип 30 -> 60 кГц: накрываем 36/38/40/56 кГц приёмники */
            for(uint32_t f = 30000; f <= 60000 && *running; f += 2500) {
                furi_hal_infrared_async_tx_start(ir, f, 0.5f);
                furi_delay_us(1800);
                furi_hal_infrared_async_tx_stop(ir);
                furi_delay_us(120);
            }
            break;

        default: /* хаос: случайные длительности, ничего не декодируется */
            for(uint32_t n = furi_rand32_minmax(3, 12); n > 0 && *running; n--) {
                furi_hal_infrared_async_tx_start(
                    ir, furi_rand32_minmax(33000, 45000), 0.5f);
                furi_delay_us(furi_rand32_minmax(50, 1200));
                furi_hal_infrared_async_tx_stop(ir);
                furi_delay_us(furi_rand32_minmax(50, 1200));
            }
            break;
        }
    }

    furi_hal_infrared_async_tx_stop(ir);
    furi_hal_infrared_release(ir);
}

/* ---------- приложение ---------- */

typedef enum {
    AppEventToggle,
    AppEventExit,
} AppEvent;

typedef struct {
    Gui* gui;
    ViewPort* view_port;
    FuriMessageQueue* queue;
    FuriThread* thread;
    volatile bool running;
    bool active;
} IrJammerApp;

static void app_draw_callback(Canvas* canvas, void* ctx) {
    IrJammerApp* app = ctx;
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 18, AlignCenter, AlignBottom, "IR JAMMER");
    canvas_set_font(canvas, FontSecondary);
    if(app->running) {
        canvas_draw_str_aligned(canvas, 64, 36, AlignCenter, AlignBottom, "JAMMING...");
        canvas_draw_str_aligned(canvas, 64, 50, AlignCenter, AlignBottom, "OK-stop  Back-exit");
    } else {
        canvas_draw_str_aligned(canvas, 64, 36, AlignCenter, AlignBottom, "IDLE");
        canvas_draw_str_aligned(canvas, 64, 50, AlignCenter, AlignBottom, "OK-start  Back-exit");
    }
}

static void app_input_callback(InputEvent* event, void* ctx) {
    IrJammerApp* app = ctx;
    if(event->type != InputTypeShort) return;

    AppEvent ev;
    if(event->key == InputKeyOk) {
        ev = AppEventToggle;
    } else if(event->key == InputKeyBack) {
        ev = AppEventExit;
    } else {
        return;
    }
    furi_message_queue_put(app->queue, &ev, 0);
}

static int32_t jam_thread(void* ctx) {
    IrJammerApp* app = ctx;
    ir_jam_all(&app->running);
    return 0;
}

static void jammer_start(IrJammerApp* app) {
    app->running = true;
    app->thread = furi_thread_alloc_ex("IrJam", 2048 * 2, jam_thread, app);
    furi_thread_start(app->thread);
    app->active = true;
    view_port_update(app->view_port);
}

static void jammer_stop(IrJammerApp* app) {
    if(!app->active) return;
    app->running = false;
    furi_thread_join(app->thread);
    furi_thread_free(app->thread);
    app->thread = NULL;
    app->active = false;
    view_port_update(app->view_port);
}

int32_t ir_jammer_app(void* p) {
    UNUSED(p);

    IrJammerApp* app = malloc(sizeof(IrJammerApp));
    memset(app, 0, sizeof(IrJammerApp));

    app->queue = furi_message_queue_alloc(8, sizeof(AppEvent));
    app->view_port = view_port_alloc();
    view_port_draw_callback_set(app->view_port, app_draw_callback, app);
    view_port_input_callback_set(app->view_port, app_input_callback, app);

    app->gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(app->gui, app->view_port, GuiLayerFullscreen);

    bool exit = false;
    while(!exit) {
        AppEvent ev;
        if(furi_message_queue_get(app->queue, &ev, FuriWaitForever) != FuriStatusOk) continue;
        if(ev == AppEventToggle) {
            if(app->active) {
                jammer_stop(app);
            } else {
                jammer_start(app);
            }
        } else {
            exit = true;
        }
    }

    jammer_stop(app);

    gui_remove_view_port(app->gui, app->view_port);
    furi_record_close(RECORD_GUI);
    view_port_free(app->view_port);
    furi_message_queue_free(app->queue);
    free(app);
    return 0;
}
