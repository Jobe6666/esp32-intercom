// Wall-mounted case for the ESP32 intercom.
//
// Two printed parts:
//   shell - front and sides. Print face down, no supports.
//   back  - back plate that screws to the wall (two keyholes) and holds the
//           ESP32. Print flat, wall side down.
// The back plate fixes to the shell with 4 x M3 x 10 countersunk screws.
//
// Front layout, top to bottom: speaker grille, screen, button and mic.
// The USB-C cable comes out of a slot in the bottom edge.
//
// Every size below is an estimate. Measure your parts and change the numbers
// before printing. Set `part` to "shell", "back" or "preview".

part = "preview";

/* [Case] */
case_w      = 86;    // outside width
case_h      = 140;   // outside height
case_d      = 44;    // shell depth, front face to back edge
wall        = 2.4;
corner_r    = 6;
plate_t     = 3;     // back plate thickness

/* [Speaker: "3070" cavity speaker] */
spk_w       = 70;    // measure: length including mounting ears
spk_h       = 30;    // measure
spk_y       = 112;   // centre height on the front
grille_w    = 58;
grille_h    = 22;

/* [Screen: 1.3" SH1106 module] */
scr_pcb_w   = 35.6;  // measure: circuit board width
scr_pcb_h   = 33.6;  // measure: circuit board height
scr_view_w  = 31;    // window size, a little bigger than the lit area
scr_view_h  = 17;
scr_view_dy = 0;     // move the window up (+) or down (-) relative to the board centre
scr_y       = 74;

/* [Button] */
btn_d       = 12;    // measure: diameter of the hole the button needs
btn_x       = 52;
btn_y       = 30;

/* [Microphone: INMP441 module] */
mic_d       = 14;    // measure: module diameter
mic_x       = 72;
mic_y       = 30;

/* [ESP32: 38-pin USB-C dev board] */
esp_w       = 28.4;  // measure
esp_l       = 51.6;  // measure
esp_x       = 25.3;  // centre, from the left outside edge
usb_w       = 14;    // slot for the USB-C plug
usb_top     = 13;    // slot height up from the back edge of the shell

/* [Wall screws] */
key_head_d  = 8.5;   // keyhole: screw head passes through here
key_slot_w  = 4.2;   // keyhole: screw shank slides up this slot
key_slot_l  = 9;
key_y       = 110;
key_dx      = 23;    // keyholes this far either side of centre

$fn = 48;
fit = 0.4;           // clearance around parts

boss_d   = 7;
boss_in  = 6.5;      // boss centre distance from the outside edges
boss_pos = [[boss_in, boss_in], [case_w - boss_in, boss_in],
            [boss_in, case_h - boss_in], [case_w - boss_in, case_h - boss_in]];

module rounded_rect(w, h, r) {
  hull() for (x = [r, w - r], y = [r, h - r]) translate([x, y]) circle(r);
}

module rect_centered(cx, cy, w, h) {
  translate([cx - w / 2, cy - h / 2]) square([w, h]);
}

// Rectangular frame that a part drops into, standing up from the front wall.
module frame(cx, cy, w, h, height, t = 1.5) {
  linear_extrude(height) difference() {
    rect_centered(cx, cy, w + 2 * fit + 2 * t, h + 2 * fit + 2 * t);
    rect_centered(cx, cy, w + 2 * fit, h + 2 * fit);
  }
}

// ---------------------------------------------------------------- shell
// Built front face down: z = 0 is the front face, z = case_d the back edge.
// Positions above are as seen looking at the front. Printed face down, the
// front is seen from underneath, so the shell is mirrored left to right here;
// turned over onto the back plate, everything lines up again.

module shell() {
  translate([case_w, 0, 0]) mirror([1, 0, 0]) shell_front_view();
}

