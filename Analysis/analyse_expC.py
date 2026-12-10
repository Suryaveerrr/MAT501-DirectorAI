"""
Experiment C - sensitivity of the Decision Tree Director to the intensity-model
parameters (proximity weight beta and decay rate lambda).

Baseline  = main-run Decision Tree trials with seeds 1000-1009 (beta 0.8, lambda 0.1)
Variants  = ExpC_Prox0.4, ExpC_Prox1.2, ExpC_Decay0.05, ExpC_Decay0.2
            (Decision Tree only, same 30 seeds: 10 per bot skill 0 / 0.5 / 1)

Usage (from the Analysis folder):
    python analyse_expC.py
Expects data/Main/ and data/ExpC_*/ each holding summary.csv and timeseries.csv.
Writes figures/fig_expC_sensitivity.png, tables/expC_*.csv and results_expC.txt.
"""
from pathlib import Path
import numpy as np
import pandas as pd
import matplotlib.pyplot as plt
import matplotlib.transforms as mtr
from scipy import stats

HERE = Path(__file__).resolve().parent
DATA = HERE / "data"
(HERE / "figures").mkdir(exist_ok=True)
(HERE / "tables").mkdir(exist_ok=True)

CONDS = [("Baseline", "Main"), ("Prox0.4", "ExpC_Prox0.4"), ("Prox1.2", "ExpC_Prox1.2"),
         ("Decay0.05", "ExpC_Decay0.05"), ("Decay0.2", "ExpC_Decay0.2")]
ORDER = ["Prox0.4", "Baseline", "Prox1.2", "Decay0.05", "Decay0.2"]
CYCLE = 95  # pacing cycle length in seconds (40 + 10 + 15 + 30)


def load(kind):
    parts = []
    for cond, folder in CONDS:
        d = pd.read_csv(DATA / folder / f"{kind}.csv")
        if cond == "Baseline":  # only the DT trials whose seeds the variants reused
            d = d[(d.Director == "DecisionTree") & (d.Trial < 10)]
        d = d.copy(); d["Cond"] = cond; parts.append(d)
    return pd.concat(parts, ignore_index=True)


def ci95(x):
    x = np.asarray(x, float); n = len(x)
    return x.mean(), stats.t.ppf(0.975, n - 1) * x.std(ddof=1) / np.sqrt(n)


S = load("summary")
TS = load("timeseries")

# ---- 1. means and 95% CIs, pooled and per skill ----------------------------
metrics = ["MAE", "PercentInBand", "MeanIntensity", "MeanIntensityPeak", "MeanIntensityRelax",
           "Deaths", "EnemiesSpawned", "DamageTaken", "IntensityRemovedByDecay", "IntensityFromProximity"]
rows = []
for c in ORDER:
    for s in [None, 0.0, 0.5, 1.0]:
        d = S[S.Cond == c] if s is None else S[(S.Cond == c) & (S.Skill == s)]
        r = {"Condition": c, "Skill": "pooled" if s is None else s, "n": len(d)}
        for m in metrics:
            mu, h = ci95(d[m]); r[m + "_mean"] = round(mu, 2); r[m + "_ci95"] = round(h, 2)
        rows.append(r)
T = pd.DataFrame(rows)
T.to_csv(HERE / "tables/expC_sensitivity_means_ci95.csv", index=False)

# ---- 2. paired Wilcoxon vs baseline (matched on skill + seed), Holm per metric
base = S[S.Cond == "Baseline"].set_index(["Skill", "Seed"]).sort_index()
res = []
for m in ["MAE", "PercentInBand", "MeanIntensityPeak", "MeanIntensityRelax", "EnemiesSpawned"]:
    for c in ["Prox0.4", "Prox1.2", "Decay0.05", "Decay0.2"]:
        d = S[S.Cond == c].set_index(["Skill", "Seed"]).sort_index()
        diff = (d[m] - base[m]).values
        w = stats.wilcoxon(d[m].values, base[m].values, zero_method="wilcox")
        nz = diff[diff != 0]; rk = stats.rankdata(np.abs(nz))
        rb = (rk[nz > 0].sum() - rk[nz < 0].sum()) / rk.sum()  # rank-biserial effect size
        res.append({"Metric": m, "Condition": c, "n_pairs": len(diff), "mean_diff": round(diff.mean(), 2),
                    "W": w.statistic, "p": w.pvalue, "rank_biserial": round(rb, 2)})
