#!/usr/bin/env python3
"""Build the latency test report PDF from the captured measurement logs.

Run from the project root:
  uv run --with matplotlib --with reportlab report/make_report.py
"""
import math
import statistics as st
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib import font_manager
from matplotlib import patheffects
from matplotlib.patches import PathPatch
from matplotlib.path import Path as MPath
from reportlab.lib import colors
from reportlab.lib.enums import TA_LEFT
from reportlab.lib.pagesizes import A4
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.units import mm
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import (Image, KeepTogether, PageBreak, Paragraph,
                                SimpleDocTemplate, Spacer, Table, TableStyle)

HERE = Path(__file__).resolve().parent
DATA = HERE / "data"
OUT = HERE / "latency-test-report.pdf"
FIG_DIR = HERE / "figures"
FIG_DIR.mkdir(exist_ok=True)

SYSTEM = "Tinker Glass analog mod"  # system under test
TEST_DATE = "18 December 2026"
OFFSET_US = 51  # stored sensor offset used for this measurement

# ---- palette (light surface) ---------------------------------------------
BLUE = "#257de0"
INK = "#191919"
INK2 = "#666666"
GRID = "#e7e7e7"
AXIS = "#c2c2c2"

FONT_DIR = Path("/System/Library/Fonts/Supplemental")
for name, file in [("Arial", "Arial.ttf"), ("Arial-Bold", "Arial Bold.ttf"),
                   ("Arial-Italic", "Arial Italic.ttf")]:
    pdfmetrics.registerFont(TTFont(name, str(FONT_DIR / file)))
    font_manager.fontManager.addfont(str(FONT_DIR / file))
pdfmetrics.registerFontFamily("Arial", normal="Arial", bold="Arial-Bold",
                              italic="Arial-Italic", boldItalic="Arial-Bold")
plt.rcParams["font.family"] = "Arial"


# ---- data ------------------------------------------------------------------
def read_ok_raw(path):
    """Raw latencies in microseconds of the trials marked ok, in trial order."""
    vals, total = [], 0
    for line in path.read_text().splitlines():
        if not line or line.startswith("#") or not line[0].isdigit():
            continue
        parts = line.split(",")
        total += 1
        if parts[-1] == "ok":
            vals.append(int(parts[1]))
    return vals, total


def percentile(sorted_vals, p):
    pos = p * (len(sorted_vals) - 1)
    i = int(pos)
    if i + 1 >= len(sorted_vals):
        return sorted_vals[-1]
    return sorted_vals[i] + (pos - i) * (sorted_vals[i + 1] - sorted_vals[i])


raw, n_trials = read_ok_raw(DATA / "measurement_2026-12-18.txt")
lat = [(r - OFFSET_US) / 1000 for r in raw]  # offset-corrected, ms, trial order
srt = sorted(lat)
n = len(lat)
S = dict(
    n=n, misses=n_trials - n, min=srt[0], max=srt[-1], mean=st.mean(lat),
    median=st.median(lat), p95=percentile(srt, 0.95), sd=st.stdev(lat),
)
S["range"] = S["max"] - S["min"]
S["mid"] = (S["max"] + S["min"]) / 2
_m = S["mean"]
S["autocorr"] = (sum((lat[i] - _m) * (lat[i + 1] - _m) for i in range(n - 1))
                 / sum((x - _m) ** 2 for x in lat))
S["T_range"] = S["range"] * (n + 1) / (n - 1)   # frame interval from the spread
S["T_sd"] = S["sd"] * math.sqrt(12)             # frame interval from the std dev
S["sd_uniform"] = S["T_range"] / math.sqrt(12)  # sd a pure uniform of that width has


def cal_stats(path):
    vals, total = read_ok_raw(path)
    s = sorted(vals)
    return dict(n=len(vals), total=total, min=s[0], p05=percentile(s, 0.05),
                median=st.median(vals), p95=percentile(s, 0.95), max=s[-1])


CAL = [cal_stats(DATA / "calibration_run1.txt"), cal_stats(DATA / "calibration_run2.txt")]


