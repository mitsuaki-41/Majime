"""Check 480-wide PPSSPP screenshots in Dark, except for the Majime true-color sample."""
import argparse
from datetime import date, datetime, timedelta
from pathlib import Path

from PIL import Image, ImageChops


ROW_TOPS = (45, 76, 107, 138, 169, 200)
ROW_HEIGHT = 26
GAP = 5
SETTINGS_BOTTOM = ROW_TOPS[4] + ROW_HEIGHT
RATING_TOP = 240 - GAP - ROW_HEIGHT
COUNT_CENTERS = (349, 393, 437)


def footer_accent(rgb):
    # The separator is present with either debug setting.
    panel = rgb.getpixel((0, 255))
    return next(rgb.getpixel((100, y)) for y in (240, 239) if rgb.getpixel((100, y)) != panel
                and rgb.getpixel((100, y)) != rgb.getpixel((0, 100)))


def check_icon(rgb, name, left):
    """Compare a native-size footer icon to its source alpha in any theme."""
    source = Path(__file__).resolve().parents[1] / "assets" / "icons" / f"{name}.png"
    with Image.open(source) as png:
        alpha = png.convert("RGBA").getchannel("A")
    background = rgb.getpixel((0, 255))
    accent = footer_accent(rgb)
    center = 256 if rgb.getpixel((100, 240)) == accent else 255
    top = center - alpha.height // 2
    for y in range(alpha.height):
        for x in range(alpha.width):
            opacity = alpha.getpixel((x, y)) / 255
            actual = rgb.getpixel((left + x, top + y))
            if opacity == 0 or opacity == 1:
                assert actual == (background if opacity == 0 else accent), (name, x, y, actual)
                continue
            for bg, fg, value in zip(background, accent, actual):
                expected = bg + (fg - bg) * opacity
                assert abs(value - expected) <= 2, (name, x, y, actual)


def check_about(path):
    with Image.open(path) as frame:
        rgb = frame.convert("RGB")
    with Image.open(Path(__file__).resolve().parents[1] / "assets/icons/about.png") as logo:
        source = logo.convert("RGBA")
    # Center the logo and four 16 px text lines together between the bars.
    top = (272 - source.height - GAP - 4 * 16) // 2
    left = (480 - source.width) // 2
    panel = rgb.getpixel((0, 255))
    r, g, b = panel
    dark = 299 * r + 587 * g + 114 * b < 128000
    black, white = (43, 43, 43), (245, 245, 245)
    yellow = (241, 201, 70)
    expected = {
        black: white if dark else black,
        white: black if dark else white,
        (68, 129, 194): footer_accent(rgb),
        yellow: (195, 65, 65) if dark else yellow,
    }
    seen = set()
    for y in range(source.height):
        for x in range(source.width):
            pixel = source.getpixel((x, y))
            actual = rgb.getpixel((left + x, top + y))
            if pixel[3] == 0:
                assert actual == panel, (x, y, actual)
            elif pixel[3] == 255 and pixel[:3] in expected:
                seen.add(pixel[:3])
                assert actual == expected[pixel[:3]], (x, y, pixel, actual)
    assert seen == set(expected), "About logo is missing a source color"
    check_icon(rgb, "cross", 14)


def check_footer(rgb):
    strip = rgb.crop((0, 244, 480, 268)).getchannel("G")
    visible = strip.point(lambda g: 255 if g > 105 else 0)
    left = visible.crop((0, 0, 25, 24)).getbbox()[0]
    move_end = 25 + visible.crop((25, 0, 70, 24)).getbbox()[2]
    circle = 70 + visible.crop((70, 0, 92, 24)).getbbox()[0]
    assert abs(circle - move_end - left) <= 1, "inconsistent footer spacing"
    check_icon(rgb, "vertical", left)
    check_icon(rgb, "circle", circle)

    if not visible.crop((350, 0, 480, 24)).getbbox():
        return
    # Exclude the rounded corners when measuring the dark SELECT lettering.
    x, y, right, bottom = visible.crop((350, 0, 433, 24)).getbbox()
    assert x + 350 == 372, "SELECT button moved"
    inner = strip.crop((350 + x + 4, y + 2, 350 + right - 4, bottom - 2))
    l, t, r, b = inner.point(lambda g: 255 if g < 220 else 0).getbbox()
    assert abs(l + r - inner.width) <= 1 and abs(t + b - inner.height) <= 1, "off-center SELECT"


