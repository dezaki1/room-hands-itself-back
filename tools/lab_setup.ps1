# One-shot Live Lab setup: create the LVGL demo app, install the door panel,
# build and flash. Run on the lab PC after cloning the repo to ~\rhb:
#   powershell -ExecutionPolicy Bypass -File ~\rhb\tools\lab_setup.ps1
# Logs: ~\pc.log (project creator), <app>\build.log, <app>\prog.log
$tools = (Get-ChildItem "$HOME\ModusToolbox" -Directory -Filter 'tools_*' -ErrorAction SilentlyContinue |
          Sort-Object Name | Select-Object -Last 1).FullName
if (-not $tools) {
    $tools = (Get-ChildItem 'C:\Infineon\Tools\ModusToolbox' -Directory -Filter 'tools_*' -ErrorAction SilentlyContinue |
              Sort-Object Name | Select-Object -Last 1).FullName
}
"tools: $tools"
$app = "$HOME\mtw\DoorPanel"
if (-not (Test-Path "$app\proj_cm55")) {
    "creating app (several minutes)..."
    & "$tools\project-creator\project-creator-cli.exe" --board-id KIT_PSE84_EVAL_EPC2 `
        --app-id mtb-example-psoc-edge-gfx-lvgl-demo --user-app-name DoorPanel --target-dir "$HOME\mtw" *> "$HOME\pc.log"
}
python "$PSScriptRoot\install_into_example.py" $app --mic
$toolsFwd = $tools -replace '\\', '/'
$appCyg = '/cygdrive/' + $app.Substring(0, 1).ToLower() + ($app.Substring(2) -replace '\\', '/')
"building and flashing (about 10 minutes)..."
& "$tools\modus-shell\bin\bash.exe" --login -c "cd $appCyg && make build -j8 CONFIG=Debug CY_TOOLS_PATHS=$toolsFwd > build.log 2>&1 && make qprogram CONFIG=Debug CY_TOOLS_PATHS=$toolsFwd > prog.log 2>&1; echo RESULT=`$?"
Select-String -Path "$app\prog.log" -Pattern 'verified' -ErrorAction SilentlyContinue | Select-Object -Last 1
"done: set Boot Switch ON and press RESET"
