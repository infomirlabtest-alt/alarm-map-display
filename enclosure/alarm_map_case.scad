// =====================================================================
//  Карта тривог — корпус для Sunton ESP32-8048S043C (4.3", 800x480)
//  OpenSCAD 2021.01+.  Экспорт STL: выберите part и нажмите F6 → F7.
//
//  Детали:
//    front  — лицевая рамка (печать лицом вниз, без поддержек)
//    back   — задняя крышка (печать задней стенкой вниз)
//    stand  — подставка-«люлька» с наклоном tilt (печать как есть)
//
//  ВАЖНО: размеры платы у разных партий отличаются на 0.5–1 мм.
//  Перед печатью измерьте свой модуль штангенциркулем и поправьте
//  блок «Модуль дисплея». Для проверки распечатайте сначала
//  part = "fit_test" — тонкую рамку на 10 минут печати.
// =====================================================================

/* [Что рендерить] */
part = "assembly"; // [assembly, front, back, stand, fit_test, print_all]

/* [Модуль дисплея — ИЗМЕРЬТЕ] */
mod_w   = 105.6;  // ширина модуля (стекло/плата — что больше)
mod_h   = 67.3;   // высота модуля
glass_t = 4.4;    // толщина ЖК-модуля от лицевой поверхности до платы
pcb_t   = 1.6;    // толщина платы
view_w  = 96.0;   // видимая область (active area 95.04 + запас)
view_h  = 54.8;   // (active area 53.86 + запас)
view_dx = 0;      // смещение окна от центра модуля по X
view_dy = 0;      // ... по Y (+ вверх)

/* [USB-C разъём] */
// Сторона: "x-" = СПРАВА, если смотреть на экран спереди (экран смотрит в -Z), "x+" слева,
// "y-" низ, "y+" верх. В режиме assembly окно USB показано полупрозрачным — проверьте сторону.
usb_side = "x-";  // [x-, x+, y-, y+]
usb_pos  = 0;     // смещение центра разъёма вдоль стороны от центра модуля, мм
usb_w    = 13.0;  // окно под штекер (корпус штекера ~12x6.5)
usb_h    = 7.5;
usb_z    = 1.8;   // центр разъёма — на сколько мм ЗА задней поверхностью платы

/* [Корпус] */
wall        = 2.4;
face_t      = 2.0;   // толщина лицевой рамки
fit_gap     = 0.35;  // зазор вокруг модуля
side_margin = 10.5;  // ширина поля слева/справа от модуля (там винты)
tb_margin   = 5.0;   // поле сверху/снизу
corner_r    = 5.0;
back_depth  = 18;    // глубина задней крышки (28 — если внутри ИБП с 18650)
pad_t       = 1.5;   // толщина поролона между платой и упорами

/* [Крепёж] */
insert_d     = 4.0;  // отверстие под вставку M3 (OD 4.0–4.2)
insert_h     = 5.5;
boss_d       = 8.0;
screw_d      = 3.4;
screw_head_d = 6.2;
screw_head_h = 3.2;
boss_dy      = 20;   // смещение винтов от центра по Y

/* [Опции] */
buzzer_grille = true;
keyholes      = true;    // крепление на стену
engrave_text  = "КАРТА ТРИВОГ";
pillars       = true;    // упоры, прижимающие плату (проверьте, что не попадают на компоненты!)
pillar_inset  = 7;

/* [Подставка] */
tilt      = 18;  // наклон назад, градусов
stand_w   = 70;
stand_t   = 4;

$fn = 48;
eps = 0.01;

// ---------------------------------------------------------------- расчёт
cav_w   = mod_w + 2 * fit_gap;
cav_h   = mod_h + 2 * fit_gap;
outer_w = cav_w + 2 * side_margin;
outer_h = cav_h + 2 * tb_margin;
front_d = face_t + glass_t + pcb_t;      // задняя поверхность платы = плоскость разъёма
total_d = front_d + back_depth;
boss_x  = outer_w / 2 - wall - boss_d / 2 + 1.2;   // бобышка частично в стенке
bosses  = [for (sx = [-1, 1]) for (sy = [-1, 1]) [sx * boss_x, sy * boss_dy]];

