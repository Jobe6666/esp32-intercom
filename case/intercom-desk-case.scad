// Desktop case for the ESP32 intercom: a wedge with the front leaning back,
// so the screen faces you on a desk or shelf.
//
// Two printed parts:
//   shell - front, sides and top. Print UPSIDE DOWN (flat top on the bed),
//           no supports needed: the front leans 30 degrees, which prints fine.
//   base  - bottom plate that holds the ESP32. Print flat, feet side down.
// The base fixes to the shell with 4 x M3 x 10 countersunk screws.
// Stick four 10 mm rubber feet into the recesses under the base.
//
// Front layout: speaker grille across the top, screen bottom left, button and
// mic bottom right. The USB-C cable comes out of the right side.
//
// Every component size is an estimate. Measure your parts and change the
// numbers before printing. Set `part` to "shell", "base" or "preview".

part = "preview";

/* [Case] */
W        = 120;   // width
D        = 75;    // depth, front to back
lip_h    = 10;    // height of the upright strip below the sloped front
tilt     = 30;    // how far the front leans back from upright, degrees
P        = 85;    // length of the sloped front, bottom edge to top edge
wall     = 2.4;
base_t   = 3;     // base plate thickness

/* [Speaker: "3070" cavity speaker] */
spk_w    = 70;    // measure: length including mounting ears
spk_h    = 30;    // measure
spk_u    = W / 2; // centre, across the front
spk_v    = 66;    // centre, up the slope from the bottom edge
grille_w = 58;
grille_h = 22;

/* [Screen: 1.3" SH1106 module] */
scr_pcb_w   = 35.6;  // measure: circuit board width
scr_pcb_h   = 33.6;  // measure: circuit board height
scr_view_w  = 31;    // window, a little bigger than the lit area
scr_view_h  = 17;
scr_view_dv = 0;     // move the window up (+) or down (-) on the board
scr_u       = 38;
scr_v       = 28;

/* [Button] */
btn_d = 12;   // measure: diameter of the hole the button needs
btn_u = 84;
btn_v = 28;

/* [Microphone: INMP441 module] */
mic_d = 14;   // measure: module diameter
mic_u = 105;
mic_v = 28;

/* [ESP32: 38-pin USB-C dev board] */
esp_w   = 28.4;  // measure
esp_l   = 51.6;  // measure
usb_w   = 14;    // slot for the USB-C plug
usb_top = 13;    // slot height up from the bottom edge of the shell

$fn = 48;
fit = 0.4;       // clearance around parts

top_z  = lip_h + P * cos(tilt);   // overall shell height
apex_y = P * sin(tilt);           // where the sloped front meets the top

// ESP32 lies along the back wall, upside down, USB end against the right wall.
esp_x0 = W - wall - 1 - esp_l;
esp_y0 = D - wall - 1 - esp_w - 2;

boss_d  = 7;
boss_h  = 14;
boss_in = 6.5;
// The fourth screw sits left of the ESP32 rather than in the corner.
boss_pos = [[boss_in, boss_in], [W - boss_in, boss_in],
            [boss_in, D - boss_in], [esp_x0 - 6, D - boss_in]];

// ------------------------------------------------------------ helpers

// Side view of the shell: y = depth, z = height.
module profile() {
  polygon([[0, 0], [0, lip_h], [apex_y, top_z], [D, top_z], [D, 0]]);
}

// Extrude a side-view shape across the width.
module across(len) {
  rotate([90, 0, 90]) linear_extrude(len) children();
}

// Place children on the sloped front. In the children's coordinates
// x = across the front (left to right, as seen from the front),
// y = up the slope from its bottom edge, z = into the case (0 = outer face).
module on_front() {
  multmatrix([[1, 0,          0,           0],
              [0, sin(tilt),  cos(tilt),   0],
              [0, cos(tilt), -sin(tilt),   lip_h],
              [0, 0,          0,           1]]) children();
}

module rect_centered(cx, cy, w, h) {
  translate([cx - w / 2, cy - h / 2]) square([w, h]);
}

// Rectangular frame a part drops into, standing in from the front.
module frame(cx, cy, w, h, height, t = 1.5) {
  linear_extrude(height) difference() {
    rect_centered(cx, cy, w + 2 * fit + 2 * t, h + 2 * fit + 2 * t);
    rect_centered(cx, cy, w + 2 * fit, h + 2 * fit);
  }
}

// ------------------------------------------------------------- shell
// Modelled the right way up; the "shell" output turns it over for printing.