# ---- figures ---------------------------------------------------------------
def base_axes(ax):
    for side in ("top", "right", "left"):
        ax.spines[side].set_visible(False)
    ax.spines["bottom"].set_color(AXIS)
    ax.spines["bottom"].set_linewidth(0.8)
    ax.tick_params(colors=INK2, length=0, labelsize=8)
    ax.yaxis.grid(True, color=GRID, linewidth=0.6)
    ax.set_axisbelow(True)


def fig_points(path):
    fig, ax = plt.subplots(figsize=(174 / 25.4, 84 / 25.4), dpi=300)
    fig.subplots_adjust(left=0.065, right=0.835, top=0.96, bottom=0.14)
    base_axes(ax)
    x = range(1, n + 1)

    ax.axhspan(S["min"], S["max"], color=BLUE, alpha=0.07, linewidth=0)
    ax.axhline(S["median"], color=INK2, linewidth=1.3, dashes=(6, 4), zorder=2)
    ax.axhline(S["mean"], color=INK, linewidth=1.0, dashes=(1.5, 3), zorder=2)
    ax.scatter(x, lat, s=34, color=BLUE, edgecolor="white", linewidth=1.1, zorder=3)

    ax.set_xlim(0, n + 1)
    ax.set_ylim(8, 18)
    ax.set_yticks(range(8, 19, 2))
    ax.set_xticks([1, 20, 40, 60, 80, 100])
    ax.set_xlabel("Trial number", color=INK2, fontsize=8.5, labelpad=5)
    ax.set_ylabel("Latency (ms)", color=INK2, fontsize=8.5, labelpad=5)

    def label(y, text, dy=0.0, bold=False):
        ax.annotate(text, xy=(1.012, y + dy), xycoords=("axes fraction", "data"),
                    fontsize=8.5, color=INK, va="center", ha="left",
                    fontweight="bold" if bold else "normal", annotation_clip=False)

    label(S["max"], f"Max {S['max']:.2f} ms")
    label(S["median"], f"Median {S['median']:.2f} ms", dy=0.42, bold=True)
    label(S["mean"], f"Mean {S['mean']:.2f} ms", dy=-0.42, bold=True)
    label(S["min"], f"Min {S['min']:.2f} ms")
    fig.savefig(path)
    plt.close(fig)


def rounded_top_bar(ax, x0, width, height, r_px):
    inv = ax.transData.inverted()
    rx = abs(inv.transform((r_px, 0))[0] - inv.transform((0, 0))[0])
    ry = abs(inv.transform((0, r_px))[1] - inv.transform((0, 0))[1])
    ry = min(ry, height)
    x1 = x0 + width
    verts = [(x0, 0), (x0, height - ry), (x0, height), (x0 + rx, height),
             (x1 - rx, height), (x1, height), (x1, height - ry), (x1, 0), (x0, 0)]
    codes = [MPath.MOVETO, MPath.LINETO, MPath.CURVE3, MPath.CURVE3, MPath.LINETO,
             MPath.CURVE3, MPath.CURVE3, MPath.LINETO, MPath.CLOSEPOLY]
    ax.add_patch(PathPatch(MPath(verts, codes), facecolor=BLUE, edgecolor="none", zorder=3))


