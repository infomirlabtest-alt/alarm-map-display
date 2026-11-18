// =====================================================================
//  Карта тривог — корпус для Sunton ESP32-8048S043C (4.3", 800x480)
//  + динамик (ноутбучный 52.8x17.9x9.1) и усилитель MAX98357A.
//  OpenSCAD 2021.01+.  Экспорт STL: выберите part и нажмите F6 → F7.
//
//  Детали:
//    bezel — лицевая рамка с окном и стойками под плату (печать лицом вниз)
//    tub   — задняя часть с боковыми стенками, отсеком динамика и
//            местом под MAX98357A (печать задней стенкой вниз)
//    stand — подставка-«люлька» с вырезом под решётку динамика
//
//  Система координат сборки: экран смотрит в +Z, задняя стенка на z=0.
//  Вид спереди: X вправо, Y вверх, начало координат — центр платы.
//  USB-C — на левой грани (вид спереди), кнопки BOOT/RST — у правой.
//
//  Крепёж: 6 винтов M3x16 сзади и 6 резьбовых вставок M3 (OD 4.0, h 5.7).
//  Четыре винта проходят через отверстия платы, плата зажата между
//  стойками рамки и бобышками задней части.
// =====================================================================

/* [Что рендерить] */
part = "assembly"; // [assembly, bezel, text, tub, stand, fit_test, print_all, section]

/* [Плата — замеры] */
pcb_w   = 122.9;  // длина платы
pcb_h   = 73.7;   // ширина платы
pcb_t   = 1.6;
lcd_t   = 5.3;    // экран со стеклом: от передней поверхности платы до лица стекла
rear_h  = 4.4;    // самые высокие детали сзади (кнопки) над платой
glass_w = 105.4;
glass_h = 66.8;
glass_l = 8.6;    // от левого края платы до стекла
glass_b = 3.9;    // от нижнего края платы до стекла
blk_side = 4.2;   // чёрная рамка на стекле слева/справа/сверху
blk_bot  = 8.3;   // ... снизу
hole_d  = 3.5;    // монтажные отверстия платы
hole_in = 3.1;    // центр отверстия от краёв платы

/* [Разъёмы и кнопки] */
usb_from_top = 33.4;  // от верхнего края платы до центра USB-C
usb_z   = 1.7;        // центр USB-C за задней поверхностью платы
usb_w   = 13.0;       // окно под штекер
usb_h   = 8.0;
usb_niche_w = 18;     // наружная ниша вокруг USB
usb_niche_h = 12;
btn_in    = 5.8;      // от правого края платы до кнопок
boot_from_bot = 19.4; // от нижнего края до BOOT
btn_pitch = 9.9;      // RST выше BOOT

/* [Звук] */
spk_l = 52.8;   // с ушками
spk_w = 17.9;   // вглубь корпуса
spk_t = 9.1;    // по высоте (рупор вниз)
spk_x = 12;     // центр динамика по X
max_l = 18.8;   // MAX98357A по X
max_w = 17.7;   // ... вглубь
max_x = -46;

/* [Корпус] */
wall      = 2.4;
face_t    = 2.0;
gap       = 0.4;   // зазор плата — стенка (сверху)
side_gap  = 6.0;   // запас слева/справа (кабель P1 у левой стенки)
chin_h    = 12.3;  // «подбородок» под платой: динамик + MAX98357A
rear_gap  = 12.1;  // от задней поверхности платы до задней стенки (глубину держит динамик 17.9)
corner_r  = 5;
inner_r   = 1;
tongue_h  = 3;     // поясок рамки, входит в заднюю часть
tongue_t  = 1.2;
win_m     = 0.6;   // окно больше видимой области на столько с каждой стороны

/* [Крепёж] */
insert_d = 4.0;
insert_h = 5.7;
screw_d  = 3.4;
head_d   = 6.4;
head_h   = 3.2;
post_d   = 7.0;    // стойки рамки под вставки
boss_d   = 7.0;
chin_boss_d = 8.0;
chin_insert_boss = 6.5;  // высота бобышки рамки в подбородке

