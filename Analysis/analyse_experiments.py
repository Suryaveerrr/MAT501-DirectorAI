"""
MAT501 AI Director - Suryaveer Bhandari (2605665)
Analysis of the main experiment (Experiments 0, A, B and D).

Usage (from the Analysis folder, e.g. in JupyterLab or Anaconda Prompt):
    python analyse_experiments.py                  # uses data/Main
    python analyse_experiments.py path/to/folder   # any experiment folder with summary.csv + timeseries.csv

Outputs (written next to this script):
    figures/*.png   - report figures (300 dpi)
    tables/*.csv    - per-condition tables
    results.txt     - all statistics, ready to quote in the report

Statistics used:
    - Mean and 95% confidence interval (t distribution) per condition, n = 30 trials.
    - Experiment A: Wilcoxon signed-rank tests, paired by trial seed (trial k of every Director used seed 1000+k),
      with matched-pairs rank-biserial correlation as effect size and Holm correction for multiple comparisons.
      Friedman test across the three Directors (blocked by skill x trial).
    - Experiment B and 0: Kruskal-Wallis tests across skill levels with epsilon-squared effect size;
      Spearman correlation between skill and outcome.
"""

import sys
from pathlib import Path

import numpy as np
import pandas as pd
import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from scipy import stats

HERE = Path(__file__).resolve().parent
DATA = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE / "data" / "Main"
FIG = HERE / "figures"
TAB = HERE / "tables"
FIG.mkdir(exist_ok=True)
TAB.mkdir(exist_ok=True)

# ---------------- Style (validated categorical palette, fixed order) ----------------
DIRECTORS = ["DecisionTree", "Fixed", "Random"]
DIRECTOR_LABEL = {"DecisionTree": "Decision Tree", "Fixed": "Fixed schedule", "Random": "Random"}
COLOUR = {"DecisionTree": "#257de0", "Fixed": "#f47230", "Random": "#00b894"}
SKILLS = [0.0, 0.5, 1.0]
SKILL_LABEL = {0.0: "Novice (0)", 0.5: "Average (0.5)", 1.0: "Expert (1)"}
PHASE_COLOUR = {"Build Up": "#f2a600", "Peak": "#e2453c", "Fade": "#7aa7e8", "Relax": "#00b894"}
# Packaged builds write enum names without spaces (display names are editor-only metadata).
PHASE_COLOUR["BuildUp"] = PHASE_COLOUR["Build Up"]
TEXT = "#222222"
MUTED = "#6b6b6b"

plt.rcParams.update({
    "figure.dpi": 110, "savefig.dpi": 300, "font.size": 10, "axes.titlesize": 11,
    "axes.edgecolor": MUTED, "axes.labelcolor": TEXT, "xtick.color": MUTED, "ytick.color": MUTED,
    "axes.spines.top": False, "axes.spines.right": False, "axes.grid": True, "axes.axisbelow": True,
    "grid.color": "#e6e6e6", "grid.linewidth": 0.8, "legend.frameon": False, "text.color": TEXT,
})

out_lines = []


def say(text=""):
    print(text)
    out_lines.append(text)


def ci95(values):
    """Mean and half-width of the 95% confidence interval (t distribution)."""
    values = np.asarray(values, dtype=float)
    n = len(values)
    mean = values.mean()
    if n < 2:
        return mean, 0.0
    half = stats.t.ppf(0.975, n - 1) * values.std(ddof=1) / np.sqrt(n)
    return mean, half


def rank_biserial(diff):
    """Matched-pairs rank-biserial correlation for paired differences (effect size for Wilcoxon)."""
    diff = np.asarray(diff, dtype=float)
    diff = diff[diff != 0]
    if len(diff) == 0:
        return 0.0
    ranks = stats.rankdata(np.abs(diff))
    positive = ranks[diff > 0].sum()
    negative = ranks[diff < 0].sum()
    return (positive - negative) / (positive + negative)


def holm(pvalues):
    """Holm-Bonferroni adjusted p-values."""
    p = np.asarray(pvalues, dtype=float)
    order = np.argsort(p)
    adjusted = np.empty_like(p)
    running = 0.0
    for rank, index in enumerate(order):
        value = min(1.0, (len(p) - rank) * p[index])
        running = max(running, value)
        adjusted[index] = running
    return adjusted


