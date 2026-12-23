#Requires -Version 5.1
param([string] $Directory='Logs/DdgiRefactor/fixture')
$ErrorActionPreference='Stop'
$repo=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output=[IO.Path]::GetFullPath((Join-Path $repo $Directory))
$utf8=[Text.UTF8Encoding]::new($false)
Add-Type @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class DdgiTestWindow {
    delegate bool Callback(IntPtr window,IntPtr context);
    [DllImport("user32.dll")] static extern bool EnumWindows(Callback callback,IntPtr context);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window,out uint process);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr window,StringBuilder name,int maximum);
    public static IntPtr Find(int process) {
        IntPtr found=IntPtr.Zero;
        EnumWindows((window,context)=>{
            uint owner;GetWindowThreadProcessId(window,out owner);
            var name=new StringBuilder(128);GetClassName(window,name,name.Capacity);
            if(owner==process && name.ToString().StartsWith("GLFW")){found=window;return false;}
            return true;
        },IntPtr.Zero);
        return found;
    }
    [StructLayout(LayoutKind.Sequential)] struct Rect {public int left,top,right,bottom;}
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr window,out Rect rect);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr window,out Rect rect);
    [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] static extern int GetWindowLong(IntPtr window,int index);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr window,IntPtr after,int x,int y,int width,int height,uint flags);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window,uint message,IntPtr wParam,IntPtr lParam);
    public static bool Resize(IntPtr window,int width,int height) {
        var previous=SetThreadDpiAwarenessContext(new IntPtr(-4));
        try {
            Rect outer,client;
            if(!GetWindowRect(window,out outer)||!GetClientRect(window,out client))return false;
            return SetWindowPos(window,IntPtr.Zero,0,0,width+(outer.right-outer.left)-(client.right-client.left),
                height+(outer.bottom-outer.top)-(client.bottom-client.top),6);
        } finally {SetThreadDpiAwarenessContext(previous);}
    }
}
'@
function ReadSharedLog($path) {
    $stream=[IO.FileStream]::new($path,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::ReadWrite)
    $reader=[IO.StreamReader]::new($stream)
    try{return $reader.ReadToEnd()}finally{$reader.Dispose()}
}
$scenePath=Join-Path $output 'lifecycle.scene.json'
$configPath=Join-Path $output 'lifecycle.config.json'
$runtime=Join-Path $output 'lifecycle.runtime.txt'
$png=Join-Path $output 'lifecycle.png'
[IO.File]::WriteAllText($scenePath,[IO.File]::ReadAllText((Join-Path $output 'red.scene.json')),$utf8)
$config=Get-Content -Raw (Join-Path $output 'red.config.json') | ConvertFrom-Json
$config.logFile=$runtime
[IO.File]::WriteAllText($configPath,($config | ConvertTo-Json -Depth 30),$utf8)
$arguments=@('--lock-camera','--asset-root',$repo,'--config',$configPath,'--scene',$scenePath,'--tuning-file',(Join-Path $output 'red.tuning.json'),
    '--validation','--no-gpu-cull','--vsync','--width','800','--height','600','--capture',$png,'--capture-frame','480','--smoke-frames','482')
$originalValidation=$env:VK_LAYER_ENABLES
$process=$null
try {
    $env:VK_LAYER_ENABLES='VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT'
    [IO.File]::WriteAllText($runtime,'',$utf8)
    $process=Start-Process -FilePath (Join-Path $repo 'x64/Release/VulkanDesktop.exe') -ArgumentList $arguments -WorkingDirectory $repo -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput (Join-Path $output 'lifecycle.stdout.txt') -RedirectStandardError (Join-Path $output 'lifecycle.stderr.txt')
    # Retain the native handle before PS 5.1 Start-Process releases its startup reference.
    $processHandle=$process.Handle
    $timer=[Diagnostics.Stopwatch]::StartNew()
    do {
        Start-Sleep -Milliseconds 50
        $process.Refresh()
        $ready=(Test-Path $runtime) -and ((ReadSharedLog $runtime) -match '\[DDGI\] Reset:')
        if($process.HasExited -or $timer.Elapsed.TotalSeconds -gt 10){throw 'DDGI lifecycle startup failed'}
        $window=[DdgiTestWindow]::Find($process.Id)
    } until($ready -and $window -ne [IntPtr]::Zero)
    if(-not [DdgiTestWindow]::Resize($window,1000,700)){throw 'Cannot resize test renderer'}
    Start-Sleep -Milliseconds 400
    if(-not [DdgiTestWindow]::Resize($window,800,600)){throw 'Cannot restore test renderer size'}
    Start-Sleep -Milliseconds 400
    [IO.File]::WriteAllText($scenePath,[IO.File]::ReadAllText((Join-Path $output 'green.scene.json')),$utf8)
    # Send R only to the renderer owned by this test; no foreground input is injected.
    if(-not [DdgiTestWindow]::PostMessage($window,0x100,[IntPtr]82,[IntPtr]0)){throw 'Cannot request scene reload'}
    Start-Sleep -Milliseconds 150
    [DdgiTestWindow]::PostMessage($window,0x101,[IntPtr]82,[IntPtr]0) | Out-Null
    if(-not $process.WaitForExit(20000)){throw 'DDGI lifecycle timed out'}
    $process.Refresh()
    $log=[IO.File]::ReadAllText($runtime)
    if($process.ExitCode -ne 0 -or $log -match '\[ERROR\]' -or -not (Test-Path $png)){throw "DDGI lifecycle runtime failed (exit=$($process.ExitCode), capture=$(Test-Path $png))"}
    if([regex]::Matches($log,'World BVH ready:').Count -ne 2){throw 'Resize should retain the DDGI cache; scene reload must replace it once'}
    if($log -notmatch 'Scene reload completed' -or $log -notmatch 'Engine exited run loop normally'){throw 'Scene reload/shutdown not confirmed'}
    & (Join-Path $PSScriptRoot 'Compare-BistroCaptures.ps1') -Directory $output
    $mae=[BistroImageMetrics]::Compare((Join-Path $output 'green.png'),$png)[0]
    [IO.File]::WriteAllText((Join-Path $output 'lifecycle-metrics.json'),(@{greenReferenceMae=$mae;sceneCacheBuilds=[regex]::Matches($log,'World BVH ready:').Count;status=$(if($mae -lt 2){'passed'}else{'failed'})}|ConvertTo-Json),$utf8)
    if($mae -ge 2){throw 'DDGI retains stale emitter color after resize/reload'}
    Write-Host "[DDGI] Resize and red-to-green scene reload passed; green reference MAE=$mae."
} finally {
    $env:VK_LAYER_ENABLES=$originalValidation
    if($process -and -not $process.HasExited){
        [DdgiTestWindow]::PostMessage($process.MainWindowHandle,0x10,[IntPtr]::Zero,[IntPtr]::Zero) | Out-Null
        if(-not $process.WaitForExit(2000)){$process.Kill()}
    }
}
