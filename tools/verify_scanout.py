# SPDX-License-Identifier: MIT
"""Check the desktop states captured from QEMU's actual scanout."""

import argparse
import calendar
import re
import struct
from datetime import datetime, timedelta
from functools import cache
from pathlib import Path

from pack_font import raster_face


def read_capture(image: Path, screen: tuple[int, int]) -> memoryview:
    capture = image.read_bytes()
    header = re.match(rb"P6\r?\n([0-9]+) ([0-9]+)\r?\n255\r?\n", capture)
    if header is None:
        raise ValueError(f"{image.name}: expected a QEMU P6 RGB screendump")
    width, height = map(int, header.groups())
    if (width, height) != screen:
        raise ValueError(f"{image.name}: unexpected size {width}x{height}")
    pixels = memoryview(capture)[header.end() :]
    if len(pixels) != width * height * 3:
        raise ValueError(f"{image.name}: unexpected number of RGB bytes")
    return pixels


def background_pixel(
    wallpaper: bytes | None, screen: tuple[int, int], x: int, y: int,
) -> str:
    target_width, target_height = screen
    if wallpaper is None:
        center = target_height // 2
        fade = 20 * abs(y - center) // center
        return bytes((45 - fade, 43 + fade // 2, 91 + fade)).hex()

    width, height = struct.unpack_from("<II", wallpaper, 4)
    # The test modes are 4:3 and 16:9. Only 4:3 removes source columns.
    crop = height * target_width // target_height
    sx = (width - crop) // 2 + x * crop // target_width
    sy = y * height // target_height
    offset = 12 + (sy * width + sx) * 3
    blue, green, red = wallpaper[offset : offset + 3]
    return bytes(
        (9 * value + shade + 5) // 10
        for value, shade in zip((red, green, blue), (5, 8, 24))
    ).hex()


def read_wallpaper(path: Path | None, serial: str) -> bytes | None:
    shown = "DESKTOP:WALLPAPER:READY" in serial
    if (path is not None) != shown:
        raise ValueError("Guest wallpaper differs from the image profile")
    if not shown:
        return None
    source = path.read_bytes()
    if len(source) != 12 + 1920 * 1080 * 3:
        raise ValueError("Unexpected wallpaper package size")
    if struct.unpack_from("<4sII", source) != (b"LWR1", 1920, 1080):
        raise ValueError("Unexpected wallpaper package header")
    return source


@cache
def font_samples(size: int):
    rows, alpha = raster_face(size)
    return {row[0]: row[1:] for row in rows}, alpha


def verify_label(
    rgb: memoryview,
    screen_width: int,
    label: str,
    origin: tuple[int, int],
    size: int,
    colors: tuple[str, str],
    clear_until: int | None = None,
) -> int:
    glyphs, alpha = font_samples(size)
    foreground, background = map(bytes.fromhex, colors)
    left, baseline = origin
    advance = 0
    expected = {}
    for char in label:
        offset, step, dx, dy, width, height = glyphs[ord(char)]
        x = left + (advance + 32) // 64 + dx
        y = baseline + dy
        for row in range(height):
            for col in range(width):
                value = alpha[offset + row * width + col]
                point = (x + col, y + row)
                back = expected.get(point, background)
                expected[point] = bytes(
                    (old * (255 - value) + new * value + 127) // 255
                    for old, new in zip(back, foreground)
                )
        advance += step
    if not expected or all(value == background for value in expected.values()):
        raise ValueError(f"Empty expected ink for {label!r}")
    for (x, y), pixel in expected.items():
        offset = (y * screen_width + x) * 3
        actual = rgb[offset : offset + 3].tobytes()
        if actual != pixel:
            raise ValueError(
                f"{label!r} at ({x}, {y}): expected #{pixel.hex()}, "
                f"got #{actual.hex()}"
            )
    if clear_until is not None:
        start = 1 + max(x for x, _ in expected)
        top = min(y for _, y in expected)
        end = 1 + max(y for _, y in expected)
        if start >= clear_until:
            raise ValueError(f"No clear span after {label!r}")
        blank = background * (clear_until - start)
        for y in range(top, end):
            first = (y * screen_width + start) * 3
            last = (y * screen_width + clear_until) * 3
            if rgb[first:last] != blank:
                raise ValueError(f"Unexpected text after {label!r} on row {y}")
    return len(expected)


def system_checks(serial, screen, mode, scale, expected_cpus, expected_memory):
    def px(units):
        return (units * scale + 50) // 100

    cpu = re.search(r"^SMP:CPUS=0x([0-9a-f]+)$", serial, re.MULTILINE)
    memory = re.search(r"^MEMORY:USABLE=0x([0-9a-f]+)$", serial, re.MULTILINE)
    brand = re.search(
        r"^DESKTOP:SYSTEM:CPU_BRAND=([ -~]{1,48})$", serial, re.MULTILINE,
    )
    ranges = re.search(r"^MEMORY:ENTRIES=0x([0-9a-f]+)$", serial, re.MULTILINE)
    pitch = re.search(
        r"^FRAMEBUFFER:PITCH=0x([0-9a-f]+)$", serial, re.MULTILINE,
    )
    if not (cpu and memory and brand and ranges and pitch):
        raise ValueError("Missing processor, memory or framebuffer snapshot")
    if int(cpu[1], 16) != expected_cpus or int(ranges[1], 16) == 0:
        raise ValueError("Missing or unexpected CPU and memory snapshot")
    usable_mib = int(memory[1], 16) // (1024 * 1024)
    if not 0 < usable_mib <= expected_memory:
        raise ValueError("Usable memory differs from the QEMU profile")

    width, height = screen
    pitch_bytes = int(pitch[1], 16)
    if pitch_bytes < width * mode["BPP"] // 8:
        raise ValueError("Invalid framebuffer stride")
    system_width = min(px(780), width - 2 * px(24))
    work = height - px(43) - px(55)
    system_height = min(px(590), work - 2 * px(10))
    x = (width - system_width) // 2
    y = px(43) + (work - system_height) // 2
    compact = system_height < px(410)
    margin = px(16 if compact else 24)
    gap = px(8 if compact else 14)
    left = x + margin
    card_width = system_width - 2 * margin
    hero_y = y + px(40) + margin
    summary_y = hero_y + px(42 if compact else 84) + gap
    detail_y = summary_y + px(55 if compact else 90) + gap
    detail_height = y + system_height - detail_y - margin
    detail_height = (
        min(detail_height, px(82)) if compact else (detail_height - gap) // 2
    )
    detail_baseline = (detail_height - px(52)) // 2 + px(39)
    column_gap = px(11)
    column_width = (card_width - 2 * column_gap) // 3
    second = left + column_width + column_gap
    third = second + column_width + column_gap
    detail_right = left + (card_width - column_gap) * 2 // 3 + column_gap
    inset = px(12)
    icon_inset = px(10 if compact else 17)
    icon_width = px(30 if compact else 49)
    hero_x = left + icon_inset + icon_width + px(14)
    labels = [
        ("Información del sistema", (x + px(20), y + px(26)), px(15),
         ("e9ebf7", "222637")),
        ("Lúmira", (hero_x, hero_y + px(28 if compact else 38)), px(22),
         ("e9ebf7", "222637"), hero_x + px(116)),
        (str(expected_cpus), (left + inset, summary_y + px(42)), px(22),
         ("e9ebf7", "222637")),
        (str(usable_mib), (second + inset, summary_y + px(42)), px(22),
         ("e9ebf7", "222637")),
        (f"{width} × {height}", (third + inset, summary_y + px(42)), px(22),
         ("e9ebf7", "222637")),
        ("Píxeles del modo activo",
         (third + inset, summary_y + px(52 if compact else 69)), px(11),
         ("a9b0c8", "222637")),
        (brand[1], (left + inset, detail_y + detail_baseline), px(15),
         ("e9ebf7", "222637")),
        (f"RGB de {mode['BPP']} bits",
         (detail_right + inset, detail_y + detail_baseline), px(15),
         ("e9ebf7", "222637")),
    ]
    stages = {
        "system-info": (
            ("system window outline", x, y, "40465f"),
            ("identity card", left + px(10), hero_y, "40465f"),
            ("CPU card", left + px(10), summary_y, "40465f"),
            ("memory card", second + px(10), summary_y, "40465f"),
            ("display card", third + px(10), summary_y, "40465f"),
            ("processor detail", left + px(10), detail_y, "40465f"),
            ("framebuffer detail", detail_right + px(10), detail_y, "40465f"),
        ),
        "system-closed": (
            ("system window erased", x, y, None),
            ("detail cards erased", left + px(10), detail_y, None),
        ),
    }
    if not compact:
        diagnostic_y = detail_y + detail_height + gap
        baseline = diagnostic_y + detail_baseline
        labels.extend([
            (str(int(ranges[1], 16)), (left + inset, baseline), px(15),
             ("e9ebf7", "222637")),
            (str(pitch_bytes), (detail_right + inset, baseline), px(15),
             ("e9ebf7", "222637")),
        ])
    return stages, labels


MONTHS = (
    "Enero", "Febrero", "Marzo", "Abril", "Mayo", "Junio",
    "Julio", "Agosto", "Septiembre", "Octubre", "Noviembre", "Diciembre",
)


def centered_run(label, size, x, width, baseline, colors):
    glyphs, _ = font_samples(size)
    advance = (sum(glyphs[ord(char)][1] for char in label) + 32) // 64
    return label, (x + (width - advance) // 2, baseline), size, colors


def verify_calendar_capture(
    directory, stage, screen, scale, stamp, displayed, wallpaper,
):
    def px(value):
        return (value * scale + 50) // 100

    width, height = screen
    rgb = read_capture(directory / f"{stage}.ppm", screen)
    right = width - px(16)
    task_y = height - px(55)
    top_x = right - px(154)
    task_x = right - px(106)
    top_y = px(7)
    task_clock_y = task_y + px(5)
    panel_x = right - px(362)
    panel_y = task_y - px(254)
    text = ("e9ebf7", "222637")
    muted = ("a9b0c8", "222637")
    clock = f"{stamp.hour:02d}:{stamp.minute:02d}"
    short_date = f"{stamp.day:02d} {MONTHS[stamp.month - 1][:3].upper()}"
    iso_date = f"{stamp.day:02d}/{stamp.month:02d}/{stamp.year:04d}"
    runs = (
        centered_run(clock, px(15), top_x, px(65), top_y + px(20), text),
        centered_run(short_date, px(11), top_x + px(65), px(154) - px(65),
                     top_y + px(20), muted),
        centered_run(clock, px(15), task_x, px(106),
                     task_clock_y + px(19), text),
        centered_run(iso_date, px(11), task_x, px(106),
                     task_clock_y + px(36), muted),
    )
    for run in runs:
        verify_label(rgb, width, *run)

    is_open = displayed is not None
    control = "9aa7fb" if is_open else "40465f"
    for x, y in ((top_x, top_y), (task_x, task_clock_y)):
        offset = (y * width + x) * 3
        if rgb[offset:offset + 3].hex() != control:
            raise ValueError(f"{stage}: clock outline differs from panel state")
    offset = (panel_y * width + panel_x) * 3
    expected = "40465f" if is_open else background_pixel(
        wallpaper, screen, panel_x, panel_y,
    )
    if rgb[offset:offset + 3].hex() != expected:
        raise ValueError(f"{stage}: calendar surface differs from its state")
    if is_open:
        verify_calendar_grid(rgb, width, px, panel_x, panel_y, stamp, displayed)


def verify_calendar_grid(rgb, width, px, panel_x, panel_y, stamp, displayed):
    year, month = displayed
    first, count = calendar.monthrange(year, month)
    inset = px(12)
    left = panel_x + inset
    cell_width = (px(362) - 2 * inset) // 7
    verify_label(
        rgb, width, f"{MONTHS[month - 1]} de {year}",
        (left, panel_y + px(29)), px(15), ("e9ebf7", "1b1e2d"),
    )
    verify_label(
        rgb, width, "UTC", (left, panel_y + px(47)), px(11),
        ("a9b0c8", "1b1e2d"),
    )
    for column, weekday in enumerate("LMXJVSD"):
        run = centered_run(
            weekday, px(11), left + column * cell_width, cell_width,
            panel_y + px(67), ("a9b0c8", "1b1e2d"),
        )
        verify_label(rgb, width, *run)
    for slot in range(42):
        row, column = divmod(slot, 7)
        x = left + column * cell_width
        y = panel_y + px(78) + row * px(25)
        day = slot - first + 1
        today = (year, month, day) == (stamp.year, stamp.month, stamp.day)
        base = "353f65" if today else "1b1e2d"
        offset = (y * width + x) * 3
        if rgb[offset:offset + 3].hex() != base:
            raise ValueError(f"Calendar selection differs in slot {slot}")
        if 1 <= day <= count:
            run = centered_run(
                str(day), px(15), x, cell_width, y + px(16),
                ("9aa7fb" if today else "e9ebf7", base),
            )
            verify_label(rgb, width, *run)
        else:
            blank = bytes.fromhex(base) * cell_width
            for line in range(px(23)):
                start = offset + line * width * 3
                if rgb[start:start + cell_width * 3] != blank:
                    raise ValueError(f"Unexpected day in empty slot {slot}")


def verify_calendar(directory, screen, scale, wallpaper, rtc_base, rollover):
    initial = datetime.fromisoformat(rtc_base)
    february = (2024, 2)
    march = (2024, 3)
    captures = [("calendar", initial, february)]
    current = initial
    if rollover:
        current = initial.replace(second=0) + timedelta(minutes=1)
        captures.append(("calendar-rollover", current, march))
    captures.extend([
        ("calendar-navigate", current, february if rollover else march),
        ("calendar-closed", current, None),
    ])
    for stage, stamp, displayed in captures:
        verify_calendar_capture(
            directory, stage, screen, scale, stamp, displayed, wallpaper,
        )
    print(f"Calendar verified: {len(captures)} UTC states and Monday-first grid")


def workspace_samples(active: int, scale: int):
    def px(units):
        return (units * scale + 50) // 100

    return tuple(
        (
            f"workspace {index:02}",
            px(132 + 41 * (index - 1)) + px(5),
            px(8) + px(13),
            "2b2e40" if index == active else "171b29",
        )
        for index in range(1, 4)
    )


def workspace_label(active: int, scale: int):
    def px(units):
        return (units * scale + 50) // 100

    label = f"{active:02}"
    size = px(11)
    glyphs, _ = font_samples(size)
    advance = (sum(glyphs[ord(char)][1] for char in label) + 32) // 64
    left = px(132 + 41 * (active - 1)) + (px(38) - advance) // 2
    return label, (left, px(8) + px(17)), size, ("9aa7fb", "2b2e40")


def window_stack_checks(
    x: int, y: int, width: int, taskbar: int, scale: int,
):
    def px(units):
        return (units * scale + 50) // 100

    offset_x = x + px(24)
    offset_y = min(y + px(24), taskbar - px(216) - px(10))
    first_task = px(112) + px(124) // 2
    second_task = px(240) + px(124) // 2
    underline = taskbar + px(8) + px(39) - 2 * px(2)
    minimize_x = offset_x + width - 3 * px(34) + px(34) // 2
    minimize_y = offset_y + px(21)
    raised = (
        ("foreground Pantalla", x, y, "7279b2"),
        ("visible rear border", offset_x + width - 1, offset_y + px(3), "40465f"),
        ("first task focused", first_task, underline, "9aa7fb"),
        ("second task inactive", second_task, underline, "a9b0c8"),
    )
    stages = {
        "windows-stacked": (
            ("rear Pantalla", x, y, "40465f"),
            ("foreground Configuración", offset_x, offset_y, "7279b2"),
            ("first task inactive", first_task, underline, "a9b0c8"),
            ("second task focused", second_task, underline, "9aa7fb"),
        ),
        "windows-raised": raised,
        "windows-restored": raised + workspace_samples(2, scale),
        "windows-revealed": (
            ("closed foreground erased", x, y, None),
            ("remaining Configuración", offset_x, offset_y, "40465f"),
            ("remaining task fills the first slot", first_task, underline, "9aa7fb"),
            ("released second slot", second_task, underline, "171b29"),
        ),
        "windows-minimized": (
            ("window removed", offset_x, offset_y, None),
            ("minimized task remains", first_task, underline, "40465f"),
        ) + workspace_samples(2, scale),
        "windows-unminimized": (
            ("restored window at same position", offset_x, offset_y, "40465f"),
            ("restored task is focused", first_task, underline, "9aa7fb"),
            ("minimize glyph", minimize_x, minimize_y, "a9b0c8"),
        ),
    }
    config = (
        "Configuración", (offset_x + px(20), offset_y + px(26)),
        px(15), ("e9ebf7", "222637"),
    )
    display = ("Pantalla", (x + px(20), y + px(26)), px(15), ("e9ebf7", "222637"))
    runs = {
        "windows-stacked": (config,),
        "windows-raised": (display,),
        "windows-restored": (display, workspace_label(2, scale)),
        "windows-revealed": (config,),
        "windows-minimized": (workspace_label(2, scale),),
        "windows-unminimized": (config,),
    }
    return stages, runs


def overview_shade(rgb: str) -> str:
    return bytes(
        (back * 25 + color * 230 + 127) // 255
        for back, color in zip(bytes.fromhex(rgb), bytes.fromhex("0c0f1b"))
    ).hex()


def resize_checks(x: int, y: int, width: int, taskbar: int, scale: int):
    def px(units):
        return (units * scale + 50) // 100

    left = x + px(24)
    top = min(y + px(24), taskbar - px(216) - px(10))
    right = left + width + px(40)
    bottom = top + px(216) - px(12)
    samples = (
        ("anchor stays in place", left, top, "40465f"),
        ("right edge grows", right - 1, top + px(48), "40465f"),
        ("bottom edge shrinks", left + px(80), bottom - 1, "40465f"),
        ("old edge returns to wallpaper", left, top + px(216) - 1, None),
        ("grip follows the new corner",
         right - px(17) + px(5), bottom - px(17) + px(15), "51566a"),
    )
    labels = (
        ("Configuración", (left + px(20), top + px(26)), px(15),
         ("e9ebf7", "222637")),
        ("Reducir animaciones", (left + px(24) + px(14), top + px(118) + px(25)),
         px(15), ("e9ebf7", "222637")),
    )
    return samples, labels


def maximize_checks(width: int, top: int, taskbar: int, scale: int):
    def px(units):
        return (units * scale + 50) // 100

    margin = px(9)
    title = top + margin
    right = width - margin
    bottom = taskbar - margin
    button_x = right - 2 * px(34)
    side, offset = px(8), px(3)
    rear_x = button_x + (px(34) - side) // 2 - offset // 2 + offset
    rear_y = title + px(21) - side // 2 + offset // 2 - offset
    samples = (
        ("maximized left margin", margin - 1, title, None),
        ("maximized top border", margin, title, "40465f"),
        ("maximized right border", right - 1, title + px(48), "40465f"),
        ("maximized bottom border", margin + px(80), bottom - 1, "40465f"),
        ("hidden resize grip", right - px(17) + px(5),
         bottom - px(17) + px(15), "1b1e2d"),
        ("restore glyph", rear_x + side // 2, rear_y, "a9b0c8"),
        ("taskbar unoccluded", margin + px(20), taskbar, "40465f"),
    )
    labels = (
        ("Configuración", (margin + px(20), title + px(26)), px(15),
         ("e9ebf7", "222637")),
        ("Reducir animaciones", (margin + px(24) + px(14),
                                 title + px(118) + px(25)),
         px(15), ("e9ebf7", "222637")),
    )
    return samples, labels


def snap_checks(screen, scale, float_width, source):
    def px(units):
        return (units * scale + 50) // 100

    width, height = screen
    margin, gap = px(9), px(8)
    top = px(43) + margin
    taskbar = height - px(55)
    bottom = taskbar - margin
    left_width = (width - 2 * margin - gap) // 2
    right_x = margin + left_width + gap
    right_width = width - margin - right_x
    stages = {
        "snap-top-preview": (
            ("full-width guide on left", margin, top + px(80), "9aa7fb"),
            ("full-width guide on right", width - margin - 1, top + px(80), "9aa7fb"),
            ("guide does not shade taskbar", width // 2, taskbar, "40465f"),
        ),
    }
    runs = {}
    if left_width < px(360):
        return stages, runs

    probe_x, probe_y = margin + left_width // 2, top + px(82)
    tint = bytes(
        (back * 217 + accent * 38 + 127) // 255
        for back, accent in zip(
            bytes.fromhex(background_pixel(source, screen, probe_x, probe_y)),
            bytes.fromhex("9aa7fb"),
        )
    ).hex()
    stages.update({
        "snap-left-preview": (
            ("left guide border", probe_x, top, "9aa7fb"),
            ("rounded guide corner", margin, top, None),
            ("guide is translucent", probe_x, probe_y, tint),
            ("right area left clear", right_x, probe_y, None),
        ),
        "snap-preview-cleared": (
            ("guide outline erased", probe_x, top, None),
            ("guide tint erased", probe_x, probe_y, None),
        ),
    })
    for side, x, side_width in (("left", margin, left_width), ("right", right_x, right_width)):
        stage = f"snap-{side}"
        end = x + side_width
        stages[stage] = (
            ("snapped top border", x, top, "40465f"),
            ("snapped side border", end - 1, top + px(48), "40465f"),
            ("snapped bottom border", x + px(80), bottom - 1, "40465f"),
            ("snapped resize grip hidden",
             end - px(17) + px(5), bottom - px(17) + px(15), "1b1e2d"),
            ("opposite half clear", right_x if side == "left" else margin, top, None),
        )
        runs[stage] = (
            ("Configuración", (x + px(20), top + px(26)), px(15), ("e9ebf7", "222637")),
        )
    stages["snap-left-restored"] = stages["snap-left"]
    runs["snap-left-restored"] = runs["snap-left"]

    float_height = px(216) - px(12)
    anchor = px(150) * float_width // right_width
    x = max(0, min(width // 2 - anchor, width - float_width - px(8)))
    y = max(px(43), min(height // 2 - px(20), taskbar - float_height - px(10)))
    stages["snap-detached"] = (
        ("floating anchor and title", x, y, "40465f"),
        ("original floating width", x + float_width - 1, y + px(48), "40465f"),
        ("original floating height", x + px(120), y + float_height - 1, "40465f"),
        ("old snapped outline cleared", right_x, top, None),
    )
    return stages, runs


def tiling_checks(screen: tuple[int, int], scale: int):
    def px(units):
        return (units * scale + 50) // 100

    width, height = screen
    taskbar = height - px(55)
    x, y = px(9), px(43) + px(9)
    work_width, work_height = width - 2 * x, taskbar - px(9) - y
    gap = px(8)
    left = (work_width - gap) // 2
    right = work_width - gap - left
    row = (work_height - gap) // 2
    next_x, next_y = x + left + gap, y + row + gap
    bottom = work_height - gap - row
    full = (x, y, work_width, work_height)
    display, settings, system = "Pantalla", "Configuración", "Información del sistema"

    if left >= px(360):
        pair = ((x, y, left, work_height), (next_x, y, right, work_height))
    elif row >= px(196):
        pair = ((x, y, work_width, row), (x, next_y, work_width, bottom))
    else:
        pair = (None, full)

    if left >= px(360) and row >= px(196) and bottom >= px(242):
        system_width = left if left >= px(576) else work_width
        triple = ((x, y, left, row), (next_x, y, right, row),
                  (x, next_y, system_width, bottom))
    elif (work_height - 2 * gap) // 3 >= px(242):
        usable = work_height - 2 * gap
        triple = tuple(
            (x, y + usable * i // 3 + gap * i, work_width,
             usable * (i + 1) // 3 - usable * i // 3)
            for i in range(3)
        )
    else:
        triple = (None, None, full)

    stages, runs = {}, {}
    button = width - px(16) - px(154) - px(12) - px(102)
    focus_pair = (full, None) if pair[0] is None else pair
    for stage, names, panels, focused in (
        ("tiling-three", (display, settings, system), triple, 2),
        ("tiling-two", (display, settings), pair, 1),
        ("tiling-focus", (display, settings), focus_pair, 0),
        ("tiling-return", (display, settings, system), triple, 2),
    ):
        samples = [("active mode outline", button + px(50), px(8), "9aa7fb")]
        labels = [centered_run("MOSAICO", px(11), button, px(102), px(8) + px(17),
                               ("9aa7fb", "2b2e40"))]
        for i, (name, panel) in enumerate(zip(names, panels)):
            if panel is None:
                continue
            left_x, top_y, panel_width, panel_height = panel
            color = "7279b2" if i == focused else "40465f"
            samples.extend([
                ("tile top border", left_x, top_y, color),
                ("tile right edge", left_x + panel_width - 1, top_y + px(45), color),
                ("tile bottom border", left_x + px(24), top_y + panel_height - 1, color),
                ("tile grip hidden", left_x + panel_width - px(12),
                 top_y + panel_height - px(3), "1b1e2d"),
            ])
            labels.append((name, (left_x + px(20), top_y + px(26)), px(15),
                           ("e9ebf7" if i == focused else "a9b0c8", "222637")))
        stages[stage], runs[stage] = tuple(samples), tuple(labels)

    system_width = min(px(780), width - 2 * px(24))
    system_height = min(px(590), taskbar - px(43) - 2 * px(10))
    float_x = min((width - system_width) // 2 + px(48), width - system_width - px(8))
    float_y = min(px(43) + (taskbar - px(43) - system_height) // 2 + px(48),
                  taskbar - system_height - px(10))
    stages["tiling-off"] = (
        ("floating mode outline", button + px(50), px(8), "40465f"),
        ("restored System Information outline", float_x, float_y, "7279b2"),
        ("restored System Information right edge", float_x + system_width - 1,
         float_y + px(45), "7279b2"),
    )
    runs["tiling-off"] = (
        centered_run("FLOTANTE", px(11), button, px(102), px(8) + px(17), ("a9b0c8", "222637")),
        (system, (float_x + px(20), float_y + px(26)), px(15), ("e9ebf7", "222637")),
    )
    return stages, runs


def overview_checks(width: int, work: int, scale: int):
    def px(units):
        return (units * scale + 50) // 100

    content = min(width - 2 * px(24), px(1100))
    left = (width - content) // 2
    column = (content - 2 * px(13)) // 3
    second = left + column + px(13)
    third = second + column + px(13)
    height = min(px(104), (work - px(80) - px(29) - 2 * px(9)) // 3)
    top = px(43) + px(80)
    base = top + px(55 if height >= px(82) else 18)
    size = px(15 if column >= px(212) else 11)
    stages, runs = {}, {}
    for selected, stage in enumerate(("overview-selected", "overview-opened")):
        first_fill = "313955" if selected == 0 else "252b42"
        second_fill = "313955" if selected == 1 else "252b42"
        stages[stage] = (
            ("first card border", left, top + px(20),
             "a5afff" if selected == 0 else "566082"),
            ("second card border", second, top + px(20),
             "a5afff" if selected == 1 else "566082"),
            ("empty third column", third + column // 2, top + height - 2, None),
        )
        runs[stage] = (
            ("Pantalla", (left + px(14), base), size, ("edf0fc", first_fill)),
            ("Configuración", (second + px(14), base), size, ("edf0fc", second_fill)),
            ("Minimizada", (second + px(14), base + px(16)), px(11), ("b5bed4", second_fill)),
        )
    return stages, runs


def verify_scanout(
    directory: Path,
    log: Path,
    wallpaper: Path | None,
    screen: tuple[int, int],
    expected_cpus: int,
    expected_memory: int,
    rtc_base: str,
    clock_rollover: bool,
) -> None:
    serial = log.read_text(encoding="utf-8")
    source = read_wallpaper(wallpaper, serial)
    fields = re.findall(
        r"^FRAMEBUFFER:(WIDTH|HEIGHT|BPP)=0x([0-9a-fA-F]+)$",
        serial,
        re.MULTILINE,
    )
    mode = {name: int(value, 16) for name, value in fields}
    if (
        len(fields) != 3
        or (mode.get("WIDTH"), mode.get("HEIGHT")) != screen
        or mode.get("BPP") not in (24, 32)
    ):
        raise ValueError("Unexpected framebuffer mode in the kernel log")

    chosen = re.findall(r"^DESKTOP:SCALE=0x([0-9a-fA-F]{16})$", serial, re.MULTILINE)
    if len(chosen) != 1 or int(chosen[0], 16) not in (100, 125, 150, 175, 200):
        raise ValueError("Missing valid desktop scale in the kernel log")
    scale = int(chosen[0], 16)

    def px(units):
        return (units * scale + 50) // 100

    width, height = screen
    window_width = width * 3 // 5
    x = (width - window_width) // 2
    top = px(43)
    taskbar = height - px(55)
    y = top + (taskbar - top - px(216)) // 2
    moved_x, moved_y = x + px(96), y - px(64)
    launcher_y = max(top, taskbar - px(262))
    start_x, start_y = px(16), taskbar + px(12)
    tile_x, tile_y = start_x + px(17), launcher_y + px(104)
    tile_width = (px(455) - 2 * px(17) - px(10)) // 2
    second_x = tile_x + tile_width + px(10)
    third_tile_y = tile_y + px(64) + px(10)
    search_bottom = launcher_y + px(48) + px(39) - 1
    shadow_x, shadow_y = moved_x + window_width + px(3), moved_y + px(50)
    close_x = moved_x + window_width - px(15)
    common = (
        ("menu bar", 0, 0, "171b29"),
        ("brand mark", px(18), px(14), "9aa7fb"),
        ("menu divider", width - 1, top - 1, "40465f"),
        ("desktop background", 0, height // 2, None),
        ("taskbar divider", width - 1, taskbar, "40465f"),
        ("taskbar", width - 1, height - 1, "171b29"),
    )
    stages = {
        "idle": (
            ("closed launcher", start_x, start_y, "222637"),
            ("center cursor", width // 2 + px(1), height // 2 + px(4), "e9ebf7"),
            ("empty window origin", x, y, None),
        ),
        "launcher": (
            ("launcher outline", start_x, launcher_y, "40465f"),
            ("launcher surface", start_x + 1, launcher_y + 1, "1b1e2d"),
            ("search focus", tile_x, search_bottom, "9aa7fb"),
            ("highlighted action", tile_x, tile_y, "9aa7fb"),
            ("second app tile", second_x, tile_y, "222637"),
            ("system app tile", tile_x, third_tile_y, "222637"),
            ("start control active", start_x, start_y, "40465f"),
        ),
        "opened": (
            ("window outline", x, y, "40465f"),
            ("window title surface", x + 2, y + 2, "222637"),
            ("window content", x + 2, y + px(45), "1b1e2d"),
            ("launcher dismissed", start_x, launcher_y, None),
        ),
        "moved": (
            ("old window erased", x, y, None),
            ("translated outline", moved_x, moved_y, "40465f"),
            ("translated title", moved_x + 2, moved_y + 2, "222637"),
            ("translated content", moved_x + 2, moved_y + px(45), "1b1e2d"),
            ("translated shadow", shadow_x, shadow_y, "26254c"),
            ("translated cursor", moved_x + px(165) + px(1), moved_y + px(15) + px(4), "e9ebf7"),
        ),
        "closed": (
            ("window erased", moved_x, moved_y, None),
            ("shadow erased", shadow_x, shadow_y, None),
            ("cursor remains", close_x + px(1), moved_y + px(20) + px(4), "e9ebf7"),
        ),
    }
    stages["pointer-launcher"] = stages["launcher"]
    stages["pointer-opened"] = stages["opened"]
    labels = {
        "launcher": (
            "Información del sistema", (tile_x + px(13), third_tile_y + px(26)),
            px(15), ("e9ebf7", "222637"),
        ),
        "idle": ("Lúmira", (px(44), px(27)), px(15), ("e9ebf7", "171b29")),
        "opened": (
            "Tamaño en píxeles", (x + px(24), y + px(83)), px(15), ("9aa7fb", "1b1e2d"),
        ),
        "moved": (
            f"{width} × {height}", (moved_x + px(24), moved_y + px(125)),
            px(32), ("e9ebf7", "1b1e2d"),
        ),
    }
    row_x, row_y = x + px(24), y + px(118)
    track_height = px(23)
    track_y = row_y + (px(64) - track_height) // 2 + track_height // 2
    track_x = x + window_width - px(24) - px(14) - px(40)
    left_knob = track_x + px(7)
    right_knob = track_x + px(40) - px(7)
    reduced = "DESKTOP:MOTION:REDUCED" in serial.split("DESKTOP:READY", 1)[0]
    for stage, enabled in (
        ("access-initial", reduced),
        ("access-keyboard", not reduced),
        ("access-pointer", reduced),
    ):
        stages[stage] = (
            ("focused control", row_x, row_y, "9aa7fb"),
            ("left switch pixel", left_knob, track_y, "9aa7fb" if enabled else "e9ebf7"),
            ("right switch pixel", right_knob, track_y, "e9ebf7" if enabled else "34384b"),
        )
    labels["access-initial"] = (
        "Configuración", (x + px(20), y + px(26)), px(15), ("e9ebf7", "222637"),
    )
    labels["access-keyboard"] = (
        "Reducir animaciones",
        (row_x + px(14), row_y + px(25)),
        px(15),
        ("e9ebf7", "222637"),
    )
    stages["search-accent"] = (
        ("focused field", tile_x, search_bottom, "9aa7fb"),
        ("filtered action", tile_x, tile_y, "9aa7fb"),
        ("second tile removed", second_x, tile_y, "1b1e2d"),
        ("third tile removed", tile_x, third_tile_y, "1b1e2d"),
    )
    stages["search-config"] = stages["search-accent"]
    stages["search-empty"] = (
        ("focused field", tile_x, search_bottom, "9aa7fb"),
        ("no first tile", tile_x, tile_y, "1b1e2d"),
        ("no second tile", second_x, tile_y, "1b1e2d"),
        ("no third tile", tile_x, third_tile_y, "1b1e2d"),
    )
    stages["search-keyboard"] = stages["opened"]
    stages["search-pointer"] = stages["opened"]
    labels["search-accent"] = (
        "Resolución",
        (tile_x + px(39), launcher_y + px(48) + px(25)),
        px(15),
        ("e9ebf7", "222637"),
    )
    labels["search-empty"] = (
        "No hay aplicaciones que coincidan.",
        (tile_x, launcher_y + px(132)),
        px(15),
        ("a9b0c8", "1b1e2d"),
    )
    labels["search-config"] = (
        "Configuración", (tile_x + px(13), tile_y + px(26)), px(15),
        ("e9ebf7", "222637"),
    )
    labels["search-keyboard"] = (
        "Pantalla", (x + px(20), y + px(26)), px(15), ("e9ebf7", "222637"),
    )
    labels["search-pointer"] = (
        "Configuración", (x + px(20), y + px(26)), px(15), ("e9ebf7", "222637"),
    )
    system_stages, system_labels = system_checks(
        serial, screen, mode, scale, expected_cpus, expected_memory,
    )
    stages.update(system_stages)
    runs = {stage: (label,) for stage, label in labels.items()}
    runs["system-info"] = system_labels
    workspace_stages = {
        "workspace-hidden": (
            2, (("parked window hidden", moved_x, moved_y, None),),
        ),
        "workspace-third": (3, (("empty third workspace", x, y, None),)),
        "workspace-restored": (
            1,
            (
                ("restored outline", moved_x, moved_y, "40465f"),
                ("restored title surface", moved_x + 2, moved_y + 2, "222637"),
            ),
        ),
        "workspace-second": (2, stages["opened"]),
    }
    runs["workspace-restored"] = (labels["moved"],)
    runs["workspace-second"] = (labels["search-pointer"],)
    for stage, (active, samples) in workspace_stages.items():
        stages[stage] = (*samples, *workspace_samples(active, scale))
        runs[stage] = (*runs.get(stage, ()), workspace_label(active, scale))
    window_stages, window_labels = window_stack_checks(x, y, window_width, taskbar, scale)
    stages.update(window_stages)
    runs.update(window_labels)
    overview_stages, overview_runs = overview_checks(width, taskbar - top, scale)
    stages.update(overview_stages)
    runs.update(overview_runs)
    stages["overview-activated"] = window_stages["windows-unminimized"]
    runs["overview-activated"] = window_labels["windows-unminimized"]
    resize_samples, resize_labels = resize_checks(x, y, window_width, taskbar, scale)
    for stage in ("window-resized", "window-resize-restored"):
        stages[stage] = resize_samples
        runs[stage] = resize_labels
    maximized_samples, maximized_labels = maximize_checks(
        width, top, taskbar, scale,
    )
    for stage in ("window-maximized", "window-maximized-restored"):
        stages[stage] = maximized_samples
        runs[stage] = maximized_labels
    margin = px(9)
    stages["window-floating"] = (
        *resize_samples, ("maximized outline cleared", margin, top + margin, None),
    )
    runs["window-floating"] = resize_labels
    snap_stages, snap_runs = snap_checks(screen, scale, window_width + px(40), source)
    stages.update(snap_stages)
    runs.update(snap_runs)
    stages["snap-top"] = maximized_samples
    runs["snap-top"] = maximized_labels
    tile_stages, tile_runs = tiling_checks(screen, scale)
    stages.update(tile_stages)
    runs.update(tile_runs)
    stages["idle"] += workspace_samples(1, scale)
    runs["idle"] += (workspace_label(1, scale),)
    count = 0
    text_pixels = 0
    for stage, samples in stages.items():
        pixels = read_capture(directory / f"{stage}.ppm", screen)
        # A drag to x=0 can put the cursor or the floating panel on the usual
        # background probe. The snap stages define their own background probes.
        fixed = (sample for sample in common
                 if stage not in snap_stages or sample[0] != "desktop background")
        for label, column, row, expected in (*fixed, *samples):
            if expected is None:
                expected = background_pixel(source, screen, column, row)
                if stage in overview_stages:
                    expected = overview_shade(expected)
            start = (row * width + column) * 3
            observed = pixels[start : start + 3].hex()
            if observed != expected:
                raise ValueError(
                    f"{stage}, {label} at ({column}, {row}): "
                    f"expected #{expected}, got #{observed}"
                )
            count += 1
        for label in runs.get(stage, ()):
            text_pixels += verify_label(pixels, width, *label)

    verify_calendar(directory, screen, scale, source, rtc_base, clock_rollover)
    text_count = sum(len(entries) for entries in runs.values())
    print(
        f"Desktop verified: {width}x{height}, {mode['BPP']} bpp, "
        f"{len(stages)} stages, {count} pixels, "
        f"{text_count} UTF-8 labels ({text_pixels} mask pixels), {scale}% scale"
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("log", type=Path)
    parser.add_argument("--wallpaper", type=Path)
    parser.add_argument("--cpus", type=int, default=1)
    parser.add_argument("--memory-mib", type=int, default=256)
    parser.add_argument("--rtc-base", required=True)
    parser.add_argument("--clock-rollover", action="store_true")
    parser.add_argument(
        "--resolution", choices=("1024x768", "1600x900"), default="1024x768",
    )
    args = parser.parse_args()
    try:
        width, height = map(int, args.resolution.split("x"))
        screen = (width, height)
        verify_scanout(
            args.directory, args.log, args.wallpaper, screen,
            args.cpus, args.memory_mib, args.rtc_base, args.clock_rollover,
        )
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
