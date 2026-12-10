@echo off
rem Quick check that the experiment mode works from the packaged game (~1 minute).
rem 3 Directors x 1 skill x 2 trials x 30 s at 4x speed.

start "" "%~dp0DirectorAI.exe" -Experiment -Directors=DT,Fixed,Random -Skills=0.5 -Trials=2 -Duration=30 -Speed=4 -Seed=1000 -Label=QuickTest -windowed -ResX=1280 -ResY=720