module shell_front_view() {
  cx = case_w / 2;
  difference() {
    union() {
      // Walls and front
      difference() {
        linear_extrude(case_d) rounded_rect(case_w, case_h, corner_r);
        translate([0, 0, wall])
          linear_extrude(case_d) offset(-wall) rounded_rect(case_w, case_h, corner_r);
      }
      // Screw bosses
      for (p = boss_pos) translate([p[0], p[1], 0]) cylinder(d = boss_d, h = case_d);
      // Holders behind the front
      translate([0, 0, wall]) {
        frame(cx, spk_y, spk_w, spk_h, 5);
        frame(cx, scr_y, scr_pcb_w, scr_pcb_h, 4);
        translate([mic_x, mic_y]) linear_extrude(3) difference() {
          circle(d = mic_d + 2 * fit + 3);
          circle(d = mic_d + 2 * fit);
        }
      }
    }

    // Screw holes for the back plate (M3 self-tapping into plastic)
    for (p = boss_pos) translate([p[0], p[1], case_d - 14]) cylinder(d = 2.6, h = 15);

    // Speaker grille: vertical slots
    slot_n = floor(grille_w / 4);
    for (i = [0 : slot_n - 1])
      translate([cx - grille_w / 2 + i * 4 + 1, spk_y - grille_h / 2, -1])
        hull() {
          translate([0, 1]) cylinder(d = 2, h = wall + 2);
          translate([0, grille_h - 1]) cylinder(d = 2, h = wall + 2);
        }

    // Screen window, chamfered on the outside
    hull() {
      translate([0, 0, -0.01]) linear_extrude(0.01)
        rect_centered(cx, scr_y + scr_view_dy, scr_view_w + 2 * wall, scr_view_h + 2 * wall);
      translate([0, 0, wall]) linear_extrude(0.01)
        rect_centered(cx, scr_y + scr_view_dy, scr_view_w, scr_view_h);
    }
    translate([0, 0, wall - 0.01]) linear_extrude(1)
      rect_centered(cx, scr_y + scr_view_dy, scr_view_w, scr_view_h);

    // Button hole
    translate([btn_x, btn_y, -1]) cylinder(d = btn_d + fit, h = wall + 2);

    // Microphone: three small holes
    for (a = [90, 210, 330])
      translate([mic_x + 1.6 * cos(a), mic_y + 1.6 * sin(a), -1]) cylinder(d = 1.2, h = wall + 2, $fn = 16);

    // USB-C cable slot in the bottom wall, open at the back edge
    translate([esp_x - usb_w / 2, -1, case_d - usb_top]) cube([usb_w, wall + 2, usb_top + 1]);
  }
}

// ----------------------------------------------------------------- back
// Built wall side down: z = 0 touches the wall.

module keyhole() {
  translate([0, 0, -1]) linear_extrude(plate_t + 2) {
    circle(d = key_head_d);
    translate([-key_slot_w / 2, 0]) square([key_slot_w, key_slot_l]);
    translate([0, key_slot_l]) circle(d = key_slot_w);
  }
}

module back() {
  cx = case_w / 2;
  esp_bottom = wall + 1;           // board's USB end sits just inside the bottom wall
  esp_top = esp_bottom + esp_l;
  difference() {
    union() {
      linear_extrude(plate_t) rounded_rect(case_w, case_h, corner_r);

      translate([0, 0, plate_t]) {
        // Pad the ESP32's metal shield is stuck to (foam tape), so the USB
        // plug clears the plate.
        translate([esp_x - 8, esp_top - 3 - 18, 0]) cube([16, 18, 4]);
        // Walls on three sides that position the board over the USB slot
        linear_extrude(10) difference() {
          translate([esp_x - esp_w / 2 - fit - 1.5, esp_bottom + 6])
            square([esp_w + 2 * fit + 3, esp_l - 6 + fit + 1.5]);
          translate([esp_x - esp_w / 2 - fit, esp_bottom])
            square([esp_w + 2 * fit, esp_l + fit]);
        }
      }
    }
    // Countersunk holes for the 4 screws into the shell
    for (p = boss_pos) translate([p[0], p[1], 0]) {
      translate([0, 0, -1]) cylinder(d = 3.4, h = plate_t + 2);
      translate([0, 0, -0.01]) cylinder(d1 = 6.6, d2 = 3.4, h = 1.6);
    }
    // Wall keyholes
    for (dx = [-key_dx, key_dx]) translate([cx + dx, key_y]) keyhole();
  }
}

// ------------------------------------------------------------- output

if (part == "shell") shell();
else if (part == "back") back();
else {
  // Exploded view, seen from the front: the printed shell turned over as it
  // is when fitted.
  translate([case_w, 0, case_d + plate_t + 30]) rotate([0, 180, 0]) color("SteelBlue") shell();
  color("LightGray") back();
}
