@echo off
rem MAT501 AI Director - Experiment C: sensitivity of the Decision Tree Director to the intensity model.
rem Decision Tree only, 3 skills x 10 trials x 240 s at 8x, seeds 1000-1009 (paired with the main experiment).
rem Baseline values (ProximityWeight 0.8, DecayRate 0.1) come from the main experiment.
rem Four runs, one after another (~15 minutes each, ~1 hour total). Each window closes itself.

set ARGS=-Experiment -Directors=DT -Skills=0,0.5,1 -Trials=10 -Duration=240 -Speed=8 -Seed=1000 -windowed -ResX=1280 -ResY=720

start "" /wait "%~dp0DirectorAI.exe" %ARGS% -ProximityWeight=0.4 -Label=ExpC_Prox0.4
start "" /wait "%~dp0DirectorAI.exe" %ARGS% -ProximityWeight=1.2 -Label=ExpC_Prox1.2
start "" /wait "%~dp0DirectorAI.exe" %ARGS% -DecayRate=0.05 -Label=ExpC_Decay0.05
start "" /wait "%~dp0DirectorAI.exe" %ARGS% -DecayRate=0.2 -Label=ExpC_Decay0.2

echo Experiment C finished.
pause