def fig_distribution(path):
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(174 / 25.4, 70 / 25.4), dpi=300)
    fig.subplots_adjust(left=0.065, right=0.975, top=0.87, bottom=0.17, wspace=0.26)

    # Left: 1 ms histogram
    base_axes(ax1)
    lo, hi = math.floor(S["min"]), math.floor(S["max"]) + 1
    counts = [sum(1 for v in lat if b <= v < b + 1) for b in range(lo, hi)]
    ax1.set_xlim(lo - 0.4, hi + 0.4)
    ax1.set_ylim(0, max(counts) * 1.36)
    fig.canvas.draw()
    for b, c in zip(range(lo, hi), counts):
        rounded_top_bar(ax1, b + 0.11, 0.78, c, r_px=fig.dpi * 4 / 96)
        ax1.text(b + 0.5, c + max(counts) * 0.025, str(c), ha="center", va="bottom",
                 fontsize=8, color=INK, zorder=6,
                 path_effects=[patheffects.withStroke(linewidth=2.5, foreground="white")])
    ax1.axvline(S["median"], color=INK2, linewidth=1.3, dashes=(6, 4), zorder=4)
    ax1.text(S["median"] + 0.18, max(counts) * 1.33,
             f"Median {S['median']:.2f} ms\nMean {S['mean']:.2f} ms",
             fontsize=8, color=INK, va="top", ha="left", linespacing=1.35)
    ax1.set_xticks(range(lo, hi + 1))
    ax1.set_yticks(range(0, max(counts) + 6, 5))
    ax1.set_xlabel("Latency (ms), 1 ms buckets", color=INK2, fontsize=8.5, labelpad=5)
    ax1.set_ylabel("Number of trials", color=INK2, fontsize=8.5, labelpad=5)
    ax1.set_title("How often each latency occurred", fontsize=9, color=INK, loc="left", pad=8)

    # Right: sorted values against the uniform one-frame model
    base_axes(ax2)
    pct = [100 * (i + 0.5) / n for i in range(n)]
    ax2.plot([0, 100], [S["min"], S["max"]], color=INK2, linewidth=1.3, dashes=(6, 4), zorder=2)
    ax2.scatter(pct, srt, s=14, color=BLUE, edgecolor="white", linewidth=0.5, zorder=3)
    ax2.set_xlim(0, 100)
    ax2.set_ylim(8, 18)
    ax2.set_yticks(range(8, 19, 2))
    ax2.set_xticks([0, 25, 50, 75, 100])
    ax2.set_xlabel("Share of trials at or below this latency (%)", color=INK2, fontsize=8.5,
                   labelpad=5)
    ax2.set_ylabel("Latency (ms)", color=INK2, fontsize=8.5, labelpad=5)
    ax2.set_title("Sorted trials against an even spread", fontsize=9, color=INK, loc="left",
                  pad=8)
    ax2.annotate("Even spread from min to max", xy=(30, S["min"] + 0.30 * S["range"]),
                 xytext=(40, 9.3), fontsize=8, color=INK, ha="left", va="center",
                 arrowprops=dict(arrowstyle="-", color=INK2, linewidth=0.6))
    fig.savefig(path)
    plt.close(fig)


fig_points(FIG_DIR / "trials.png")
fig_distribution(FIG_DIR / "distribution.png")

# ---- PDF -------------------------------------------------------------------
body = ParagraphStyle("body", fontName="Arial", fontSize=9.5, leading=13.5, textColor=INK,
                      alignment=TA_LEFT, spaceAfter=5)
small = ParagraphStyle("small", parent=body, fontSize=8.3, leading=11.5, textColor=INK2)
h1 = ParagraphStyle("h1", parent=body, fontName="Arial-Bold", fontSize=19, leading=23,
                    spaceAfter=2)
h2 = ParagraphStyle("h2", parent=body, fontName="Arial-Bold", fontSize=12, leading=15,
                    spaceBefore=11, spaceAfter=5)
bullet = ParagraphStyle("bullet", parent=body, leftIndent=11, bulletIndent=0, spaceAfter=3)
cell = ParagraphStyle("cell", parent=body, fontSize=8.8, leading=11.5, spaceAfter=0)
cell_b = ParagraphStyle("cell_b", parent=cell, fontName="Arial-Bold")
tile_label = ParagraphStyle("tile_label", parent=body, fontSize=8.3, leading=10.5,
                            textColor=INK2, spaceAfter=1)
tile_value = ParagraphStyle("tile_value", parent=body, fontName="Arial-Bold", fontSize=17,
                            leading=20, spaceAfter=0)

PAGE_W = A4[0] - 36 * mm
HAIR = colors.HexColor(GRID)


def P(text, style=body):
    return Paragraph(text, style)


def B(text):
    return Paragraph(text, bullet, bulletText="\u2022")


def grid_table(rows, col_widths, header=True):
    data = [[P(c, cell_b if (header and r == 0) else cell) for c in row]
            for r, row in enumerate(rows)]
    t = Table(data, colWidths=col_widths, hAlign="LEFT")
    style = [
        ("VALIGN", (0, 0), (-1, -1), "MIDDLE"),
        ("LINEBELOW", (0, 0), (-1, -1), 0.5, HAIR),
        ("TOPPADDING", (0, 0), (-1, -1), 3.5),
        ("BOTTOMPADDING", (0, 0), (-1, -1), 3.5),
        ("LEFTPADDING", (0, 0), (-1, -1), 4),
        ("RIGHTPADDING", (0, 0), (-1, -1), 4),
    ]
    if header:
        style.append(("LINEBELOW", (0, 0), (-1, 0), 0.9, colors.HexColor(AXIS)))
    t.setStyle(TableStyle(style))
    return t