/* [Опции] */
front_text  = "КАРТА ТРЕВОГ";  // надпись на лицевой бровке ("" — нет)
text_d      = 0.6;   // глубина надписи: 3 слоя по 0.2, цветная вставка (part = "text")
back_text   = "";
vents       = true;
keyholes    = false;

/* [Подставка] */
tilt    = 18;
stand_t = 4;
chan_h  = 6;    // высота канала под решёткой

$fn = 48;
eps = 0.01;

// ---------------------------------------------------------------- расчёт
bx0 = -pcb_w / 2;  bx1 = pcb_w / 2;
by0 = -pcb_h / 2;  by1 = pcb_h / 2;
in_x0 = bx0 - side_gap;  in_x1 = bx1 + side_gap;
in_y0 = by0 - chin_h;    in_y1 = by1 + gap;
out_x0 = in_x0 - wall;   out_x1 = in_x1 + wall;
out_y0 = in_y0 - wall;   out_y1 = in_y1 + wall;
outer_w = out_x1 - out_x0;
outer_h = out_y1 - out_y0;
out_cy  = (out_y0 + out_y1) / 2;

z_pb = wall + rear_gap;        // задняя поверхность платы
z_pf = z_pb + pcb_t;           // передняя поверхность платы
stack = lcd_t + pcb_t;         // от лица стекла до задней поверхности платы = высота стоек рамки + плата
z_g  = z_pb + stack;           // лицевая поверхность стекла = внутренняя сторона рамки
total_d = z_g + face_t;
z_top_int = z_g - tongue_h - 0.4;  // верх внутренних перегородок задней части

holes = [for (sx = [-1, 1]) for (sy = [-1, 1]) [sx * (bx1 - hole_in), sy * (by1 - hole_in)]];
chin_cy = (in_y0 + by0) / 2;
chin_bx = in_x1 - chin_boss_d / 2 + 1.2;
chin_bosses = [[-chin_bx, chin_cy], [chin_bx, chin_cy]];

v_x0 = bx0 + glass_l + blk_side;
v_x1 = bx0 + glass_l + glass_w - blk_side;
v_y0 = by0 + glass_b + blk_bot;
v_y1 = by0 + glass_b + glass_h - blk_side;

usb_y  = by1 - usb_from_top;
usb_zc = z_pb - usb_z;
usb_wall_x = bx0 - gap - 1.6;      // наружная плоскость стенки в нише USB

btn_x = bx1 - btn_in;
btns  = [[btn_x, by0 + boot_from_bot, "BOOT"], [btn_x, by0 + boot_from_bot + btn_pitch, "RST"]];

spk_y0 = in_y0;
spk_z0 = wall;

echo(str("Габарит корпуса: ", outer_w, " x ", outer_h, " x ", total_d, " мм"));
echo(str("Окно: ", v_x1 - v_x0, " x ", v_y1 - v_y0));
assert(spk_x + spk_l / 2 + 3 < chin_bx - chin_boss_d / 2, "Динамик задевает бобышку");
assert(max_x - max_l / 2 - 2 > -chin_bx + chin_boss_d / 2, "MAX98357A задевает бобышку");
assert(spk_w + 0.4 < z_g - wall, "Динамик не помещается по глубине");
assert(spk_t + 0.6 + 1.6 + 0.8 <= chin_h, "Динамик не помещается по высоте");

// ---------------------------------------------------------------- утилиты
module outer2d() { translate([0, out_cy]) offset(r = corner_r) square([outer_w - 2 * corner_r, outer_h - 2 * corner_r], center = true); }
module inner2d() {
  translate([(in_x0 + in_x1) / 2, (in_y0 + in_y1) / 2])
    offset(r = inner_r) square([in_x1 - in_x0 - 2 * inner_r, in_y1 - in_y0 - 2 * inner_r], center = true);
}
// перемычка от точки до ближайшей боковой стенки
module web_to_side(p, d, h) {
  wx = p[0] > 0 ? in_x1 - 0.5 : in_x0 - 0.5;
  hull() {
    translate([p[0], p[1], 0]) cylinder(d = d, h = h);
    translate([wx, p[1] - d / 2, 0]) cube([1, d, h]);
  }
}