def check_rows(rgb, path, x, tops, selected, start=32):
    accent = footer_accent(rgb)
    dy = 0 if rgb.getpixel((100, 240)) == accent else -1
    bg = rgb.getpixel((0, 100))
    for y in range(start, 240):
        row = next((i for i, top in enumerate(tops) if top <= y < top + ROW_HEIGHT), None)
        fill = rgb.getpixel((x, y + dy))
        assert (fill != bg) == (row is not None), (path, y, "row spacing")
        assert (fill == accent) == (row == selected), (path, y, "selection")
    return dy


def check_decks(paths):
    """One deck and a full page, each with the first deck selected."""
    for path, tops in zip(paths, [(123,), ROW_TOPS]):
        with Image.open(path) as frame:
            rgb = frame.convert("RGB")
        dy = check_rows(rgb, path, 310, tops, 0)
        for center in COUNT_CENTERS:
            title = rgb.crop((center - 21, 5 + dy, center + 21, 28 + dy)).getchannel("G")
            left, _, right, _ = title.point(lambda g: 255 if g > 105 else 0).getbbox()
            assert abs(left + right - title.width) <= 2, (path, center, "column heading")
            for i, top in enumerate(tops):
                y = top + dy
                value = rgb.crop((center - 21, y, center + 21, y + ROW_HEIGHT)).getchannel("G")
                mask = value.point(lambda g: 255 if (g < 105) == (i == 0) else 0)
                left, _, right, _ = mask.getbbox()
                assert abs(left + right - value.width) <= 2, (path, center, "count alignment")


def check_setting_tips(paths):
    """One shared line box for all five settings, regardless of descenders."""
    for selected, path in enumerate(paths):
        with Image.open(path) as frame:
            rgb = frame.convert("RGB")
        dy = check_rows(rgb, path, 456, ROW_TOPS[:5], selected)
        tip = rgb.crop((28, SETTINGS_BOTTOM + dy, 450, 240 + dy)).getchannel("G")
        _, top, _, bottom = tip.point(lambda g: 255 if g > 105 else 0).getbbox()
        assert top == 16 and bottom <= 30, (path, "tip moved outside its shared line box")


def check_debug(paths):
    tips = []
    for enabled, path in enumerate(paths):
        with Image.open(path) as frame:
            rgb = frame.convert("RGB")
        accent = footer_accent(rgb)
        dy = 0 if rgb.getpixel((100, 240)) == accent else -1
        assert rgb.getpixel((310, ROW_TOPS[3] + 13 + dy)) == accent, "Debug mode must be above About"
        check_icon(rgb, "right" if enabled else "left", 73)
        area = rgb.crop((350, 244, 480, 268))
        if enabled:
            assert rgb.getpixel((380, 249)) == accent, "SELECT missing"
        else:
            assert len(area.getcolors()) == 1, "unexpected SELECT or Log"
        tip = rgb.crop((28, SETTINGS_BOTTOM + dy, 450, 240 + dy)).getchannel("G")
        _, top, _, bottom = tip.point(lambda g: 255 if g > 105 else 0).getbbox()
        assert abs(top - (tip.height - bottom)) <= 1, "uneven tip margins"
        tips.append(tip.tobytes())
    assert tips[0] == tips[1], "Debug mode tip changed with the setting"


def check_logs(path):
    """A full page with at least one more entry available above it."""
    with Image.open(path) as frame:
        rgb = frame.convert("RGB")
    accent = footer_accent(rgb)
    dy = 0 if rgb.getpixel((100, 240)) == accent else -1
    assert rgb.getpixel((100, 58 + dy)) == accent, "missing resource divider"
    bg = rgb.getpixel((475, 100))
    track = [y for y in range(59, 240) if rgb.getpixel((469, y + dy)) != bg]
    assert track == list(range(67, 232)), "expected 8 px above and below the log rows"
    # Timestamps all start at the same x and have no descenders.
    ink = rgb.crop((16, 59 + dy, 67, 240 + dy)).getchannel("G")
    lines = [ink.crop((0, y, ink.width, y + 1)).getextrema()[1] > 105 for y in range(ink.height)]
    starts = [i for i, on in enumerate(lines) if on and (not i or not lines[i - 1])]
    assert len(starts) == 11 and all(b - a == 15 for a, b in zip(starts, starts[1:])), starts
    assert not any(lines[:8] + lines[-8:]), "timestamp outside log area"