def tiles(items):
    w = PAGE_W / len(items)
    t = Table([[[P(lbl, tile_label), P(val, tile_value)] for lbl, val in items]],
              colWidths=[w] * len(items), hAlign="LEFT")
    t.setStyle(TableStyle([
        ("VALIGN", (0, 0), (-1, -1), "TOP"),
        ("LINEABOVE", (0, 0), (-1, 0), 0.9, colors.HexColor(AXIS)),
        ("LINEBELOW", (0, 0), (-1, 0), 0.9, colors.HexColor(AXIS)),
        ("LINEAFTER", (0, 0), (-2, 0), 0.5, HAIR),
        ("TOPPADDING", (0, 0), (-1, -1), 7),
        ("BOTTOMPADDING", (0, 0), (-1, -1), 8),
        ("LEFTPADDING", (0, 0), (-1, -1), 7),
    ]))
    return t


def figure(path, height_mm, caption):
    return KeepTogether([Image(str(path), width=PAGE_W, height=height_mm * mm),
                         P(caption, small)])


def footer(canvas, doc):
    canvas.saveState()
    canvas.setFont("Arial", 8)
    canvas.setFillColor(colors.HexColor(INK2))
    canvas.drawString(18 * mm, 11 * mm, f"{SYSTEM}: glass-to-glass video latency test, {TEST_DATE}")
    canvas.drawRightString(A4[0] - 18 * mm, 11 * mm, f"Page {doc.page}")
    canvas.restoreState()


story = []

# ---- Page 1: result and method --------------------------------------------
story += [
    P("Glass-to-glass video latency test", h1),
    P(f"<b>System under test: {SYSTEM}.</b> Test date: {TEST_DATE}. {n_trials} flashes, "
      f"{S['n']} detected, {S['misses']} missed.", small),
    Spacer(1, 6),
    tiles([("Median latency", f"{S['median']:.2f} ms"),
           ("Mean latency", f"{S['mean']:.2f} ms"),
           ("Fastest to slowest", f"{S['min']:.1f}\u2013{S['max']:.1f} ms"),
           ("Flashes detected", f"{S['n']} of {n_trials}")]),
    Spacer(1, 4),
    P("Glass-to-glass latency is the time from light entering the camera lens to the same "
      "event appearing on the display. This test measured it directly with light, without "
      "any connection to the video system's electronics or software."),

    P("How the test works", h2),
    B("A timing unit switches a light source on in front of the camera and records the "
      "switch-on time."),
    B("An optical sensor fixed to the display detects the moment the flash appears on screen. "
      "The detection is time-stamped by a hardware interrupt on the same clock."),
    B("Latency for that flash = detection time \u2212 switch-on time \u2212 sensor offset "
      "(see calibration below)."),
    P("Each of the 100 trials follows the same sequence:"),
    grid_table([
        ["Step", "What happens", "Why"],
        ["1", "Wait until the sensor reports a steady dark level for at least 100 ms "
              "(give up after 3 s).", "The previous flash has fully cleared."],
        ["2", "Wait a further random 300\u2013700 ms, drawn from a hardware random source.",
         "Flashes are not synchronised with the camera or display frame clock."],
        ["3", "Switch the light source on at full brightness and record the time.",
         "Start of the measurement."],
        ["4", "Record the time the sensor detects the flash on the display. No detection "
              "within 500 ms counts as a miss.", "End of the measurement."],
        ["5", "Switch the light source off.", "Flashes are at least 420 ms apart."],
    ], [12 * mm, 100 * mm, PAGE_W - 112 * mm]),

    P("Calibration and timing accuracy", h2),
    P("Before the video test, the light source was held directly against the sensor, so the "
      "camera and display were bypassed. What remains is the delay of the test equipment "
      "itself. Two runs of 50 flashes were made:"),
    grid_table(
        [["Calibration run", "Detected", "Median", "5th\u201395th percentile", "Slowest"]] +
        [[f"Run {i + 1}", f"{c['n']} of {c['total']}", f"{c['median']:.0f} \u00b5s",
          f"{c['p05']:.0f}\u2013{c['p95']:.0f} \u00b5s", f"{c['max']} \u00b5s"]
         for i, c in enumerate(CAL)],
        [34 * mm, 26 * mm, 26 * mm, 44 * mm, 26 * mm]),
    Spacer(1, 4),
    B(f"<b>Equipment delay: {OFFSET_US} \u00b5s ({OFFSET_US / 1000:.3f} ms).</b> This offset "
      "is subtracted from every result in this report."),
    B("<b>Timing repeatability: about 15 \u00b5s.</b> In both runs, 90% of the flashes fell "
      f"inside a band of {CAL[0]['p95'] - CAL[0]['p05']:.0f} \u00b5s and "
      f"{CAL[1]['p95'] - CAL[1]['p05']:.0f} \u00b5s. That is roughly a thousand times finer "
      "than the latency being measured."),

    P("Scope of the result", h2),
    B(f"<b>The reported latency is an upper limit.</b> The optical sensor can only add delay, "
      f"never remove it. Its delay under direct, full-brightness light is {OFFSET_US} \u00b5s "
      "and is subtracted. A display is dimmer than the bare light source, and the sensor "
      "responds more slowly to dimmer light; that extra delay was not measured separately and "
      "is included in the figures above. The true latency of the video system is therefore "
      f"no greater than the {S['median']:.2f} ms median reported here."),
    B("<b>One control run remains to be done for this data set:</b> repeating the test with "
      "the camera lens covered. Zero detections in that run confirm that every detection "
      "above reached the sensor through the video system and not directly from the light "
      "source."),
    PageBreak(),
]