def epsilon_squared(h, n):
    """Effect size for Kruskal-Wallis."""
    return h / (n - 1)


def grouped_bars(ax, summary, metric, ylabel, reference=None, reference_label=None):
    """Bars: x = skill, one bar per Director, error bars = 95% CI."""
    width = 0.26
    x = np.arange(len(SKILLS))
    for i, director in enumerate(DIRECTORS):
        means, halves = [], []
        for skill in SKILLS:
            m, h = ci95(summary[(summary.Director == director) & (summary.Skill == skill)][metric])
            means.append(m)
            halves.append(h)
        ax.bar(x + (i - 1) * width, means, width - 0.03, color=COLOUR[director], label=DIRECTOR_LABEL[director],
               yerr=halves, capsize=3, error_kw={"elinewidth": 1, "ecolor": TEXT})
    if reference is not None:
        ax.axhline(reference, color=MUTED, linestyle="--", linewidth=1)
        if reference_label:
            ax.text(len(SKILLS) - 0.5, reference, reference_label, color=MUTED, ha="right", va="bottom", fontsize=8)
    ax.set_xticks(x)
    ax.set_xticklabels([SKILL_LABEL[s] for s in SKILLS])
    ax.set_xlabel("Bot skill")
    ax.set_ylabel(ylabel)
    ax.grid(axis="x", visible=False)


# ---------------- Load ----------------
summary = pd.read_csv(DATA / "summary.csv")
series = pd.read_csv(DATA / "timeseries.csv")
config = (DATA / "config.txt").read_text() if (DATA / "config.txt").exists() else ""

say("MAT501 AI Director - experiment analysis")
say(f"Data: {DATA}")
say(config.strip())
say(f"Trials: {len(summary)}   Time-series rows: {len(series)}")
say("Trials per condition:")
say(summary.groupby(["Director", "Skill"]).size().unstack().to_string())

# Mean target over a trial (the curve is the same in every trial)
mean_target = series.groupby(["Director", "Skill", "Trial"])["Target"].mean().mean()
say(f"Mean target intensity over a {summary.Duration.iloc[0]:.0f} s trial: {mean_target:.1f}")

# ---------------- Per-condition table ----------------
metrics = ["MAE", "RMSE", "PercentInBand", "MeanIntensity", "MeanIntensityPeak", "MeanIntensityRelax",
           "Kills", "Deaths", "DamageTaken", "Accuracy", "MedkitsUsed", "PickupsCollected",
           "SmallGroups", "Hordes", "Specials", "EnemiesSpawned", "HealthDrops", "AmmoDrops", "SpawnsInSight",
           "MaxEnemiesAlive", "AvgDecisionMicroseconds",
           "IntensityFromDamage", "IntensityFromProximity", "IntensityFromKills", "IntensityFromDeaths", "IntensityRemovedByDecay"]

rows = []
for director in DIRECTORS:
    for skill in SKILLS:
        part = summary[(summary.Director == director) & (summary.Skill == skill)]
        row = {"Director": director, "Skill": skill, "n": len(part)}
        for metric in metrics:
            m, h = ci95(part[metric])
            row[f"{metric}_mean"] = round(m, 3)
            row[f"{metric}_ci95"] = round(h, 3)
        rows.append(row)
table = pd.DataFrame(rows)
table.to_csv(TAB / "per_condition_means_ci95.csv", index=False)

compact = pd.DataFrame({
    "Director": table.Director, "Skill": table.Skill,
    "MAE": table.MAE_mean.round(1).astype(str) + " ± " + table.MAE_ci95.round(1).astype(str),
    "% on target": table.PercentInBand_mean.round(1).astype(str) + " ± " + table.PercentInBand_ci95.round(1).astype(str),
    "Mean I": table.MeanIntensity_mean.round(1),
    "Mean I (Peak)": table.MeanIntensityPeak_mean.round(1),
    "Mean I (Relax)": table.MeanIntensityRelax_mean.round(1),
    "Deaths": table.Deaths_mean.round(2),
    "Damage": table.DamageTaken_mean.round(0),
    "Enemies spawned": table.EnemiesSpawned_mean.round(1),
})
compact.to_csv(TAB / "main_results_table.csv", index=False)
say("\n=== Main results (mean ± 95% CI, n = 30 per condition) ===")
say(compact.to_string(index=False))

