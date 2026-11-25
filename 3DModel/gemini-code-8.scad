// ==============================================================
// 倒 T 型正交交叉外壳 (精简最终打印版)
// ==============================================================

$fn = 36;

wall_t        = 2.0;   // 壳体壁厚
clearance     = 0.3;   // 卡口公差

// 墨水屏尺寸
scr_l         = 90.0;  // 屏长边 (X)
scr_w         = 39.5    ;  // 屏短边 (Y)
scr_t         = 1.2;   // 屏厚
view_l        = 70.0;  // 视窗长 (X)
view_w        = 29.0;  // 视窗宽 (Y)

// 底壳屏幕支撑台参数
ledge_w       = 3.0;   // 前/左/右支撑台宽
ledge_w_back  = 4.0;   // 后长边支撑台宽
ledge_t       = 0.5;   // 支撑台厚
ledge_chamfer = true;  // 底部45°无支撑倒角
left_keep_y   = 10.0;  // 左侧前后转弯沿 Y 保留长度
left_corner_x = 6.5;   // 左侧前后转弯沿 X 延伸长度 (避让驱动板)
right_cut_w   = 18.0;  // 右侧短边居中切除长度

// 驱动板与 USB 参数
pcb_w         = 27.0;  // 宽 (X)
pcb_l         = 30.0;  // 长 (Y) -> 已缩小 2.0mm (原 31.0mm -> 30.0mm)
pcb_overlap   = 20.0;  // 重叠长度
pcb_ext       = pcb_l - pcb_overlap; // 向下突出屏幕长度自动联动为 10mm
pcb_pos_x     = 7.0;   // 距屏左缘距离
usb_w         = 11.0;  // USB 水平宽度
usb_h         = 4.5;   // USB 开孔高度

// 壳深与止口参数
depth_top     = 3.5;   // 上盖内深
depth_bot     = 9.0;  // 底壳内深
lip_w         = 1.0;   // 止口壁厚
lip_h         = 1.0;   // 止口高度

// 三向长公扣 & 底壳母槽参数 (后/左/右)
snap_overhang = 0.65;  // 倒扣深度
snap_h        = 1.2;   // 锁舌高度
snap_w_fb     = 12.0;  // 后长边卡扣宽
snap_w_lr     = 10.0;  // 左/右短边卡扣宽
snap_arm_t    = 1.0;   // 公扣悬臂厚
snap_drop     = 3.8;   // 公扣下延长度
snap_gap      = 0.45;  // 悬臂两侧释放槽宽

outer_l       = scr_l + wall_t * 2;
outer_w       = scr_w + wall_t * 2;
snap_back_x   = outer_l / 2;
snap_left_y   = outer_w / 2;
snap_right_y  = outer_w / 2;

// ==============================================================
// 输出与预览模式:
// 0 = 仅上盖 (正面朝下贴床，按 F6 导出 Top_Lid.stl)
// 1 = 仅底壳 (底面朝下贴床，按 F6 导出 Bottom_Case.stl)
// 2 = 扣合悬空对齐预览
// ==============================================================
render_mode = 1;

if (render_mode == 0) {
    top_lid_for_print();
} else if (render_mode == 1) {
    bottom_case_in_place();
} else if (render_mode == 2) {
    bottom_case_in_place();
    translate([0, 0, depth_bot + wall_t + 16.0])
        top_lid_in_place();
}

// ==============================================================
// 核心 2D 轮廓
// ==============================================================
module t_outer_2d() {
    union() {
        square([outer_l, outer_w]);
        translate([pcb_pos_x, -pcb_ext])
            square([pcb_w + wall_t * 2, pcb_ext + 0.1]);
    }
}

module t_inner_2d(offset_val = 0) {
    union() {
        translate([wall_t - offset_val, wall_t - offset_val])
            square([scr_l + offset_val * 2, scr_w + offset_val * 2]);
        translate([pcb_pos_x + wall_t - offset_val, -pcb_ext + wall_t - offset_val])
            square([pcb_w + offset_val * 2, pcb_ext + wall_t + 0.1 + offset_val]);
    }
}