R = pd.DataFrame(res)
for m, g in R.groupby("Metric"):  # Holm step-down correction across the 4 variants
    idx = g.sort_values("p").index; k = len(idx); prev = 0
    for i, j in enumerate(idx):
        val = min(1, max(prev, (k - i) * R.loc[j, "p"])); R.loc[j, "p_holm"] = val; prev = val
R["p"] = R.p.round(4); R["p_holm"] = R.p_holm.round(4)
R.to_csv(HERE / "tables/expC_wilcoxon_vs_baseline.csv", index=False)

# ---- 3. intensity / target / enemies by pacing phase -------------------------
PT = TS.groupby(["Cond", "Phase"]).agg(I=("Intensity", "mean"), T=("Target", "mean"),
                                       Alive=("EnemiesAlive", "mean"), Near=("EnemiesNear", "mean")).round(1)
PT.reset_index().to_csv(HERE / "tables/expC_intensity_by_phase.csv", index=False)

# ---- 4. lag: fold on the pacing cycle, find the target shift with highest r --
TS["CT"] = np.floor(TS.Time % CYCLE).astype(int)
prof = TS.groupby(["Cond", "CT"])[["Intensity", "Target"]].mean()
lags = {}
for c in ORDER:
    I, Tg = prof.loc[c].Intensity.values, prof.loc[c].Target.values
    best = max(range(40), key=lambda L: np.corrcoef(np.roll(Tg, L), I)[0, 1])
    lags[c] = (best, np.corrcoef(np.roll(Tg, best), I)[0, 1], np.corrcoef(Tg, I)[0, 1])

# ---- 5. text summary --------------------------------------------------------
L = ["EXPERIMENT C - sensitivity of the Decision Tree Director to intensity-model parameters",
     "Baseline = main run DT trials with seeds 1000-1009 (beta=0.8, lambda=0.1). Each variant: same 30 seeds.",
     "NOTE: changing beta or lambda changes how intensity is measured, so these compare whole closed-loop systems.", "",
     "Pooled means (n=30, +/- 95% CI):"]
for _, r in T[T.Skill == "pooled"].iterrows():
    L.append(f"  {r.Condition:10s} MAE {r.MAE_mean:.1f}+/-{r.MAE_ci95:.1f}  in-band {r.PercentInBand_mean:.1f}%  "
             f"Peak {r.MeanIntensityPeak_mean:.1f}  Relax {r.MeanIntensityRelax_mean:.1f}  "
             f"spawned {r.EnemiesSpawned_mean:.1f}  deaths {r.Deaths_mean:.2f}")
L += ["", "Paired Wilcoxon vs baseline (30 seed-matched pairs, Holm across the 4 variants per metric):"]
for _, r in R.iterrows():
    L.append(f"  {r.Metric:20s} {r.Condition:10s} diff {r.mean_diff:+.2f}  p {r.p:.4f}  "
             f"p_holm {r.p_holm:.4f}  r_rb {r.rank_biserial:+.2f}")
L += ["", "Intensity vs target by phase (mean over all samples):"]
for (c, ph), r in PT.reindex(ORDER, level=0).iterrows():
    L.append(f"  {c:10s} {ph:8s} I {r['I']:.1f}  T {r['T']:.1f}  alive {r['Alive']:.1f}  near {r['Near']:.1f}")
L += ["", "Lag of cycle-averaged intensity behind target (shift maximising Pearson r):"]
for c in ORDER:
    b, r1, r0 = lags[c]
    L.append(f"  {c:10s} lag {b} s, r={r1:.3f} (r at 0 s = {r0:.3f})")
(HERE / "results_expC.txt").write_text("\n".join(L))

# ---- 6. figure --------------------------------------------------------------
plt.rcParams.update({"font.size": 9, "axes.labelsize": 9, "axes.titlesize": 9, "xtick.labelsize": 7,
                     "ytick.labelsize": 7, "legend.fontsize": 7, "legend.frameon": False,
                     "axes.spines.top": False, "axes.spines.right": False,
                     "savefig.dpi": 400, "savefig.bbox": "tight"})