# ---------------- Experiment 0: bot calibration (Fixed schedule = same enemies for every skill) ----------------
say("\n=== Experiment 0: do the bot skill levels differ? (Fixed schedule Director) ===")
fixed = summary[summary.Director == "Fixed"]
for metric in ["Deaths", "DamageTaken", "Kills", "Accuracy", "MedkitsUsed", "PickupsCollected"]:
    groups = [fixed[fixed.Skill == s][metric] for s in SKILLS]
    means = " / ".join(f"{g.mean():.1f}" for g in groups)
    h, p = stats.kruskal(*groups)
    rho, p_rho = stats.spearmanr(fixed.Skill, fixed[metric])
    say(f"{metric:16s} novice/average/expert = {means:24s}  Kruskal-Wallis H={h:6.1f} p={p:.2g} eps2={epsilon_squared(h, len(fixed)):.2f}  "
        f"Spearman rho={rho:+.2f} (p={p_rho:.2g})")

fig, axes = plt.subplots(1, 3, figsize=(9, 3.0))
for ax, (metric, label) in zip(axes, [("Deaths", "Deaths per trial"), ("DamageTaken", "Damage taken per trial"),
                                      ("Accuracy", "Shot accuracy (%)")]):
    means, halves = zip(*[ci95(fixed[fixed.Skill == s][metric]) for s in SKILLS])
    ax.bar(range(3), means, 0.6, color=COLOUR["Fixed"], yerr=halves, capsize=3, error_kw={"elinewidth": 1, "ecolor": TEXT})
    ax.set_xticks(range(3))
    ax.set_xticklabels(["Novice", "Average", "Expert"])
    ax.set_title(label)
    ax.grid(axis="x", visible=False)
fig.suptitle("Bot calibration under the fixed schedule (mean, 95% CI, n = 30)", fontsize=11)
fig.tight_layout()
fig.savefig(FIG / "fig_exp0_bot_calibration.png", bbox_inches="tight")
plt.close(fig)

# ---------------- Experiment A: tracking error ----------------
say("\n=== Experiment A: does the Decision Tree track the target better than the baselines? ===")
pivot = summary.pivot_table(index=["Skill", "Trial"], columns="Director", values="MAE")
chi2, p_friedman = stats.friedmanchisquare(pivot["DecisionTree"], pivot["Fixed"], pivot["Random"])
say(f"Friedman test on MAE across Directors (blocked by skill x trial, n={len(pivot)}): chi2={chi2:.1f}, p={p_friedman:.2g}")

tests = []
for skill in SKILLS:
    for baseline in ["Fixed", "Random"]:
        for metric in ["MAE", "PercentInBand"]:
            p_ = summary[summary.Skill == skill].pivot_table(index="Trial", columns="Director", values=metric)
            diff = p_["DecisionTree"] - p_[baseline]
            w, p = stats.wilcoxon(p_["DecisionTree"], p_[baseline])
            tests.append({"Skill": skill, "Baseline": baseline, "Metric": metric,
                          "MedianDiff_DT_minus_baseline": round(float(diff.median()), 2),
                          "W": w, "p": p, "RankBiserial": round(rank_biserial(diff), 3)})
tests = pd.DataFrame(tests)
tests["p_holm"] = holm(tests["p"])
tests["p"] = tests["p"].map(lambda v: f"{v:.2g}")
tests["p_holm"] = tests["p_holm"].map(lambda v: f"{v:.2g}")
tests.to_csv(TAB / "expA_wilcoxon_tests.csv", index=False)
say("Wilcoxon signed-rank, paired by seed (DT minus baseline; negative MAE difference = DT better):")
say(tests.to_string(index=False))

pooled_mae = summary.groupby("Director").MAE.apply(lambda v: "{:.1f} ± {:.1f}".format(*ci95(v)))
say("MAE pooled over all skills (mean ± 95% CI, n = 90): " + ", ".join(f"{d}: {pooled_mae[d]}" for d in DIRECTORS))

