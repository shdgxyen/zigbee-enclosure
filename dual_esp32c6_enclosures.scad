// Parametric 3D-printable enclosures for two ESP32-C6 projects.
// Parts:
//   part = "all"          preview all four printable parts
//   part = "oled_base"    base for ESP32-C6 + 1.3 inch OLED
//   part = "oled_lid"     lid with OLED window
//   part = "button_base"  base for ESP32-C6 + four buttons
//   part = "button_lid"   lid with four rectangular button cutouts
//
// Heat-set inserts assumed: M3 x 5 mm long x 4 mm OD knurled insert.
// Tune insert_hole_d for your printer/material. 4.1-4.3 mm is typical.

$fn = 64;

part = "all";

// ----- Shared mechanical settings -----
wall = 2.2;
bottom = 2.2;
corner_r = 4.0;

lid_t = 2.6;
lid_lip_h = 2.0;
lid_lip_wall = 1.4;
fit_clearance = 0.25;

m3_clearance_d = 3.3;
m3_head_d = 6.4;
m3_head_depth = 1.6;

insert_od = 4.0;
insert_hole_d = insert_od + 0.25;
insert_depth = 5.3;
insert_boss_d = 9.0;
screw_inset = 7.5;

typec_cutout_w = 11.0;
typec_cutout_h = 5.6;
typec_center_z = 8.5;

// ESP32-C6 development board keepout/mount defaults.
// Adjust these to your actual board. USB-C side is assumed to face negative Y.
// Many ESP32-C6 dev boards are close to this footprint.
esp_board = [27.0, 55.0, 1.6];
esp_mount_pitch = [21.0, 48.0];
esp_standoff_d = 5.2;
esp_standoff_h = 4.0;
esp_screw_pilot_d = 2.1;
esp_board_center_y = -7.0;

// ----- OLED enclosure settings -----
oled_outer = [58.0, 78.0, 24.0];
oled_window = [34.0, 19.0];      // visible opening in lid
oled_window_r = 1.2;
oled_module_recess = [40.0, 28.0, 1.0]; // underside clearance pocket
oled_y_offset = 0.0;

// ----- Button enclosure settings -----
button_outer = [100.0, 78.0, 24.0];
button_cutout = [15.0, 9.0];     // rectangular button cap/module opening
button_pocket = [19.0, 13.0, 1.0]; // underside relief for each button module
button_pitch = 21.0;
button_y_offset = 2.0;

// ----- Basic geometry helpers -----
module rounded_rect_2d(size, r) {
    rr = min(r, min(size[0], size[1]) / 2 - 0.01);
    offset(r = rr)
        square([max(size[0] - 2 * rr, 0.01), max(size[1] - 2 * rr, 0.01)], center = true);
}

module rounded_prism(size, r) {
    linear_extrude(height = size[2])
        rounded_rect_2d([size[0], size[1]], r);
}

module rounded_tube(outer_xy, inner_xy, h, outer_r, inner_r) {
    difference() {
        rounded_prism([outer_xy[0], outer_xy[1], h], outer_r);
        translate([0, 0, -0.1])
            rounded_prism([inner_xy[0], inner_xy[1], h + 0.2], inner_r);
    }
}

module capsule_cutout_y(w, h, depth) {
    // Rounded horizontal slot through a vertical Y wall. Centered at origin.
    hull() {
        translate([-(w - h) / 2, 0, 0])
            rotate([90, 0, 0]) cylinder(d = h, h = depth, center = true);
        translate([(w - h) / 2, 0, 0])
            rotate([90, 0, 0]) cylinder(d = h, h = depth, center = true);
    }
}

module rectangular_top_cutout(size_xy, depth, r = 0.6) {
    translate([0, 0, -0.1])
        rounded_prism([size_xy[0], size_xy[1], depth + 0.2], r);
}

module screw_positions(outer, inset) {
    for (x = [-1, 1])
        for (y = [-1, 1])
            translate([x * (outer[0] / 2 - inset), y * (outer[1] / 2 - inset), 0])
                children();
}

module heat_insert_bosses(outer) {
    boss_h = outer[2] - bottom - 0.35;
    screw_positions(outer, screw_inset) {
        translate([0, 0, bottom])
            cylinder(d = insert_boss_d, h = boss_h);
    }
}

module heat_insert_holes(outer) {
    top_z = outer[2] - 0.35;
    screw_positions(outer, screw_inset) {
        translate([0, 0, top_z - insert_depth])
            cylinder(d = insert_hole_d, h = insert_depth + 0.7);
    }
}

module lid_screw_holes(outer) {
    screw_positions(outer, screw_inset) {
        translate([0, 0, -0.2])
            cylinder(d = m3_clearance_d, h = lid_lip_h + lid_t + 0.4);
        translate([0, 0, lid_lip_h + lid_t - m3_head_depth])
            cylinder(d = m3_head_d, h = m3_head_depth + 0.3);
    }
}