echo(str("Габарит корпуса: ", outer_w, " x ", outer_h, " x ", total_d, " мм"));
assert(boss_x - boss_d / 2 >= cav_w / 2 + 0.5, "Винты задевают модуль: увеличьте side_margin");

// ---------------------------------------------------------------- утилиты
module rrect(w, h, r) { offset(r) square([w - 2 * r, h - 2 * r], center = true); }
module rbox(w, h, d, r) { linear_extrude(d) rrect(w, h, r); }
module inner_shape() { offset(r = corner_r - wall) square([outer_w - 2 * corner_r, outer_h - 2 * corner_r], center = true); }

// Окно USB в координатах сборки (лицевая плоскость z=0, корпус уходит в +z)
module usb_cut() {
  zc = front_d + usb_z;
  len = side_margin + wall + 4;
  if (usb_side == "x-") translate([-outer_w / 2 - 1 + len / 2, usb_pos, zc]) cube([len, usb_w, usb_h], center = true);
  if (usb_side == "x+") translate([ outer_w / 2 + 1 - len / 2, usb_pos, zc]) cube([len, usb_w, usb_h], center = true);
  if (usb_side == "y-") translate([usb_pos, -outer_h / 2 - 1 + (tb_margin + 4) / 2, zc]) cube([usb_w, tb_margin + 4, usb_h], center = true);
  if (usb_side == "y+") translate([usb_pos, outer_h / 2 + 1 - (tb_margin + 4) / 2, zc]) cube([usb_w, tb_margin + 4, usb_h], center = true);
}

// ---------------------------------------------------------------- лицевая рамка
module window_cut() {
  // фаска 45° наружу — не затеняет края экрана при взгляде сбоку
  translate([view_dx, view_dy, 0])
    hull() {
      translate([0, 0, face_t]) linear_extrude(eps) square([view_w, view_h], center = true);
      translate([0, 0, -eps]) linear_extrude(eps) square([view_w + 2 * face_t, view_h + 2 * face_t], center = true);
    }
}

module front() {
  difference() {
    union() {
      difference() {
        rbox(outer_w, outer_h, front_d, corner_r);
        translate([0, 0, face_t]) linear_extrude(front_d) inner_shape();
      }
      // бобышки под вставки
      for (p = bosses) translate([p[0], p[1], face_t - eps]) cylinder(d = boss_d, h = front_d - face_t);
      // направляющие рёбра — центрируют модуль
      for (sx = [-1, 1]) translate([sx * (cav_w / 2 + 0.6), 0, face_t - eps])
        linear_extrude(front_d - face_t - 0.5) square([1.2, cav_h * 0.35], center = true);
      for (sy = [-1, 1]) translate([0, sy * (cav_h / 2 + 0.6), face_t - eps])
        linear_extrude(front_d - face_t - 0.5) square([cav_w * 0.35, 1.2], center = true);
    }
    window_cut();
    for (p = bosses) translate([p[0], p[1], front_d - insert_h]) cylinder(d = insert_d, h = insert_h + 1);
    usb_cut();
  }
}

// ---------------------------------------------------------------- задняя крышка (локальные координаты: z=0 — плоскость разъёма)
module grille(d = 1.8, step = 3.4, r = 7) {
  for (i = [-3:3]) for (j = [-3:3]) {
    x = i * step + (j % 2) * step / 2;
    y = j * step * 0.866;
    if (x * x + y * y <= r * r) translate([x, y, 0]) cylinder(d = d, h = wall + 2, center = true, $fn = 12);
  }
}

module keyhole() {
  // большой диаметр снизу, паз вверх
  cylinder(d = 8.5, h = wall + 2, center = true);
  translate([0, 4.5, 0]) cube([4.2, 9, wall + 2], center = true);
  translate([0, 9, 0]) cylinder(d = 4.2, h = wall + 2, center = true);
}