def check_detail(path, row, direction):
    """Check the count header, deck name, the selected setting and its footer."""
    with Image.open(path) as frame:
        rgb = frame.convert("RGB")
    accent = footer_accent(rgb)
    columns = [any(rgb.getpixel((x, y)) == accent for y in range(245, 268))
               for x in range(360)]
    starts = [x for x, on in enumerate(columns) if on and (not x or not columns[x - 1])]
    assert len(starts) == 3, (path, starts)
    check_icon(rgb, direction, starts[1])

    dy = 0 if rgb.getpixel((100, 240)) == accent else -1
    check_count_header(rgb, path)
    name = rgb.crop((28, 78 + dy, 452, 94 + dy))
    assert name.getchannel("G").getextrema()[1] > 130, (path, "missing deck name")
    assert accent not in rgb.crop((28, 40 + dy, 452, 100 + dy)).getdata(), (path, "duplicate counts")
    check_rows(rgb, path, 280, ROW_TOPS[3:], row, start=ROW_TOPS[2])
    top = ROW_TOPS[row + 3] + dy
    title = rgb.crop((28, top, 315, top + ROW_HEIGHT))
    value = rgb.crop((329, top, 452, top + ROW_HEIGHT))
    assert value.getchannel("G").getextrema()[0] < 100, (path, "missing On/Off")
    return title.tobytes(), value.tobytes()


def check_toggle(paths, row, enable, disable):
    off, on = paths
    off_title, off_value = check_detail(off, row, enable)
    on_title, on_value = check_detail(on, row, disable)
    assert off_title == on_title, (paths, "setting name changed")
    assert off_value != on_value, (paths, "setting value did not change")


def check_pause(paths):
    """The expanded parent has the longest footer, especially with debug enabled."""
    for path, back in zip(paths, (289, 306)):
        with Image.open(path) as frame:
            rgb = frame.convert("RGB")
        check_icon(rgb, "circle", 157)
        check_icon(rgb, "square", 222)
        check_icon(rgb, "cross", back)
        assert len(rgb.crop((358, 245, 372, 268)).getcolors()) == 1, (path, "SELECT gap")


def check_pause_notice(paths):
    """Compare the visible and hidden frames when pausing a parent with a paused child."""
    with Image.open(paths[0]) as visible, Image.open(paths[1]) as hidden:
        blink = ImageChops.difference(visible.convert("RGB"), hidden.convert("RGB"))
    bounds = blink.crop((0, 0, 480, 31)).getbbox()
    assert bounds, (paths, "missing pause notice")
    left, _, right, _ = bounds
    # The full "Check paused subdecks or storage" spans 206 pixels at native size.
    assert right - left == 206, (paths, "clipped pause notice", bounds)
    assert left >= 60 + GAP and right <= 322 - GAP, (paths, "header spacing", bounds)


def check_count_header(rgb, path, maximum=False):
    """Check accent counts and text-colored plus signs in Dark deck and study headers."""
    accent = footer_accent(rgb)
    dy = 0 if rgb.getpixel((100, 240)) == accent else -1
    bg = rgb.getpixel((0, 10))
    ink = {x for x in range(322, 480) if any(
        rgb.getpixel((x, y + dy)) != bg for y in range(4, 28))}
    text = max(rgb.crop((16, 4 + dy, 80, 28 + dy)).getdata())  # Majime title
    for x in (371, 415):
        plus = {i for i in ink if x - 7 <= i < x + 6}
        assert plus == set(range(x - 4, x + 3)), (path, x, "plus sign or margin")
        assert rgb.getpixel((x, 17 + dy)) == text != accent, (path, x, "separator color")
        ink -= plus
    for x in COUNT_CENTERS:
        count = {i for i in ink if x - 16 <= i < x + 16}
        assert count and abs(min(count) + max(count) - 2 * x) <= 2, (path, x, "count alignment")
        if maximum:
            assert (min(count), max(count)) == (x - 16, x + 14), (path, x, "999+ bounds")
            assert rgb.getpixel((x + 12, 17 + dy)) == accent, (path, x, "999+ suffix color")
        ink -= count
    assert not ink, (path, "unexpected pixels between counts", ink)