module typec_front_cutout(outer, x_offset = 0) {
    translate([x_offset, -outer[1] / 2 - 0.1, typec_center_z])
        capsule_cutout_y(typec_cutout_w, typec_cutout_h, wall + 2.8);
}

module open_base_shell(outer) {
    difference() {
        rounded_prism(outer, corner_r);
        translate([0, 0, bottom])
            rounded_prism(
                [outer[0] - 2 * wall, outer[1] - 2 * wall, outer[2] + 1],
                max(corner_r - wall, 0.4)
            );
    }
}

module esp32c6_mounts(outer, board_center_y = 0) {
    // Small M2-style pilot standoffs. Set esp_standoff_h = 0 to omit them.
    if (esp_standoff_h > 0) {
        for (x = [-1, 1])
            for (y = [-1, 1])
                translate([x * esp_mount_pitch[0] / 2, board_center_y + y * esp_mount_pitch[1] / 2, bottom])
                    difference() {
                        cylinder(d = esp_standoff_d, h = esp_standoff_h);
                        translate([0, 0, -0.1])
                            cylinder(d = esp_screw_pilot_d, h = esp_standoff_h + 0.2);
                    }
    }

    // Low rails showing the ESP32-C6 keepout footprint.
    rail_h = 1.2;
    translate([0, board_center_y, bottom + rail_h / 2])
        difference() {
            cube([esp_board[0] + 2.4, esp_board[1] + 2.4, rail_h], center = true);
            cube([esp_board[0], esp_board[1], rail_h + 0.2], center = true);
        }
}

module base_common(outer, board_center_y = 0, typec_x = 0) {
    difference() {
        union() {
            open_base_shell(outer);
            heat_insert_bosses(outer);
            esp32c6_mounts(outer, board_center_y);
        }
        heat_insert_holes(outer);
        typec_front_cutout(outer, typec_x);
    }
}

module lid_common(outer) {
    lip_outer = [outer[0] - 2 * wall - fit_clearance, outer[1] - 2 * wall - fit_clearance];
    lip_inner = [lip_outer[0] - 2 * lid_lip_wall, lip_outer[1] - 2 * lid_lip_wall];

    difference() {
        union() {
            rounded_tube(
                lip_outer,
                lip_inner,
                lid_lip_h,
                max(corner_r - wall - fit_clearance, 0.4),
                max(corner_r - wall - fit_clearance - lid_lip_wall, 0.25)
            );
            translate([0, 0, lid_lip_h])
                rounded_prism([outer[0], outer[1], lid_t], corner_r);
        }
        lid_screw_holes(outer);
    }
}

// ----- OLED box -----
module oled_base() {
    base_common(oled_outer, board_center_y = esp_board_center_y, typec_x = 0);
}

module oled_lid() {
    difference() {
        lid_common(oled_outer);

        // OLED visible window through the lid.
        translate([0, oled_y_offset, 0])
            rectangular_top_cutout([oled_window[0], oled_window[1]], lid_lip_h + lid_t + 0.3, oled_window_r);

        // Shallow underside pocket for the OLED PCB/bezel.
        translate([0, oled_y_offset, lid_lip_h - 0.05])
            rounded_prism(
                [oled_module_recess[0], oled_module_recess[1], oled_module_recess[2] + 0.1],
                1.0
            );
    }
}

// ----- Four-button box -----
module button_base() {
    base_common(button_outer, board_center_y = esp_board_center_y, typec_x = 0);
}

module button_positions() {
    for (i = [-1.5, -0.5, 0.5, 1.5])
        translate([i * button_pitch, button_y_offset, 0])
            children();
}

module button_lid() {
    difference() {
        lid_common(button_outer);

        button_positions() {
            // Main rectangular button opening.
            translate([0, 0, 0])
                rectangular_top_cutout([button_cutout[0], button_cutout[1]], lid_lip_h + lid_t + 0.3, 0.8);

            // Underside relief pocket around each rectangular module.
            translate([0, 0, lid_lip_h - 0.05])
                rounded_prism([button_pocket[0], button_pocket[1], button_pocket[2] + 0.1], 0.8);
        }
    }
}

// ----- Part selector / preview layout -----
module all_parts_preview() {
    translate([-75, -55, 0]) oled_base();
    translate([-75, 45, 0]) oled_lid();

    translate([75, -55, 0]) button_base();
    translate([75, 45, 0]) button_lid();
}

if (part == "all") {
    all_parts_preview();
} else if (part == "oled_base") {
    oled_base();
} else if (part == "oled_lid") {
    oled_lid();
} else if (part == "button_base") {
    button_base();
} else if (part == "button_lid") {
    button_lid();
}