# ---- Page 2: results -------------------------------------------------------
story += [
    P("Results", h2),
    grid_table([
        ["Trials", "Missed", "Min", "Median", "Mean", "95th percentile", "Max", "Std. deviation"],
        [str(n_trials), str(S["misses"]), f"{S['min']:.2f} ms", f"{S['median']:.2f} ms",
         f"{S['mean']:.2f} ms", f"{S['p95']:.2f} ms", f"{S['max']:.2f} ms", f"{S['sd']:.2f} ms"],
    ], [16 * mm, 17 * mm, 20 * mm, 22 * mm, 22 * mm, 30 * mm, 22 * mm, 25 * mm]),
    Spacer(1, 8),
    figure(FIG_DIR / "trials.png", 84,
           f"Figure 1. All {S['n']} trials in the order they were taken. The shaded band runs "
           f"from the fastest to the slowest trial. Mean and median differ by "
           f"{abs(round(S['median'], 2) - round(S['mean'], 2)):.2f} ms, so the two lines overlap "
           f"at this scale."),
    Spacer(1, 8),
    figure(FIG_DIR / "distribution.png", 70,
           "Figure 2. Left: number of trials in each 1 ms bucket. Right: the same trials sorted "
           "from fastest to slowest; the dashed line is where they would fall if latency were "
           "spread perfectly evenly between the minimum and the maximum."),
    PageBreak(),
]

# ---- Page 3: frame latency -------------------------------------------------
frame_rows = [["Frame rate", "Frame interval", "Median latency in frames",
               "Fastest trial in frames"]]
for fps in (50, 60, 90, 100, 120, 144):
    T = 1000 / fps
    frame_rows.append([f"{fps} frames/s", f"{T:.2f} ms", f"{S['median'] / T:.2f}",
                       f"{S['min'] / T:.2f}"])