def check_truecolor(path):
    """Check the #4481C2 Study button in the Majime theme."""
    with Image.open(path) as frame:
        top = ROW_TOPS[3] + 5
        fill = frame.convert("RGB").crop((220, top, 228, top + 8))
    assert fill.getcolors() == [(64, (68, 129, 194))], (path, "accent must be solid #4481C2")


def check_card_lines(path, rows, bottom, first_action):
    """Use a long card with the same Latin prefix on every line in Dark."""
    with Image.open(path) as frame:
        rgb = frame.convert("RGB")
        check_count_header(rgb, path)
        green = rgb.getchannel("G")
        # The scrollbar track stays visible even at the end of a long face.
        scrollbar = rgb.getpixel((469, 100)) != rgb.getpixel((475, 100))
        check_icon(rgb, "vertical" if scrollbar else first_action, 14)
        dy = 0 if rgb.getpixel((100, 240)) == footer_accent(rgb) else -1
        bg = rgb.getpixel((0, 100))
        if scrollbar:
            track = [y for y in range(32, 240) if rgb.getpixel((469, y + dy)) != bg]
            assert track == list(range(37, bottom)), (path, "card viewport")
        if first_action == "horizontal":
            for x in (70, 183, 296, 409):
                for y in range(bottom, 240):
                    inside = RATING_TOP <= y < RATING_TOP + ROW_HEIGHT
                    assert (rgb.getpixel((x, y + dy)) != bg) == inside, (path, y, "rating height")
            for end in (124, 237, 350):
                for x in range(end - 1, end + GAP + 1):
                    gap = end <= x < end + GAP
                    assert (rgb.getpixel((x, RATING_TOP + 13 + dy)) == bg) == gap, (path, x, "rating gap")
        ink = [any(green.getpixel((x, y)) > 105 for x in range(20, 50))
               for y in range(36, bottom)]
    starts = [i for i, on in enumerate(ink) if on and (not i or not ink[i - 1])]
    assert len(starts) == rows, (path, starts)
    assert all(b - a == 16 for a, b in zip(starts, starts[1:])), (path, starts)