module front_holders() {
  translate([0, 0, wall]) {
    frame(spk_u, spk_v, spk_w, spk_h, 5);
    frame(scr_u, scr_v, scr_pcb_w, scr_pcb_h, 4);
    translate([mic_u, mic_v]) linear_extrude(3) difference() {
      circle(d = mic_d + 2 * fit + 3);
      circle(d = mic_d + 2 * fit);
    }
  }
}

module front_holes() {
  // Speaker grille: slots running up the slope
  slot_n = floor(grille_w / 4);
  for (i = [0 : slot_n - 1])
    translate([spk_u - grille_w / 2 + i * 4 + 1, spk_v - grille_h / 2, -1])
      hull() {
        translate([0, 1]) cylinder(d = 2, h = wall + 2);
        translate([0, grille_h - 1]) cylinder(d = 2, h = wall + 2);
      }

  // Screen window, chamfered on the outside
  hull() {
    translate([0, 0, -0.01]) linear_extrude(0.01)
      rect_centered(scr_u, scr_v + scr_view_dv, scr_view_w + 2 * wall, scr_view_h + 2 * wall);
    translate([0, 0, wall]) linear_extrude(0.01)
      rect_centered(scr_u, scr_v + scr_view_dv, scr_view_w, scr_view_h);
  }
  translate([0, 0, wall - 0.01]) linear_extrude(1)
    rect_centered(scr_u, scr_v + scr_view_dv, scr_view_w, scr_view_h);

  // Button hole
  translate([btn_u, btn_v, -1]) cylinder(d = btn_d + fit, h = wall + 2);

  // Microphone: three small holes
  for (a = [90, 210, 330])
    translate([mic_u + 1.6 * cos(a), mic_v + 1.6 * sin(a), -1])
      cylinder(d = 1.2, h = wall + 2, $fn = 16);
}

module shell_upright() {
  difference() {
    union() {
      // Hollow wedge, open at the bottom
      difference() {
        across(W) profile();
        translate([wall, 0, 0]) across(W - 2 * wall) hull() {
          offset(delta = -wall) profile();
          translate([0, -wall - 1]) offset(delta = -wall) profile();
        }
      }
      // Screw bosses and component holders, trimmed to the outside shape
      intersection() {
        across(W) profile();
        union() {
          for (p = boss_pos) translate([p[0], p[1], 0]) cylinder(d = boss_d, h = boss_h);
          on_front() front_holders();
        }
      }
    }

    // Screw holes for the base (M3 self-tapping into plastic)
    for (p = boss_pos) translate([p[0], p[1], -1]) cylinder(d = 2.6, h = boss_h - 1);

    on_front() front_holes();

    // USB-C cable slot in the right wall, open at the bottom edge
    translate([W - wall - 1, esp_y0 + esp_w / 2 - usb_w / 2, -1])
      cube([wall + 2, usb_w, usb_top + 1]);
  }
}

// Turned over so the flat top sits on the print bed.
module shell() {
  translate([W, 0, top_z]) rotate([0, 180, 0]) shell_upright();
}

// -------------------------------------------------------------- base

module base() {
  difference() {
    union() {
      cube([W, D, base_t]);
      translate([0, 0, base_t]) {
        // Pad the ESP32's metal shield is stuck to (foam tape), so the USB
        // plug lines up with the slot. The shield is at the end away from USB.
        translate([esp_x0 + 3, esp_y0 + esp_w / 2 - 8, 0]) cube([18, 16, 4]);
        // Walls on three sides that position the board, open at the USB end
        linear_extrude(10) difference() {
          translate([esp_x0 - fit - 1.5, esp_y0 - fit - 1.5])
            square([esp_l - 6 + fit + 1.5, esp_w + 2 * fit + 3]);
          translate([esp_x0 - fit, esp_y0 - fit])
            square([esp_l + fit, esp_w + 2 * fit]);
        }
      }
    }
    // Countersunk holes for the 4 screws into the shell
    for (p = boss_pos) translate([p[0], p[1], 0]) {
      translate([0, 0, -1]) cylinder(d = 3.4, h = base_t + 2);
      translate([0, 0, -0.01]) cylinder(d1 = 6.6, d2 = 3.4, h = 1.6);
    }
    // Recesses for stick-on rubber feet
    for (x = [16, W - 16], y = [14, D - 14])
      translate([x, y, -0.01]) cylinder(d = 10.5, h = 1);
  }
}

// ------------------------------------------------------------ output

if (part == "shell") shell();
else if (part == "base") base();
else {
  // Exploded view: shell lifted above the base, the right way up.
  translate([0, 0, base_t + 30]) color("SteelBlue") shell_upright();
  color("LightGray") base();
}