fig, axes = plt.subplots(1, 2, figsize=(9.5, 3.4))
grouped_bars(axes[0], summary, "MAE", "Mean |target − intensity|")
axes[0].set_title("Tracking error (lower is better)")
grouped_bars(axes[1], summary, "PercentInBand", "% of time within ±10 of target")
axes[1].set_title("Time on target (higher is better)")
handles, labels = axes[0].get_legend_handles_labels()
fig.suptitle("Experiment A: tracking the pacing curve (mean, 95% CI, n = 30 per bar)", fontsize=11)
fig.legend(handles, labels, loc="upper center", bbox_to_anchor=(0.5, 0.93), ncol=3, fontsize=9)
fig.tight_layout(rect=(0, 0, 1, 0.86))
fig.savefig(FIG / "fig_expA_tracking_error.png", bbox_inches="tight")
plt.close(fig)

# ---------------- Experiment B: consistency of experience across skill ----------------
say("\n=== Experiment B: does each Director give players of different skill a similar experience? ===")
b_rows = []
for director in DIRECTORS:
    part = summary[summary.Director == director]
    for metric in ["MeanIntensity", "MAE", "EnemiesSpawned", "Deaths"]:
        groups = [part[part.Skill == s][metric] for s in SKILLS]
        means = [g.mean() for g in groups]
        h, p = stats.kruskal(*groups)
        b_rows.append({"Director": director, "Metric": metric,
                       "Novice": round(means[0], 1), "Average": round(means[1], 1), "Expert": round(means[2], 1),
                       "Range_across_skill": round(max(means) - min(means), 1),
                       "KruskalH": round(h, 1), "p": f"{p:.2g}", "EpsilonSquared": round(epsilon_squared(h, len(part)), 2)})
b_table = pd.DataFrame(b_rows)
b_table.to_csv(TAB / "expB_consistency_across_skill.csv", index=False)
say(b_table.to_string(index=False))

fig, ax = plt.subplots(figsize=(6.2, 3.6))
for director in DIRECTORS:
    means, halves = zip(*[ci95(summary[(summary.Director == director) & (summary.Skill == s)].MeanIntensity) for s in SKILLS])
    ax.errorbar(range(3), means, yerr=halves, color=COLOUR[director], marker="o", markersize=7, linewidth=2,
                capsize=3, label=DIRECTOR_LABEL[director])
    ax.text(2.08, means[-1], DIRECTOR_LABEL[director], color=TEXT, va="center", fontsize=8)
ax.axhline(mean_target, color=MUTED, linestyle="--", linewidth=1)
ax.text(0.0, mean_target + 1.5, f"mean target ({mean_target:.0f})", color=MUTED, fontsize=8)
ax.set_xticks(range(3))
ax.set_xticklabels(["Novice (0)", "Average (0.5)", "Expert (1)"])
ax.set_xlim(-0.2, 2.6)
ax.set_ylim(0, 100)
ax.set_xlabel("Bot skill")
ax.set_ylabel("Mean intensity over the trial")
ax.set_title("Experiment B: mean intensity by bot skill (mean, 95% CI, n = 30)")
ax.legend(loc="lower left", fontsize=8)
fig.tight_layout()
fig.savefig(FIG / "fig_expB_intensity_by_skill.png", bbox_inches="tight")
plt.close(fig)

# Adaptation: how much the Director spawned for each skill
fig, ax = plt.subplots(figsize=(6.2, 3.4))
grouped_bars(ax, summary, "EnemiesSpawned", "Enemies spawned per 240 s trial")
ax.set_title("Enemies spawned by bot skill (mean, 95% CI, n = 30)")
ax.legend(loc="upper left", fontsize=8)
fig.tight_layout()
fig.savefig(FIG / "fig_expB_enemies_spawned.png", bbox_inches="tight")
plt.close(fig)

# Peak vs Relax: did each Director create peaks and calm periods?
fig, axes = plt.subplots(1, 3, figsize=(10, 3.3), sharey=True)
for ax, director in zip(axes, DIRECTORS):
    part = summary[summary.Director == director]
    for i, skill in enumerate(SKILLS):
        relax, rh = ci95(part[part.Skill == skill].MeanIntensityRelax)
        peak, ph = ci95(part[part.Skill == skill].MeanIntensityPeak)
        ax.plot([i, i], [relax, peak], color="#c8c8c8", linewidth=2, zorder=1)
        ax.errorbar(i, relax, yerr=rh, color=PHASE_COLOUR["Relax"], marker="o", markersize=8, capsize=3, zorder=2,
                    label="Relax" if i == 0 else None)
        ax.errorbar(i, peak, yerr=ph, color=PHASE_COLOUR["Peak"], marker="o", markersize=8, capsize=3, zorder=2,
                    label="Peak" if i == 0 else None)
    ax.axhline(80, color=PHASE_COLOUR["Peak"], linestyle=":", linewidth=1)
    ax.axhline(20, color=PHASE_COLOUR["Relax"], linestyle=":", linewidth=1)
    ax.set_xticks(range(3))
    ax.set_xticklabels(["Novice", "Average", "Expert"])
    ax.set_xlim(-0.5, 2.5)
    ax.set_ylim(0, 105)
    ax.set_title(DIRECTOR_LABEL[director])
    ax.grid(axis="x", visible=False)