module back() {
  difference() {
    union() {
      difference() {
        rbox(outer_w, outer_h, back_depth, corner_r);
        translate([0, 0, -eps]) linear_extrude(back_depth - wall + eps) inner_shape();
      }
      for (p = bosses) translate([p[0], p[1], 0]) cylinder(d = boss_d, h = back_depth);
      if (pillars)
        for (sx = [-1, 1]) for (sy = [-1, 1])
          translate([sx * (mod_w / 2 - pillar_inset), sy * (mod_h / 2 - pillar_inset), pad_t])
            cylinder(d = 6, h = back_depth - pad_t);
    }
    // винты M3 с потайной головкой со стороны задней стенки
    for (p = bosses) {
      translate([p[0], p[1], -1]) cylinder(d = screw_d, h = back_depth + 2);
      translate([p[0], p[1], back_depth - screw_head_h]) cylinder(d = screw_head_d, h = screw_head_h + 1);
    }
    // USB (в локальных координатах крышки)
    translate([0, 0, -front_d]) usb_cut();
    // вентиляция сверху и снизу
    for (sy = [-1, 1]) for (i = [-5:5])
      translate([i * 7, sy * (outer_h / 2 - wall / 2), back_depth * 0.55])
        cube([2.6, wall * 3, back_depth * 0.45], center = true);
    if (buzzer_grille) translate([outer_w / 2 - 22, -outer_h / 4, back_depth - wall / 2]) grille();
    if (keyholes)
      for (sx = [-1, 1]) translate([sx * outer_w / 4, outer_h / 2 - 22, back_depth - wall / 2]) keyhole();
    if (len(engrave_text) > 0)
      translate([0, -outer_h / 2 + 12, back_depth - 0.6])
        linear_extrude(1) text(engrave_text, size = 5, halign = "center", valign = "center",
                               font = "Liberation Sans:style=Bold");
  }
}

// ---------------------------------------------------------------- подставка
// Профиль в плоскости (Y — вглубь, Z — вверх); корпус лежит нижней гранью на ложе
// и опирается задней стенкой на спинку.
module stand_profile() {
  lip = 6;                                  // толщина переднего борта
  Bx = lip + total_d * cos(tilt) + 0.5;     // нижний задний угол корпуса
  Bz = stand_t;
  sup_h = outer_h * 0.55;
  difference() {
    union() {
      square([Bx + stand_t / cos(tilt) + sup_h * sin(tilt) + 2, stand_t]);       // основание
      square([Bx, Bz + total_d * sin(tilt) + 7]);                                 // ложе + борт
      hull() {                                                                    // спинка
        translate([Bx, 0]) square([stand_t * 2, Bz]);
        translate([Bx, Bz]) rotate(-tilt) square([stand_t, sup_h]);
      }
    }
    // корпус с зазором
    translate([Bx, Bz]) rotate(-tilt) translate([-total_d, 0]) offset(delta = 0.4) square([total_d, outer_h + 20]);
  }
}

module stand() {
  rotate([90, 0, 90]) linear_extrude(stand_w, center = true) stand_profile();
}

// ---------------------------------------------------------------- фиктивный модуль для сборки
module dummy_module() {
  color("#222") translate([0, 0, face_t]) linear_extrude(glass_t) square([mod_w, mod_h], center = true);
  color("#1565c0") translate([view_dx, view_dy, face_t - 0.05]) linear_extrude(0.1) square([95.04, 53.86], center = true);
  color("#0a5d2a") translate([0, 0, face_t + glass_t]) linear_extrude(pcb_t) square([mod_w, mod_h], center = true);
}

module fit_test() {
  // тонкий срез лицевой рамки: проверка окна, модуля и разъёма
  intersection() { front(); translate([0, 0, -1]) cube([500, 500, face_t + 2.5 + 1]); }
}

// ---------------------------------------------------------------- вывод
if (part == "front") front();
else if (part == "back") translate([0, 0, back_depth]) rotate([180, 0, 0]) back();
else if (part == "stand") stand();
else if (part == "fit_test") fit_test();
else if (part == "print_all") {
  front();
  translate([0, outer_h + 10, back_depth]) rotate([180, 0, 0]) back();
  translate([outer_w / 2 + 50, 0, 0]) stand();
} else {
  // сборка: экран смотрит в -Z (к зрителю), спереди
  color("#2b2f36") front();
  dummy_module();
  %usb_cut();
  color("#3a404a", 0.85) translate([0, 0, front_d + 0.2]) back();
}
