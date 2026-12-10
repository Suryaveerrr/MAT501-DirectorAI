@echo off
rem MAT501 AI Director - Suryaveer Bhandari (2605665)
rem Main experiment (Experiments 0, A and B):
rem 3 Directors x 3 bot skills x 30 trials x 240 s at 8x speed  (~2.3 hours unattended)
rem Trial k uses seed 1000+k for every Director and skill (paired comparison).
rem Results: DirectorAI\Saved\Experiments\Main_<date>_<time>\  (config.txt, summary.csv, timeseries.csv)
rem The game closes itself when the experiment is finished.

start "" "%~dp0DirectorAI.exe" -Experiment -Directors=DT,Fixed,Random -Skills=0,0.5,1 -Trials=30 -Duration=240 -Speed=8 -Seed=1000 -Label=Main -windowed -ResX=1280 -ResY=720