// ==============================================================
// 上盖与加长公扣
// ==============================================================
module top_male_snap(w) {
    union() {
        translate([-w/2, -snap_arm_t - clearance, -snap_drop])
            cube([w, snap_arm_t, depth_top + snap_drop]);
        translate([-w/2, -clearance, -snap_drop])
            rotate([90, 0, 90])
                linear_extrude(w)
                    polygon([
                        [0, 0],
                        [snap_overhang, snap_overhang],
                        [snap_overhang, snap_overhang + snap_h],
                        [0, snap_overhang + snap_h]
                    ]);
    }
}

module top_lid_in_place() {
    color("SteelBlue", 0.95)
    union() {
        difference() {
            linear_extrude(depth_top + wall_t)
                t_outer_2d();
            translate([(outer_l - view_l)/2, (outer_w - view_w)/2, -0.1])
                cube([view_l, view_w, depth_top + wall_t + 0.2]);
            translate([0, 0, -0.1])
                linear_extrude(depth_top + 0.1)
                    t_inner_2d(0);
            translate([0, 0, -0.1])
                linear_extrude(lip_h + 0.5)
                    t_inner_2d(lip_w + clearance);

            // 三向公扣释放槽
            translate([snap_back_x - snap_w_fb/2 - snap_gap, outer_w - wall_t - 0.1, -0.1])
                cube([snap_w_fb + snap_gap*2, lip_w + clearance + 0.1, depth_top + 0.1]);
            translate([wall_t - lip_w - clearance, snap_left_y - snap_w_lr/2 - snap_gap, -0.1])
                cube([lip_w + clearance + 0.1, snap_w_lr + snap_gap*2, depth_top + 0.1]);
            translate([outer_l - wall_t - 0.1, snap_right_y - snap_w_lr/2 - snap_gap, -0.1])
                cube([lip_w + clearance + 0.1, snap_w_lr + snap_gap*2, depth_top + 0.1]);
        }

        translate([snap_back_x, outer_w - wall_t, 0])
            top_male_snap(snap_w_fb);
        translate([wall_t, snap_left_y, 0])
            rotate([0, 0, 90])
                top_male_snap(snap_w_lr);
        translate([outer_l - wall_t, snap_right_y, 0])
            rotate([0, 0, -90])
                top_male_snap(snap_w_lr);
    }
}

module top_lid_for_print() {
    translate([0, outer_w, depth_top + wall_t])
        rotate([180, 0, 0])
            top_lid_in_place();
}

// ==============================================================
// 底壳、母槽与局部支撑台
// ==============================================================
module bottom_female_slot_and_cutout(w) {
    slot_w   = w + 0.8;
    slot_d   = snap_overhang + 0.15;
    slot_h   = snap_h + 0.35;
    z_hook   = -(snap_drop - snap_overhang - snap_h);
    cutout_d = 2.6;
    cutout_h = snap_drop + 2.0;

    union() {
        translate([-slot_w/2, -0.1, z_hook - slot_h + 0.15])
            cube([slot_w, slot_d + 0.1, slot_h]);
        translate([-slot_w/2 - 0.4, -cutout_d, -cutout_h])
            cube([slot_w + 0.8, cutout_d + 0.1, cutout_h + 0.5]);
    }
}

module inner_wall_hanging_ledge() {
    z_scr_bot          = depth_bot + wall_t - scr_t;
    z_ledge_bot        = z_scr_bot - ledge_t;
    max_w              = max(ledge_w, ledge_w_back);
    chamfer_h          = ledge_chamfer ? min(max_w * 0.65, z_ledge_bot - wall_t - 0.5) : 0;
    back_ledge_start_x = snap_back_x - (snap_w_fb + 0.8) / 2 - 3.0;
    left_mid_cut_h     = scr_w - left_keep_y * 2;

