#include "drawing.hpp"

namespace lab {
namespace {

Text clock_text(std::uint64_t tick) {
    const auto seconds = tick / 60;
    return number(seconds / 60, 2) + L":" + number(seconds % 60, 2) +
           L"." + number((tick % 60) * 100 / 60, 2);
}
Text coordinates(patrol::Point pt) {
    return L"(" + number(pt.x, 3) + L", " + number(pt.y, 3) + L")";
}

void header(Painter& p, const Lab& ui) {
    p.fill(0, 0, screen_w, 82, 0xff111821);
    p.stroke(0, 82, screen_w, 82, line);
    p.polygon({{26, 27}, {46, 19}, {66, 27}, {66, 36}, {46, 28}, {35, 32},
               {63, 44}, {58, 52}, {26, 38}}, mint);
    p.polygon({{26, 42}, {47, 51}, {54, 54}, {46, 63}, {32, 54}}, 0xff3db99d);
    p.text(81, 40, L"SENTINEL", 26, bright, logo);
    p.text(222, 42, L"ENGINE", 15, mint, mono_bold);
    p.stroke(302, 26, 302, 56, 0xff33414e);
    p.text(327, 41, L"巡逻沙盘", 19, normal, bold);

    const Ink button = 0xff202c39, hovered = 0xff304252;
    p.box(play, 7, ui.hover(play) ? 0xff9af5dc : mint);
    const int icon = play.x + 29;
    if (ui.paused) {
        p.polygon({{icon - 5, 33}, {icon + 8, 41}, {icon - 5, 49}}, dark);
    } else {
        p.fill(icon - 6, 33, 4, 16, dark);
        p.fill(icon + 3, 33, 4, 16, dark);
    }
    p.text(play.x + 49, 41, ui.paused ? L"继续" : L"暂停", 16, dark, bold);
    p.box(step, 7, ui.hover(step) ? hovered : button, 0xff344251);
    p.polygon({{step.x + 21, 34}, {step.x + 31, 41}, {step.x + 21, 48}}, normal);
    p.fill(step.x + 33, 34, 2, 14, normal);
    p.text(step.x + 47, 41, L"单步", 16, bright);
    p.box(reset, 7, ui.hover(reset) ? hovered : button, 0xff344251);
    Gdiplus::Pen arrow{Gdiplus::Color(normal), 2.0f};
    p.g.DrawArc(&arrow, reset.x + 21, 34, 14, 14, 208.0f, 307.0f);
    p.polygon({{reset.x + 19, 32}, {reset.x + 26, 39}, {reset.x + 19, 39}}, normal);
    p.text(reset.x + 47, 41, L"重置", 16, bright);
    p.box(speed, 7, ui.hover(speed) ? hovered : button, 0xff344251);
    constexpr const wchar_t* labels[]{L"1.0×", L"2.0×", L"0.5×"};
    p.text(speed.x + 42, 41, labels[ui.speed_index], 17, bright, mono_bold, center);
    const Ink tint = ui.paused ? amber : mint;
    p.dot(1176, 41, 10, opacity(tint, 28));
    p.dot(1176, 41, 4, tint);
    p.text(1195, 41, ui.paused ? L"已暂停" : L"运行中", 16, tint, bold);
    p.stroke(1267, 28, 1267, 54, line);
    p.text(1414, 41, clock_text(ui.sim->stats().ticks), 24, bright, mono_bold, right);
}

void viewport(Painter& p, const Lab& ui) {
    p.box({24, 104, 968, 696}, 13, panel, line);
    p.text(48, 137, L"中继站 07", 22, bright, bold);
    p.text(178, 139, L"RELAY STATION", 15, dim, mono);
    p.box(paths, 6, ui.hover(paths) ? 0xff293949 : 0xff1c2834, 0xff334453);
    p.text(paths.x + 14, 139, L"路线", 15, normal);
    p.box({paths.x + 60, 130, 34, 18}, 9, ui.routes ? 0xff287764 : 0xff45515e);
    p.dot(paths.x + (ui.routes ? 85 : 69), 139, 6, ui.routes ? mint : dim);
    p.box(ping, 6, ui.hover(ping) ? 0xff493622 : 0xff2c2722, 0xff735234);
    p.ring(ping.x + 22, 139, 7, amber, 1.5f);
    p.dot(ping.x + 22, 139, 3, amber);
    p.text(ping.x + 41, 139, L"在中心投放信标", 15, amber, bold);
    draw_map(p, ui);
    p.dot(57, 766, 5, mint);
    p.text(73, 766, L"选中守卫", 15, normal);
    p.stroke(159, 766, 193, 766, 0xff8dc3ce, 1.5f, true);
    p.text(204, 766, L"巡逻路线", 15, normal);
    p.polygon({{298, 759}, {305, 766}, {298, 773}, {291, 766}}, amber);
    p.text(317, 766, L"信标", 15, normal);
    p.text(967, 766, L"点击地图投放信标，距离最近的守卫会前往调查", 15, dim, regular, right);
}

void inspector(Painter& p, const Lab& ui) {
    p.box({1012, 104, 404, 365}, 13, panel, line);
    const auto entity = ui.sim->guards()[ui.selected];
    const auto& registry = ui.sim->entities();
    const auto& unit = registry.get<patrol::Unit>(entity);
    const auto& leg = registry.get<patrol::Travel>(entity);
    const auto pos = registry.get<patrol::Position>(entity).at;
    p.text(1036, 138, L"实体检查器", 20, bright, bold);
    p.text(1392, 138, L"ID " + number(entity.index, 3) + L"  /  GEN " + number(entity.generation),
           15, dim, mono, right);
    for (int i = 0; i < static_cast<int>(patrol::unit_count); ++i) {
        const auto box = tab(i);
        const bool selected = static_cast<std::size_t>(i) == ui.selected;
        const auto normal_tab = ui.hover(box) ? 0xff263747 : 0xff19232f;
        p.box(box, 6, selected ? 0xff193832 : normal_tab, selected ? 0xff459f89 : 0xff2b3947);
        p.text(box.x + box.w / 2, box.y + box.h / 2, callsign(i), 17, selected ? mint : normal,
               mono_bold, center);
    }
    const bool waiting = unit.mode == patrol::Mode::scan;
    const bool responding = unit.mode == patrol::Mode::respond;
    const auto tint = waiting || responding ? amber : mint;
    constexpr const wchar_t* states[]{L"巡逻中", L"前往信标", L"正在调查", L"返回路线"};
    p.text(1036, 249, L"当前状态", 16, dim);
    p.text(1392, 249, states[static_cast<int>(unit.mode)], 17, tint, bold, right);
    p.text(1036, 287, L"位置坐标", 16, dim);
    p.text(1392, 287, coordinates(pos), 18, bright, mono, right);
    p.text(1036, 325, L"目标坐标", 16, dim);
    p.text(1392, 325, coordinates(leg.to), 18, bright, mono, right);
    p.text(1036, 363, L"下一巡逻点", 16, dim);
    p.text(1392, 363, number(unit.next + 1, 2) + L" / 06", 18, bright, mono, right);
    p.stroke(1036, 387, 1392, 387, line);
    const int total = waiting ? patrol::scan_ticks : leg.duration;
    const int passed = waiting ? total - unit.remaining : leg.elapsed;
    p.text(1036, 413, waiting ? L"调查进度" : L"本段行程", 15, normal);
    p.text(1392, 413, number(passed * 100 / total) + L"%", 17, tint, mono_bold, right);
    p.box({1036, 436, 356, 7}, 3, 0xff2b3845);
    const int progress = passed * 356 / total;
    if (progress >= 6) p.box({1036, 436, progress, 7}, 3, tint);
}

void feed(Painter& p, const Lab& ui) {
    p.box({1012, 489, 404, 311}, 13, panel, line);
    p.text(1036, 522, L"事件记录", 20, bright, bold);
    p.text(1392, 523, L"按时间倒序", 14, dim, regular, right);
    p.stroke(1036, 551, 1392, 551, line);
    const auto& entries = ui.sim->journal();
    const auto count = std::min<std::size_t>(5, entries.size());
    for (std::size_t i = 0; i < count; ++i) {
        const auto& event = entries[i];
        const int y = 580 + static_cast<int>(i) * 46;
        const bool initial = event.action == patrol::Action::startup;
        const bool signal = event.action == patrol::Action::signal;
        const bool arrive = event.action == patrol::Action::arrived;
        const auto tint = (signal || arrive) ? amber :
            (event.action == patrol::Action::waypoint ? ice : mint);
        constexpr const wchar_t* verbs[]{L"场景已就绪", L"抵达巡逻点", L"响应信标",
                                         L"开始调查", L"返回巡逻路线", L"取消上次任务"};
        p.text(1036, y, clock_text(event.tick), 15, dim, mono);
        if (i + 1 < count) p.stroke(1129, y + 9, 1129, y + 37, 0xff334351);
        p.dot(1129, y, 4, tint);
        p.text(1148, y, initial ? L"CORE" : callsign(event.unit), 16, tint, mono_bold);
        p.text(1205, y, verbs[static_cast<int>(event.action)], 15, bright);
        if (initial) p.text(1392, y, L"60 Hz", 15, dim, mono, right);
        else if (signal || event.action == patrol::Action::waypoint || arrive) {
            p.text(1392, y, coordinates(event.at), 14, dim, mono, right);
        }
    }
    if (count == 1) {
        p.text(1036, 646, L"等待守卫抵达路点或接收信标。", 15, dim);
    }
}

void footer(Painter& p, const Lab& ui) {
    const auto& stats = ui.sim->stats();
    p.box({24, 820, 1392, 56}, 10, panel, line);
    const auto metric = [&](int x, const Text& label, const Text& value, Ink ink = bright) {
        p.text(x, 848, label, 15, dim);
        p.text(x + 64, 848, value, 17, ink, mono_bold);
    };
    metric(48, L"步频", L"60 Hz", mint);
    metric(199, L"逻辑帧", number(stats.ticks, 6));
    metric(385, L"实体", number(ui.sim->entities().size()));
    metric(502, L"事件", number(stats.events));
    metric(639, L"命令", number(stats.commands));
    metric(775, L"丢步", number(stats.dropped), stats.dropped ? amber : bright);
    p.stroke(938, 836, 938, 860, 0xff32414d);
    const auto key = [&](int x, int w, const Text& name, const Text& label) {
        p.box({x, 835, w, 26}, 4, 0xff202b37, 0xff364656);
        p.text(x + w / 2, 848, name, 14, normal, mono_bold, center);
        p.text(x + w + 10, 848, label, 14, normal);
    };
    key(972, 56, L"SPACE", ui.paused ? L"继续" : L"暂停");
    key(1090, 26, L"N", L"单步");
    key(1178, 26, L"R", L"重置");
    key(1266, 44, L"1-4", L"选择守卫");
}

} // namespace

void Lab::render(Gdiplus::Bitmap& bitmap) const {
    Painter p(bitmap);
    header(p, *this);
    viewport(p, *this);
    inspector(p, *this);
    feed(p, *this);
    footer(p, *this);
}
} // namespace lab