BLUE, GREY = "#257de0", "#8a8a8a"
cats = [("Prox0.4", "0.4"), ("Baseline", "0.8"), ("Prox1.2", "1.2"),
        ("Decay0.05", "0.05"), ("Baseline", "0.1"), ("Decay0.2", "0.2")]
xpos = [0, 1, 2, 3.6, 4.6, 5.6]
rng = np.random.default_rng(1)

fig = plt.figure(figsize=(6.3, 4.9))
gs = fig.add_gridspec(2, 2, height_ratios=[1, 1.05], hspace=0.6, wspace=0.5)
axa, axb, axc = fig.add_subplot(gs[0, 0]), fig.add_subplot(gs[0, 1]), fig.add_subplot(gs[1, :])
for ax, m, title in [(axa, "MAE", "Baseline tracks best"),
                     (axb, "MeanIntensityRelax", "Relax stays above target")]:
    for (c, _), x in zip(cats, xpos):
        v = S[S.Cond == c][m].values
        ax.scatter(x + rng.uniform(-0.15, 0.15, len(v)), v, s=7, lw=0, alpha=0.45, zorder=2,
                   color=BLUE if c == "Baseline" else GREY)
        mu, h = ci95(v)
        ax.errorbar(x, mu, yerr=h, fmt="o", color="black", ms=4, capsize=2.5, lw=1, zorder=3)
    ax.set_xticks(xpos); ax.set_xticklabels([l for _, l in cats])
    ax.set_title(title, loc="left"); ax.margins(x=0.06, y=0.04)
    ax.text(1, -0.17, "proximity β", transform=ax.get_xaxis_transform(), ha="center", va="top", fontsize=8)
    ax.text(4.6, -0.17, "decay λ (1/s)", transform=ax.get_xaxis_transform(), ha="center", va="top", fontsize=8)
    ax.axvline(2.8, color="0.85", lw=0.8, zorder=0)
axa.set_ylabel("tracking error, MAE")
axa.text(0.02, 0.98, "↓ lower = better", transform=axa.transAxes, ha="left", va="top", fontsize=8, color="0.5")
axb.set_ylabel("mean intensity in Relax")
axb.axhline(20, color="black", lw=0.8, ls=":", zorder=1)
axb.text(1.01, 20, "target", transform=mtr.blended_transform_factory(axb.transAxes, axb.transData),
         ha="left", va="center", fontsize=7)

p = prof.loc["Baseline"]; ct = p.index.values
for i, (s, e, n) in enumerate([(0, 40, "Build Up"), (40, 50, "Peak"), (50, 65, "Fade"), (65, 95, "Relax")]):
    if i % 2 == 0:
        axc.axvspan(s, e, color="0.94", lw=0, zorder=0)
    axc.text((s + e) / 2, 103, n, ha="center", va="bottom", fontsize=7, color="0.35")
axc.plot(ct, p.Target.values, color="black", lw=1.2, label="target")
axc.plot(ct, p.Intensity.values, color=BLUE, lw=1.8, label="intensity (mean of 30 trials)")
lag = lags["Baseline"][0]
axc.plot(ct, np.roll(p.Target.values, lag), color="black", lw=0.9, ls="--", alpha=0.6,
         label=f"target, {lag} s later")
axc.set_xlim(0, 94); axc.set_ylim(0, 100)
axc.set_xlabel("time within the 95 s pacing cycle (s)"); axc.set_ylabel("intensity (0-100)")
axc.set_title(f"Intensity follows the curve's shape about {lag} s late", loc="left", pad=14)
axc.legend(loc="upper left", bbox_to_anchor=(0.0, -0.25), ncol=3)
for ax, l, dx in [(axa, "a", -0.3), (axb, "b", -0.3), (axc, "c", -0.09)]:
    ax.text(dx, 1.04, l, transform=ax.transAxes, fontweight="bold", fontsize=10, ha="left", va="bottom")
fig.savefig(HERE / "figures/fig_expC_sensitivity.png")
plt.close(fig)
print("\n".join(L))