    color("SeaGreen")
    difference() {
        union() {
            translate([wall_t - 0.05, wall_t - 0.05, z_ledge_bot])
                linear_extrude(ledge_t)
                    difference() {
                        square([scr_l + 0.1, scr_w + 0.1]);
                        translate([ledge_w + 0.05, ledge_w + 0.05])
                            square([scr_l - ledge_w * 2, scr_w - ledge_w - ledge_w_back]);
                    }

            if (ledge_chamfer && chamfer_h > 0.2) {
                difference() {
                    translate([wall_t - 0.05, wall_t - 0.05, z_ledge_bot - chamfer_h])
                        linear_extrude(chamfer_h + 0.01)
                            difference() {
                                square([scr_l + 0.1, scr_w + 0.1]);
                                translate([ledge_w + 0.05, ledge_w + 0.05])
                                    square([scr_l - ledge_w * 2, scr_w - ledge_w - ledge_w_back]);
                            }
                    hull() {
                        translate([wall_t + ledge_w, wall_t + ledge_w, z_ledge_bot + 0.01])
                            linear_extrude(0.02)
                                square([scr_l - ledge_w * 2, scr_w - ledge_w - ledge_w_back]);
                        translate([wall_t + 0.6, wall_t + 0.6, z_ledge_bot - chamfer_h - 0.01])
                            linear_extrude(0.02)
                                square([scr_l - 1.2, scr_w - 1.2]);
                    }
                }
            }
        }

        // 前端避让驱动板与排线
        translate([wall_t + left_corner_x, wall_t - 0.2, z_ledge_bot - chamfer_h - 0.5])
            cube([(pcb_pos_x + pcb_w) - left_corner_x + 0.2, ledge_w + 0.4, ledge_t + chamfer_h + 1.0]);

        // 左侧中段切除 (保留前后双直角转弯)
        if (left_mid_cut_h > 0) {
            translate([wall_t - 0.2, wall_t + left_keep_y, z_ledge_bot - chamfer_h - 0.5])
                cube([ledge_w + 0.4, left_mid_cut_h, ledge_t + chamfer_h + 1.0]);
        }

        // 后长边左侧避让驱动板 (保留后卡扣左 3mm 起向右延伸段)
        translate([wall_t + left_corner_x, wall_t + scr_w - ledge_w_back - 0.2, z_ledge_bot - chamfer_h - 0.5])
            cube([back_ledge_start_x - (wall_t + left_corner_x), ledge_w_back + 0.4, ledge_t + chamfer_h + 1.0]);

        // 右侧短边居中切除 18mm
        translate([wall_t + scr_l - ledge_w - 0.2, wall_t + (scr_w - right_cut_w) / 2, z_ledge_bot - chamfer_h - 0.5])
            cube([ledge_w + 0.4, right_cut_w, ledge_t + chamfer_h + 1.0]);
    }
}

module bottom_case_in_place() {
    z_top_wall = depth_bot + wall_t;

    difference() {
        union() {
            color("DimGray")
            difference() {
                linear_extrude(z_top_wall)
                    t_outer_2d();
                translate([0, 0, wall_t])
                    linear_extrude(depth_bot + 1.0)
                        t_inner_2d(0);
            }

            color("DarkOrange")
            translate([0, 0, z_top_wall - 0.01])
                linear_extrude(lip_h)
                    difference() {
                        t_inner_2d(lip_w);
                        t_inner_2d(0);
                    }

            inner_wall_hanging_ledge();
        }

        // USB 接口开孔 (随 pcb_ext 自动对齐最底端外壁)
        translate([pcb_pos_x + wall_t + (pcb_w - usb_w)/2, -pcb_ext - 0.1, wall_t + 3.5])
            cube([usb_w, wall_t + 0.5, usb_h]);

        translate([snap_back_x, outer_w - wall_t, z_top_wall])
            bottom_female_slot_and_cutout(snap_w_fb);
        translate([wall_t, snap_left_y, z_top_wall])
            rotate([0, 0, 90])
                bottom_female_slot_and_cutout(snap_w_lr);
        translate([outer_l - wall_t, snap_right_y, z_top_wall])
            rotate([0, 0, -90])
                bottom_female_slot_and_cutout(snap_w_lr);
    }
}