// ---------------------------------------------------------------- лицевая рамка
module window_cut() {
  w = v_x1 - v_x0 + 2 * win_m;  h = v_y1 - v_y0 + 2 * win_m;
  translate([(v_x0 + v_x1) / 2, (v_y0 + v_y1) / 2, 0])
    hull() {
      translate([0, 0, z_g - eps]) linear_extrude(eps) square([w, h], center = true);
      translate([0, 0, total_d]) linear_extrude(eps) square([w + 2 * face_t, h + 2 * face_t], center = true);
    }
}

// надпись: карман в рамке и цветная вставка — одна и та же геометрия, вровень с лицом
module front_label(h) {
  translate([0, (out_y0 + v_y0 - win_m) / 2 - 1, total_d - text_d])
    linear_extrude(h) text(front_text, size = 5.5, halign = "center", valign = "center",
                           font = "Liberation Sans:style=Bold", spacing = 1.1);
}

module bezel() {
  ch = 0.8;
  difference() {
    union() {
      hull() {
        translate([0, 0, z_g]) linear_extrude(face_t - ch) outer2d();
        translate([0, 0, z_g]) linear_extrude(face_t) offset(delta = -ch) outer2d();
      }
      // поясок по периметру (снизу убран — там динамик и усилитель)
      difference() {
        translate([0, 0, z_g - tongue_h]) linear_extrude(tongue_h + eps)
          difference() { offset(delta = -gap / 2) inner2d(); offset(delta = -gap / 2 - tongue_t) inner2d(); }
        translate([-chin_bx + chin_boss_d / 2, in_y0 - 1, 0]) cube([2 * chin_bx - chin_boss_d, 4, 100]);
        // у ниши USB стенка утолщена внутрь
        translate([in_x0 - 1, usb_y - usb_niche_w / 2 - 2, 0]) cube([6, usb_niche_w + 4, 100]);
      }
      // стойки под плату
      for (h = holes) translate([h[0], h[1], z_pf]) cylinder(d = post_d, h = z_g - z_pf + eps);
      // бобышки подбородка
      intersection() {
        for (p = chin_bosses) translate([p[0], p[1], z_g - chin_insert_boss]) cylinder(d = chin_boss_d, h = chin_insert_boss + eps);
        linear_extrude(100) offset(delta = -gap / 2) inner2d();
      }
    }
    window_cut();
    for (h = holes) {
      translate([h[0], h[1], z_pf - eps]) cylinder(d = insert_d, h = insert_h);
      translate([h[0], h[1], z_pf]) cylinder(d = 3.2, h = z_g - z_pf - 0.2 + face_t - 1.4);
    }
    for (p = chin_bosses) translate([p[0], p[1], z_g - chin_insert_boss - eps]) cylinder(d = insert_d, h = insert_h);
    if (len(front_text) > 0) front_label(text_d + 1);
  }
}

// ---------------------------------------------------------------- задняя часть
module keyhole() {
  cylinder(d = 8.5, h = wall + 2, center = true);
  translate([0, 4.5, 0]) cube([4.2, 9, wall + 2], center = true);
  translate([0, 9, 0]) cylinder(d = 4.2, h = wall + 2, center = true);
}