def check_home(path, selected, today):
    with Image.open(path) as frame:
        assert frame.size in ((480, 270), (480, 272), (512, 272))
        rgb = frame.convert("RGB")
        # Native GU coordinates may differ by one row between GPU backends.
        for row, top in enumerate(ROW_TOPS[:2]):
            y = top + ROW_HEIGHT // 2
            red, green, blue = rgb.getpixel((210, y))
            if row == selected:
                assert green > 210 and blue > 160 and red < 150, "missing highlight"
            else:
                assert green < 80 and blue < 100, "stale highlight"
            ink = rgb.crop((26, y - 10, 108, y + 12)).getchannel("G").getextrema()
            assert ink[1] - ink[0] > 110, "low-contrast label"
        # Start and Settings have the same leading S, despite the descender in Settings.
        background = rgb.getpixel((190, 35))
        positions = []
        for top in ROW_TOPS[:2]:
            gap = [rgb.getpixel((190, y)) == background for y in range(top + 24, top + 32)]
            assert sum(gap) == GAP and all(gap[2:6]), "uneven row spacing"
            fill = rgb.getpixel((190, top + 13))[1]
            positions.append([y for y in range(3, 23) if any(
                abs(rgb.getpixel((x, top + y))[1] - fill) > 65 for x in range(28, 35))])
        assert positions[0] and positions[0] == positions[1], "text baseline drift"
        heading = rgb.crop((150, 110, 238, 131)).getchannel("G")
        assert heading.getextrema()[1] > 130, "missing inline daily total"
        assert rgb.crop((340, 110, 441, 131)).getchannel("G").getextrema()[1] < 90, "old Today label"
        start = date(today.year, 1, 1)
        days = (date(today.year + 1, 1, 1) - start).days
        first = start.isoweekday() % 7  # Sunday at the top, Saturday at the bottom.
        weeks = (first + days + 6) // 7
        left = (480 - (weeks * 8 - 2)) // 2
        panel = rgb.getpixel((22, 165))
        accent = rgb.getpixel((210, ROW_TOPS[selected] + 13))
        top = 152 if rgb.getpixel((100, 31)) == accent else 151
        for i in range(weeks * 7):
            x = left + i // 7 * 8
            y = top + i % 7 * 8
            day = i - first
            filled = rgb.getpixel((x + 3, y + 3)) != panel
            assert filled == (0 <= day < days), f"calendar day {day}"
            marked = rgb.getpixel((x - 1, y + 3)) == accent
            assert marked == (day == (today - start).days), f"today at {day}"
            if filled:
                background = accent if marked else panel
                for dx, dy in ((-1, 3), (6, 3), (3, -1), (3, 6)):
                    assert rgb.getpixel((x + dx, y + dy)) == background, "calendar cell exceeds 6px"
                assert all(rgb.getpixel((x + dx, y + dy)) != panel
                           for dx in range(6) for dy in range(6)), "incomplete square"
        for y in (31, 240):
            assert accent in (rgb.getpixel((100, y - 1)), rgb.getpixel((100, y)))
        assert rgb.crop((215, 249, 273, 268)).getchannel("G").getextrema()[1] < 90, "X Exit visible"
        check_footer(rgb)
        return rgb.tobytes()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("start", type=Path)
    parser.add_argument("settings", type=Path)
    parser.add_argument("back_from_decks", type=Path)
    parser.add_argument("--decks", nargs=2, type=Path, metavar=("SINGLE", "FULL"),
                        help="One deck and a full list, first deck selected")
    parser.add_argument("--tips", nargs=5, type=Path, metavar="PNG",
                        help="Settings with each item selected in order from Target retention to About")
    parser.add_argument("--about", type=Path, help="About screen in any theme")
    parser.add_argument("--logs", type=Path, help="Log viewer with more than 11 entries")
    parser.add_argument("--debug", nargs=2, type=Path, metavar=("OFF", "ON"),
                        help="Settings with Debug mode selected in both states")
    parser.add_argument("--shuffle", nargs=2, type=Path, metavar=("OFF", "ON"),
                        help="Deck details with Randomize card order selected in both states")
    parser.add_argument("--pause", nargs=2, type=Path, metavar=("ACTIVE", "PAUSED"),
                        help="Deck list with an expanded parent selected before and after pressing Square")
    parser.add_argument("--pause-notice", nargs=2, type=Path, metavar=("VISIBLE", "HIDDEN"),
                        help="Blinking warning after trying to pause a parent with a paused child")
    parser.add_argument("--truecolor", type=Path, help="Majime theme deck details with Study selected")
    parser.add_argument("--max-counts", type=Path, help="Study header with three simulated 999+ counts")
    parser.add_argument("--study", nargs=2, type=Path, metavar=("FRONT", "BACK"),
                        help="Screenshots with at least 12 lines on the front and 10 on the back")
    parser.add_argument("--date", type=date.fromisoformat,
                        default=(datetime.now() - timedelta(hours=4)).date())
    args = parser.parse_args()
    initial = check_home(args.start, 0, args.date)
    check_home(args.settings, 1, args.date)
    assert initial == check_home(args.back_from_decks, 0, args.date)
    if args.decks:
        check_decks(args.decks)
    if args.tips:
        check_setting_tips(args.tips)
    if args.about:
        check_about(args.about)
    if args.logs:
        check_logs(args.logs)
    if args.debug:
        check_debug(args.debug)
    if args.shuffle:
        check_toggle(args.shuffle, 2, "right", "left")
    if args.pause:
        check_pause(args.pause)
    if args.pause_notice:
        check_pause_notice(args.pause_notice)
    if args.truecolor:
        check_truecolor(args.truecolor)
    if args.max_counts:
        with Image.open(args.max_counts) as frame:
            check_count_header(frame.convert("RGB"), args.max_counts, maximum=True)
    if args.study:
        check_card_lines(args.study[0], 12, 235, "circle")
        check_card_lines(args.study[1], 10, RATING_TOP - GAP, "horizontal")
