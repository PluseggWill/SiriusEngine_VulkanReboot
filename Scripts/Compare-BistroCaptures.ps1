#Requires -Version 5.1
param([string] $Directory = 'Logs/BistroAudit', [string] $BaselineCase='baseline')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path $Directory).Path
Add-Type -AssemblyName System.Drawing
if (-not ('BistroImageMetrics' -as [type])) {
    Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
public static class BistroImageMetrics {
    static byte[] Pixels(Bitmap b) {
        var d = b.LockBits(new Rectangle(0,0,b.Width,b.Height),ImageLockMode.ReadOnly,PixelFormat.Format32bppArgb);
        try {
            var p = new byte[b.Width*b.Height*4];
            for(int y=0;y<b.Height;y++) Marshal.Copy(IntPtr.Add(d.Scan0,y*d.Stride),p,y*b.Width*4,b.Width*4);
            return p;
        } finally { b.UnlockBits(d); }
    }
    public static double[] Compare(string baseline,string variant) {
        using(var a=new Bitmap(baseline)) using(var b=new Bitmap(variant)) {
            if(a.Width!=b.Width || a.Height!=b.Height) throw new Exception("Image sizes differ");
            var x=Pixels(a); var y=Pixels(b);
            double total=0,changed=0,mean=0,black=0,white=0,edge=0;
            int count=a.Width*a.Height;
            for(int p=0;p<count;p++) {
                int i=p*4,maxDelta=0,max=0,min=255;
                for(int c=0;c<3;c++) {
                    int delta=Math.Abs(x[i+c]-y[i+c]); total+=delta; maxDelta=Math.Max(maxDelta,delta);
                    max=Math.Max(max,y[i+c]); min=Math.Min(min,y[i+c]); mean+=y[i+c];
                    if(p%a.Width>0) edge+=Math.Abs(y[i+c]-y[i-4+c]);
                }
                if(maxDelta>6) changed++;
                if(max<=3) black++;
                if(min>=252) white++;
            }
            return new[]{total/(count*3),changed/count*100,mean/(count*3),black/count*100,white/count*100,edge/(count*3)};
        }
    }
    // Compare each feature's incremental contribution, excluding changes to direct shading.
    public static double IncrementalDifference(string offA,string onA,string offB,string onB,double topFraction) {
        using(var a=new Bitmap(offA)) using(var b=new Bitmap(onA))
        using(var c=new Bitmap(offB)) using(var d=new Bitmap(onB)) {
            if(a.Size!=b.Size || a.Size!=c.Size || a.Size!=d.Size) throw new Exception("Image sizes differ");
            var p=Pixels(a); var q=Pixels(b); var r=Pixels(c); var s=Pixels(d);
            double total=0;
            int top=(int)(a.Height*Math.Max(0,Math.Min(0.99,topFraction)));
            for(int i=top*a.Width*4;i<p.Length;i+=4) for(int channel=0;channel<3;channel++)
                total+=Math.Abs((q[i+channel]-p[i+channel])-(s[i+channel]-r[i+channel]));
            return total/(a.Width*(a.Height-top)*3);
        }
    }
}
'@
}
$rows = @()
foreach ($part in @('interior','exterior','combined')) {
    $baseline = Join-Path $root "$part-$BaselineCase-capture-1.png"
    if (-not (Test-Path $baseline)) { continue }
    foreach ($file in Get-ChildItem -LiteralPath $root -Filter "$part-*-capture-1.png") {
        $metrics = [BistroImageMetrics]::Compare($baseline,$file.FullName)
        $rows += [pscustomobject]@{part=$part; case=$file.BaseName.Replace("$part-",'').Replace('-capture-1','');
            mae=$metrics[0]; changedPercent=$metrics[1]; meanRgb=$metrics[2]; blackPercent=$metrics[3];
            clippedWhitePercent=$metrics[4]; horizontalEdgeEnergy=$metrics[5]}
    }
}
ConvertTo-Json -InputObject @($rows) -Depth 5 | Set-Content (Join-Path $root 'image-metrics.json')
$rows | Format-Table part,case,@{N='MAE';E={[Math]::Round($_.mae,4)}},@{N='Changed%';E={[Math]::Round($_.changedPercent,2)}},@{N='MeanRGB';E={[Math]::Round($_.meanRgb,2)}} -AutoSize
$temporal=@()
foreach ($part in @('interior','exterior','combined')) {
    foreach ($pair in @(@('taa-motion','taa-motion-next'),@('taa-motion','no-taa-motion'))) {
        $a=Join-Path $root "$part-$($pair[0])-capture-1.png"
        $b=Join-Path $root "$part-$($pair[1])-capture-1.png"
        if ((Test-Path $a) -and (Test-Path $b)) {
            $metrics=[BistroImageMetrics]::Compare($a,$b)
            $temporal += [pscustomobject]@{part=$part; comparison=($pair -join '/'); mae=$metrics[0]; changedPercent=$metrics[1]}
        }
    }
}
ConvertTo-Json -InputObject @($temporal) -Depth 5 | Set-Content (Join-Path $root 'temporal-metrics.json')
$temporal | Format-Table -AutoSize