module tub() {
  difference() {
    union() {
      difference() {
        linear_extrude(z_g) outer2d();
        translate([0, 0, wall]) linear_extrude(z_g) inner2d();
      }
      // бобышки под плату
      for (h = holes) web_to_side(h, boss_d, z_pb);
      // бобышки подбородка
      for (p = chin_bosses) web_to_side(p, chin_boss_d, z_g - chin_insert_boss);
      // утолщение стенки у USB (до края платы), по всей высоте: поясок рамки здесь вырезан
      translate([in_x0 - eps, usb_y - usb_niche_w / 2 - 1.6, 0])
        cube([usb_wall_x + 1.6 + gap / 2 - in_x0 - gap / 2, usb_niche_w + 3.2, z_g - 0.2]);
      // отсек динамика: торцевые стенки + верхние упоры
      for (s = [-1, 1]) {
        ex = spk_x + s * (spk_l / 2 + 0.3);
        translate([s > 0 ? ex : ex - 1.6, spk_y0 - eps, spk_z0 - eps]) cube([1.6, spk_t + 0.6 + 1.6, z_top_int - spk_z0]);
        translate([s > 0 ? ex - 8 : ex, spk_y0 + spk_t + 0.6, spk_z0 - eps]) cube([8, 1.6, z_top_int - spk_z0]);
      }
      // направляющие для MAX98357A
      for (s = [-1, 1]) {
        ex = max_x + s * (max_l / 2 + 0.3);
        translate([s > 0 ? ex : ex - 1.2, in_y0 - eps, wall - eps]) cube([1.2, 5, 12]);
      }
    }
    // винты: сквозное отверстие + головка заподлицо
    for (p = concat(holes, chin_bosses)) {
      translate([p[0], p[1], -1]) cylinder(d = screw_d, h = z_g + 2);
      translate([p[0], p[1], -1]) cylinder(d = head_d, h = head_h + 1);
    }
    // USB-C: наружная ниша + окно под штекер
    translate([out_x0 - 1, usb_y - usb_niche_w / 2, usb_zc - usb_niche_h / 2])
      cube([usb_wall_x - out_x0 + 1, usb_niche_w, usb_niche_h]);
    translate([usb_wall_x - 1, usb_y - usb_w / 2, usb_zc - usb_h / 2]) cube([6, usb_w, usb_h]);
    // решётка динамика в нижней грани (щели вдоль печати)
    for (i = [-6:6]) translate([spk_x + i * 3, in_y0 - wall / 2, spk_z0 + spk_w / 2])
      hull() for (dz = [-5.5, 5.5]) translate([0, 0, dz]) rotate([90, 0, 0]) cylinder(d = 1.6, h = wall * 3, center = true, $fn = 12);
    // кнопки BOOT/RST: отверстия под скрепку + подписи
    for (b = btns) {
      translate([b[0], b[1], -1]) cylinder(d = 3.2, h = wall + 2);
      translate([b[0], b[1], -eps]) cylinder(d1 = 4.8, d2 = 3.2, h = 0.8);
      translate([b[0] - 4, b[1], -eps]) mirror([1, 0, 0]) linear_extrude(0.6)
        text(b[2], size = 3, halign = "left", valign = "center", font = "Liberation Sans:style=Bold");
    }
    if (vents) {
      // над модулем ESP32 (справа, по центру по высоте)
      for (i = [0:5]) translate([36 + i * 4, 13, wall / 2]) cube([2, 16, wall + 2], center = true);
      // верхняя грань
      for (i = [-6:6]) translate([i * 8, in_y1 + wall / 2, z_pb])
        hull() for (dz = [-3.5, 3.5]) translate([0, 0, dz]) rotate([90, 0, 0]) cylinder(d = 2, h = wall * 3, center = true, $fn = 12);
    }
    if (keyholes)
      for (sx = [-1, 1]) translate([sx * outer_w / 4, out_y1 - 22, wall / 2]) keyhole();
    if (len(back_text) > 0)
      translate([0, by0 + 8, -eps]) mirror([1, 0, 0]) linear_extrude(0.6)
        text(back_text, size = 5, halign = "center", valign = "center", font = "Liberation Sans:style=Bold");
  }
}

