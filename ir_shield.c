#include <furi.h>
#include <gui/gui.h>
#include <gui/view_port.h>
#include <input/input.h>

typedef struct {
    FuriMessageQueue* queue;
    bool running;
} IrShieldApp;

static void ir_shield_draw(Canvas* canvas, void* context) {
    UNUSED(context);

    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 8, 12, "IR SHIELD");
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 8, 29, "MOMENTUM EDITION");
    canvas_draw_str(canvas, 8, 47, "Safe diagnostic shell");
    canvas_draw_str(canvas, 8, 59, "BACK: exit");
}

static void ir_shield_input(InputEvent* event, void* context) {
    IrShieldApp* app = context;
    furi_message_queue_put(app->queue, event, 0);
}

int32_t ir_shield_app(void* p) {
    UNUSED(p);

    IrShieldApp app = {
        .queue = furi_message_queue_alloc(8, sizeof(InputEvent)),
        .running = true,
    };

    ViewPort* view_port = view_port_alloc();
    view_port_draw_callback_set(view_port, ir_shield_draw, &app);
    view_port_input_callback_set(view_port, ir_shield_input, &app);

    Gui* gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(gui, view_port, GuiLayerFullscreen);

    while(app.running) {
        InputEvent event;
        if(furi_message_queue_get(app.queue, &event, FuriWaitForever) == FuriStatusOk) {
            if(event.key == InputKeyBack && event.type == InputTypeShort) {
                app.running = false;
            }
        }
    }

    gui_remove_view_port(gui, view_port);
    furi_record_close(RECORD_GUI);
    view_port_free(view_port);
    furi_message_queue_free(app.queue);

    return 0;
}
