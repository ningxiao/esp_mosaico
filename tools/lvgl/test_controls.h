// Reference geometry is independent of the generated constants. Catch changes
// to the theme as well as changes to the LVGL positioning code.
static void check_rect(lv_obj_t *obj, int left, int top, int w, int h)
{
    lv_area_t box;
    lv_obj_get_coords(obj, &box);
    CHECK(lv_obj_is_visible(obj) && box.x1 == left && box.y1 == top);
    CHECK(lv_area_get_width(&box) == w && lv_area_get_height(&box) == h);
}

static void check_controls(bool river)
{
    check_top(true);
    check_rect(ui.holiday, 24, 15, 208, 52);
    check_rect(ui.top, 296, 15, 160, 52);
    check_rect(ui.dock, 71, 376, 338, 80);
    CHECK(lv_obj_is_visible(ui.wish_button) == !river);
    if (!river) check_rect(ui.wish_button, 133, 313, 214, 54);
    const int centers[] = {110, 173, 240, 307, 370};
    lv_obj_t *keys[] = {lv_obj_get_child(ui.dock, 0), lv_obj_get_child(ui.dock, 1),
                       ui.mic, river ? ui.lantern : ui.lights, river ? ui.home : ui.outside};
    const lv_image_dsc_t *icons[] = {&ms_ui_icon_music, &ms_ui_icon_grid, &ms_ui_icon_mic,
                                     &ms_ui_icon_bulb, river ? &ms_ui_icon_back : &ms_ui_icon_snow};
    for (int i = 0; i < 5; ++i) {
        int side = i == 2 ? 64 : 56;
        check_rect(keys[i], centers[i] - side/2, 416 - side/2, side, side);
        CHECK(lv_obj_has_flag(keys[i], LV_OBJ_FLAG_CLICKABLE));
        lv_obj_t *img = lv_obj_get_child(keys[i], 0);
        CHECK(!lv_obj_has_flag(img, LV_OBJ_FLAG_CLICKABLE) && lv_image_get_src(img) == icons[i]);
    }
    CHECK(!lv_obj_is_visible(river ? ui.lights : ui.lantern));
    CHECK(!lv_obj_is_visible(river ? ui.outside : ui.home));
}

static void test_controls(void)
{
    host_online = true;
    host_epoch = 1798128000 - lv_tick_get()/1000 - 5*86400 - 4*3600 - 55*60 - 24;
    apply("home", 0);
    apply("pattern", 0);
    apply("lights", 1);
    apply("fire", 1);
    update_time();
    advance(80);
    CHECK(!strcmp(lv_label_get_text(ui.time), "19:04"));
    CHECK(!strcmp(lv_label_get_text(ui.remaining), "04:55:24"));
    capture("ui-cabin");
    check_controls(false);
    tap(264, 41); // The entire space between the pills belongs to the stage.
    check_top(false);
    CHECK(!lv_obj_is_visible(ui.mic) && !lv_obj_is_visible(ui.wish_button));
    tap(240, 416);
    CHECK(ui.panel_type == CLOSED);
    check_controls(false);
    tap(430, 41);
    CHECK(ui.panel_type == SETTINGS);
    tap(145, 332);
    CHECK(ui.panel_type == CLOSED && ui.room.scene == JIANGNAN);
    capture("ui-jiangnan");
    check_controls(true);
    tap(307, 416);
    CHECK(!ui.room.lights && ui.panel_type == CLOSED);
    tap(307, 416);
    CHECK(ui.room.lights && ui.panel_type == CLOSED);
    tap(370, 416);
    CHECK(ui.room.scene == CABIN);
    check_controls(false);
    puts("LVGL controls passed: matched scenes, geometry, icons, idle hit targets and lights");
}