axes[0].set_ylabel("Mean intensity in phase")
handles, labels = axes[0].get_legend_handles_labels()
fig.suptitle("Mean intensity during Peak and Relax phases (dotted lines: targets 80 and 20)", fontsize=11)
fig.legend(handles, labels, loc="upper center", bbox_to_anchor=(0.5, 0.93), ncol=2, fontsize=9)
fig.tight_layout(rect=(0, 0, 1, 0.86))
fig.savefig(FIG / "fig_expB_peak_vs_relax.png", bbox_inches="tight")
plt.close(fig)

# Example traces: same seed, average skill, one per Director
fig, axes = plt.subplots(3, 1, figsize=(9, 6.6), sharex=True)
for ax, director in zip(axes, DIRECTORS):
    trace = series[(series.Director == director) & (series.Skill == 0.5) & (series.Trial == 0)].sort_values("Time")
    phase_change = trace.Phase.ne(trace.Phase.shift()).cumsum()
    for _, block in trace.groupby(phase_change):
        ax.axvspan(block.Time.iloc[0] - 0.5, block.Time.iloc[-1] + 0.5, color=PHASE_COLOUR[block.Phase.iloc[0]], alpha=0.12, linewidth=0)
    ax.plot(trace.Time, trace.Target, color=MUTED, linewidth=2, linestyle="--", label="Target T(t)")
    ax.plot(trace.Time, trace.Intensity, color=COLOUR[director], linewidth=2, label="Intensity I(t)")
    mae = summary[(summary.Director == director) & (summary.Skill == 0.5) & (summary.Trial == 0)].MAE.iloc[0]
    ax.set_title(f"{DIRECTOR_LABEL[director]}  (MAE {mae:.1f})", loc="left")
    ax.set_ylim(0, 105)
    ax.set_ylabel("Intensity")
axes[-1].set_xlabel("Trial time (s)   -   shading: Build Up, Peak, Fade, Relax")
fig.suptitle("Example trial: average-skill bot, seed 1000", fontsize=11)
legend_lines = [plt.Line2D([], [], color=MUTED, linewidth=2, linestyle="--")] + \
               [plt.Line2D([], [], color=COLOUR[d], linewidth=2) for d in DIRECTORS]
fig.legend(legend_lines, ["Target T(t)"] + [f"Intensity I(t), {DIRECTOR_LABEL[d]}" for d in DIRECTORS],
           loc="upper center", bbox_to_anchor=(0.5, 0.965), ncol=4, fontsize=8)
fig.tight_layout(rect=(0, 0, 1, 0.94))
fig.savefig(FIG / "fig_example_traces.png", bbox_inches="tight")
plt.close(fig)

# ---------------- Experiment D: computational cost ----------------
say("\n=== Experiment D: cost of a decision ===")
for director in DIRECTORS:
    m, h = ci95(summary[summary.Director == director].AvgDecisionMicroseconds)
    say(f"{DIRECTOR_LABEL[director]:15s} {m:6.2f} ± {h:.2f} microseconds per decision "
        f"({m / 16667 * 100:.3f}% of a 60 fps frame; one decision per second)")

# ---------------- Intensity breakdown ----------------
say("\n=== Where intensity came from (mean per trial, before clamping to 100) ===")
breakdown = summary.groupby(["Director", "Skill"])[["IntensityFromDamage", "IntensityFromProximity", "IntensityFromKills",
                                                     "IntensityFromDeaths", "IntensityRemovedByDecay"]].mean().round(0)
breakdown.to_csv(TAB / "intensity_breakdown.csv")
say(breakdown.to_string())

(HERE / "results.txt").write_text("\n".join(out_lines), encoding="utf-8")
print(f"\nFigures: {FIG}\nTables: {TAB}\nStatistics: {HERE / 'results.txt'}")