// ---------------------------------------------------------------- подставка
// Профиль: x — вглубь (перед подставки при x=0), y — вверх.
lip = 6;
Bx  = lip + total_d * cos(tilt) + 0.5;
Bz  = stand_t + chan_h;
stand_w = outer_w - 2 * corner_r;

module stand_profile() {
  sup_h = outer_h * 0.55;
  difference() {
    union() {
      square([Bx + stand_t / cos(tilt) + sup_h * sin(tilt) + 2, stand_t]);
      square([Bx, Bz + total_d * sin(tilt) + 7]);
      hull() {
        translate([Bx, 0]) square([stand_t * 2, Bz]);
        translate([Bx, Bz]) rotate(-tilt) square([stand_t, sup_h]);
      }
    }
    translate([Bx, Bz]) rotate(-tilt) translate([-total_d, 0]) offset(delta = 0.4) square([total_d, outer_h + 20]);
  }
}

module stand() {
  chan_w = 13 * 3 + 10;
  difference() {
    rotate([90, 0, 90]) linear_extrude(stand_w, center = true) stand_profile();
    // канал под решёткой: звук уходит вниз и вперёд
    translate([spk_x - chan_w / 2, -1, stand_t]) cube([chan_w, Bx - 1, 100]);
  }
}

// ---------------------------------------------------------------- макеты для сборки
module dummies() {
  color("#0a5d2a") translate([bx0, by0, z_pb]) difference() {
    cube([pcb_w, pcb_h, pcb_t]);
    for (h = holes) translate([h[0] - bx0, h[1] - by0, -1]) cylinder(d = hole_d, h = 4);
  }
  color("#222") translate([bx0 + glass_l, by0 + glass_b, z_g - lcd_t]) cube([glass_w, glass_h, lcd_t]);
  color("#1565c0") translate([v_x0, v_y0, z_g - 0.05]) cube([v_x1 - v_x0, v_y1 - v_y0, 0.1]);
  color("#aaa") translate([bx0 - 0.3, usb_y - 4.5, usb_zc - 1.6]) cube([7.5, 9, 3.2]);
  for (b = btns) color("#ddd") translate([b[0], b[1], z_pb - rear_h]) cylinder(d = 3.5, h = rear_h);
  color("#e07040") translate([spk_x - spk_l / 2, spk_y0, spk_z0 + 0.3]) cube([spk_l, spk_t, spk_w]);
  color("#6a3fb5") translate([max_x - max_l / 2, in_y0 + 0.5, wall + 0.5]) cube([max_l, 1.6, max_w]);
}

module fit_test() {
  // тонкий срез рамки: окно, стойки (3 мм) и положение отверстий
  intersection() { bezel(); translate([-200, -200, z_g - 3]) cube([400, 400, 10]); }
}

// ---------------------------------------------------------------- вывод
module bezel_print() { translate([0, 0, total_d]) rotate([180, 0, 0]) bezel(); }
// вставка в тех же координатах, что и рамка для печати: в слайсере совпадёт сама
module text_print() { translate([0, 0, total_d]) rotate([180, 0, 0]) front_label(text_d); }

if (part == "bezel") bezel_print();
else if (part == "text") text_print();
else if (part == "tub") tub();
else if (part == "stand") stand();
else if (part == "fit_test") translate([0, 0, total_d]) rotate([180, 0, 0]) fit_test();
else if (part == "print_all") {
  bezel_print();
  translate([0, outer_h + 10, 0]) tub();
  translate([0, -outer_h - 10, 0]) stand();
} else if (part == "section") {
  // разрез по X через динамик — проверка зазоров
  intersection() {
    union() { color("#2b2f36") bezel(); color("#3a404a") tub(); dummies(); }
    translate([spk_x - 200, -200, -1]) cube([200, 400, 100]);
  }
} else {
  color("#2b2f36") bezel();
  if (len(front_text) > 0) color("#d32f2f") front_label(text_d);
  color("#3a404a", 0.6) tub();
  dummies();
}