story += [
    P("From the mean and median to latency in frames", h2),
    P("<b>Why single readings differ.</b> A video system only samples the scene once per "
      "frame. A flash that starts just before a frame is captured is picked up almost at once; "
      "a flash that starts just after must wait nearly a whole frame. Because the flashes are "
      "timed at random, that wait is equally likely to be anything from zero to one frame "
      "interval. Every reading is therefore:"),
    P("<b>latency = fixed delay of the video chain + a random wait between 0 and 1 frame "
      "interval</b>"),
    P("<b>What that predicts, and what the data shows.</b>"),
    grid_table([
        ["Prediction", "Measured", "Agrees"],
        ["Readings stay inside a band one frame interval wide, with nothing far outside it.",
         f"All {S['n']} readings lie between {S['min']:.2f} and {S['max']:.2f} ms, a band of "
         f"{S['range']:.2f} ms. No outliers.", "Yes"],
        ["Mean, median and the midpoint of the band are the same value.",
         f"Mean {S['mean']:.2f} ms, median {S['median']:.2f} ms, midpoint {S['mid']:.2f} ms. "
         f"They agree within {max(S['mean'], S['median'], S['mid']) - min(S['mean'], S['median'], S['mid']):.2f} ms.",
         "Yes"],
        ["One reading does not predict the next.",
         f"Correlation between consecutive trials is {S['autocorr']:+.2f} (0 means none).",
         "Yes"],
        ["Readings are spread evenly across the band.",
         f"Broadly even (Figure 2), but somewhat more concentrated in the middle: standard "
         f"deviation {S['sd']:.2f} ms against {S['sd_uniform']:.2f} ms for a perfectly even "
         f"spread.", "Partly"],
    ], [62 * mm, 92 * mm, PAGE_W - 154 * mm]),
    Spacer(1, 6),
    P("<b>The calculation.</b> Because the spread is symmetric, the mean and the median both "
      "sit at the centre of the band, which is the fixed delay plus half a frame of average "
      "waiting. Latency in frames is that central value divided by the frame interval:"),
    P("<b>latency in frames = median latency \u00f7 frame interval</b>"),
    P(f"The frame interval can be read from this data set in two ways. The width of the band "
      f"gives {S['T_range']:.1f} ms; the standard deviation gives {S['T_sd']:.1f} ms. Using "
      f"those two as the limits:"),
    grid_table([
        ["Quantity", "Value", "How it is obtained"],
        ["Median latency", f"{S['median']:.2f} ms", "Centre of the 100 readings"],
        ["Frame interval, estimated from the data",
         f"{S['T_sd']:.1f}\u2013{S['T_range']:.1f} ms",
         "Standard deviation \u00d7 \u221a12, and width of the band"],
        ["Latency in frames", f"{S['median'] / S['T_range']:.1f}\u2013{S['median'] / S['T_sd']:.1f} frames",
         "Median \u00f7 frame interval"],
        ["Fixed delay of the video chain", f"{S['min']:.2f} ms",
         "Fastest reading (a flash that arrived just before a frame)"],
        ["Average wait for the next frame", f"{S['median'] - S['min']:.2f} ms",
         "Median \u2212 fastest reading; half a frame interval"],
    ], [62 * mm, 34 * mm, PAGE_W - 96 * mm]),
    Spacer(1, 6),
    P("Where the frame rate of the system under test is known, use its exact frame interval "
      "instead of the estimate. The same median converts as follows:"),
    grid_table(frame_rows, [34 * mm, 34 * mm, 48 * mm, 48 * mm]),

    PageBreak(),
]

# ---- Page 4: data ----------------------------------------------------------
cols = 5
rows_per_col = math.ceil(n / cols)
head = []
for _ in range(cols):
    head += ["Trial", "ms"]
data_rows = [head]
for r in range(rows_per_col):
    row = []
    for c in range(cols):
        i = c * rows_per_col + r
        row += [str(i + 1), f"{lat[i]:.2f}"] if i < n else ["", ""]
    data_rows.append(row)
tw = PAGE_W / (cols * 2)
story += [
    P("Test data", h2),
    P(f"Latency of each trial in milliseconds, in the order taken, after subtracting the "
      f"{OFFSET_US} \u00b5s equipment delay. {S['misses']} trials were missed."),
    grid_table(data_rows, [tw] * (cols * 2)),
]

doc = SimpleDocTemplate(str(OUT), pagesize=A4, leftMargin=18 * mm, rightMargin=18 * mm,
                        topMargin=17 * mm, bottomMargin=19 * mm,
                        title=f"{SYSTEM}: glass-to-glass video latency test",
                        subject=f"Latency measurement of the {SYSTEM}, {TEST_DATE}")
doc.build(story, onFirstPage=footer, onLaterPages=footer)

print(f"wrote {OUT}")
for k, v in S.items():
    print(f"  {k}: {v:.3f}" if isinstance(v, float) else f"  {k}: {v}")
print("  calibration:", CAL)
