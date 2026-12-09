# ============================================================================
# ShadesData Asset Preview Pack (previews.spack)
#
# Bakes the vehicle / ped / weapon render pictures published by rage.tools
# (github.com/ragetools/rage.tools, MIT) into tiny run-length images the overlay
# can draw with fillRect (it has no texture API). Runs once, offline: the game
# never touches the network.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\build_preview_pack.ps1
#
# Sheets are cached in -CacheDir so re-running doesn't download again.
# Format v2 (little endian; the overlay also still reads v1 packs):
#   "SHPV" u8 version(2) u8 size u16 0 | u32 count
#   count x { u8 kind('V','P','W') u8 0 u16 rectCount u32 joaatHash u32 firstRect }
#   rects: u32 geo = x(8) | y(8)<<8 | (w-1)(8)<<16 | (h-1)(8)<<24
#          u32 col = r | g<<8 | b<<16 | a<<24   (straight alpha; a < 255 only on soft edges)
# Baking: area-weighted premultiplied downscale (bilinear when upscaling), light unsharp mask,
# 6-bit colour, 3 soft alpha levels on edges, tolerance run merge + vertical rect merge.
# Tolerance rises per picture until it fits -MaxRects so the draw cost stays bounded.
# v1 was: u32 runs = x(6) | y(6)<<6 | (len-1)(6)<<12 | rgb444(12)<<18 at 40 px.
# ============================================================================
param(
    [int]$Size = 64,
    [int]$MaxRects = 1500,
    [double]$Sharpen = 0.45,
    [string]$CacheDir = (Join-Path $env:TEMP "shades_preview_cache"),
    [string]$OutFile = (Join-Path $PSScriptRoot "..\..\ScriptHookVI_v1.0_Public_Release\scripts\ShadesData\previews.spack"),
    [string[]]$Kinds = @("vehicles", "peds", "weapons")
)
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"   # PS 5.1 progress bars make downloads crawl
Add-Type -AssemblyName PresentationCore

Add-Type -TypeDefinition @"
using System;
using System.Collections.Generic;
public static class ShadesPreviewBaker {
    public static uint Joaat(string s) {
        uint h = 0;
        foreach (char ch in s.ToLowerInvariant()) { h += (byte)ch; h += h << 10; h ^= h >> 6; }
        h += h << 3; h ^= h >> 11; h += h << 15;
        return h;
    }
    class Acc { public int x, y, w, h, a; public long sr, sg, sb; public int cnt; }
    static bool Near(int c1, int c2, int tol) {
        return Math.Abs(((c1 >> 12) & 63) - ((c2 >> 12) & 63)) <= tol &&
               Math.Abs(((c1 >> 6) & 63) - ((c2 >> 6) & 63)) <= tol &&
               Math.Abs((c1 & 63) - (c2 & 63)) <= tol;
    }
    static int Mean(Acc r) {
        int n = Math.Max(1, r.cnt);
        return (int)((r.sr + n / 2) / n) << 12 | (int)((r.sg + n / 2) / n) << 6 | (int)((r.sb + n / 2) / n);
    }
    // Merge same-alpha pixels into runs (colour within tol of the run start), then stack identical-width runs
    // from consecutive rows into rects when their mean colours are within tol. Returns (geo, col) pairs.
    static List<uint> Rects(int[] col, int[] alp, int n, int tol) {
        var all = new List<Acc>();
        var open = new Dictionary<int, Acc>();
        for (int y = 0; y < n; ++y) {
            var next = new Dictionary<int, Acc>();
            int x = 0;
            while (x < n) {
                int i = y * n + x;
                if (alp[i] == 0) { ++x; continue; }
                int c0 = col[i], a0 = alp[i], len = 1;
                long sr = (c0 >> 12) & 63, sg = (c0 >> 6) & 63, sb = c0 & 63;
                while (x + len < n && len < 256 && alp[i + len] == a0 && Near(col[i + len], c0, tol)) {
                    int c = col[i + len]; sr += (c >> 12) & 63; sg += (c >> 6) & 63; sb += c & 63; ++len;
                }
                var run = new Acc { x = x, y = y, w = len, h = 1, a = a0, sr = sr, sg = sg, sb = sb, cnt = len };
                int key = x | (len << 9);
                Acc up;
                if (open.TryGetValue(key, out up) && up.a == a0 && up.h < 256 && Near(Mean(up), Mean(run), tol)) {
                    up.h++; up.sr += sr; up.sg += sg; up.sb += sb; up.cnt += len;
                    next[key] = up;
                } else {
                    all.Add(run);
                    next[key] = run;
                }
                x += len;
            }
            open = next;
        }
        var outList = new List<uint>(all.Count * 2);
        foreach (var r in all) {
            int m = Mean(r);
            uint R = (uint)((((m >> 12) & 63) * 255 + 31) / 63), G = (uint)((((m >> 6) & 63) * 255 + 31) / 63), B = (uint)(((m & 63) * 255 + 31) / 63);
            outList.Add((uint)r.x | ((uint)r.y << 8) | ((uint)(r.w - 1) << 16) | ((uint)(r.h - 1) << 24));
            outList.Add(R | (G << 8) | (B << 16) | ((uint)r.a << 24));
        }
        return outList;
    }

    // bgra: whole sheet (stride = w*4). Returns (geo, col) pairs for one cell (v2 rects).
    public static List<uint> Bake(byte[] bgra, int w, int cx, int cy, int cell, int n, int maxRects, double sharpen) {
        // 1. Alpha bounding box inside the cell
        int x0 = cell, y0 = cell, x1 = -1, y1 = -1;
        for (int y = 0; y < cell; ++y) for (int x = 0; x < cell; ++x) {
            int a = bgra[((cy + y) * w + (cx + x)) * 4 + 3];
            if (a > 16) { if (x < x0) x0 = x; if (y < y0) y0 = y; if (x > x1) x1 = x; if (y > y1) y1 = y; }
        }
        if (x1 < 0) return new List<uint>();
        int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
        double scale = (double)n / Math.Max(bw, bh);
        int ow = Math.Max(1, Math.Min(n, (int)Math.Round(bw * scale))), oh = Math.Max(1, Math.Min(n, (int)Math.Round(bh * scale)));
        int offX = (n - ow) / 2, offY = n - oh;   // bottom-aligned, centered horizontally
        var PR = new double[n * n]; var PG = new double[n * n]; var PB = new double[n * n]; var PA = new double[n * n];

        // 2. Resample: exact area-weighted box filter when shrinking, bilinear when enlarging (premultiplied)
        for (int oy = 0; oy < oh; ++oy) for (int ox = 0; ox < ow; ++ox) {
            double r = 0, g = 0, b = 0, a = 0;
            if (scale < 1.0) {
                double fx0 = x0 + ox / scale, fx1 = x0 + (ox + 1) / scale, fy0 = y0 + oy / scale, fy1 = y0 + (oy + 1) / scale, ws = 0;
                for (int sy = (int)Math.Floor(fy0); sy < (int)Math.Ceiling(fy1); ++sy) {
                    double wy = Math.Min(fy1, sy + 1) - Math.Max(fy0, sy);
                    if (wy <= 0 || sy < 0 || sy >= cell) continue;
                    for (int sx = (int)Math.Floor(fx0); sx < (int)Math.Ceiling(fx1); ++sx) {
                        double wx = Math.Min(fx1, sx + 1) - Math.Max(fx0, sx);
                        if (wx <= 0 || sx < 0 || sx >= cell) continue;
                        int o = ((cy + sy) * w + (cx + sx)) * 4; double wt = wx * wy, al = bgra[o + 3] / 255.0;
                        r += bgra[o + 2] / 255.0 * al * wt; g += bgra[o + 1] / 255.0 * al * wt; b += bgra[o] / 255.0 * al * wt; a += al * wt; ws += wt;
                    }
                }
                if (ws > 0) { r /= ws; g /= ws; b /= ws; a /= ws; }
            } else {
                double sxf = x0 + (ox + 0.5) / scale - 0.5, syf = y0 + (oy + 0.5) / scale - 0.5;
                int ix = (int)Math.Floor(sxf), iy = (int)Math.Floor(syf); double tx = sxf - ix, ty = syf - iy;
                for (int k = 0; k < 4; ++k) {
                    int sx = Math.Max(0, Math.Min(cell - 1, ix + (k & 1))), sy = Math.Max(0, Math.Min(cell - 1, iy + (k >> 1)));
                    double wt = ((k & 1) != 0 ? tx : 1 - tx) * ((k >> 1) != 0 ? ty : 1 - ty);
                    int o = ((cy + sy) * w + (cx + sx)) * 4; double al = bgra[o + 3] / 255.0;
                    r += bgra[o + 2] / 255.0 * al * wt; g += bgra[o + 1] / 255.0 * al * wt; b += bgra[o] / 255.0 * al * wt; a += al * wt;
                }
            }
            int idx = (offY + oy) * n + offX + ox;
            PR[idx] = r; PG[idx] = g; PB[idx] = b; PA[idx] = a;
        }

        // 3. Unsharp mask on straight colour (neighbours weighted by alpha, so edges don't pick up a dark halo)
        var col = new int[n * n]; var alp = new int[n * n];
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
            int i = y * n + x; double a = PA[i];
            if (a < 0.12) continue;
            double r = PR[i] / a, g = PG[i] / a, b = PB[i] / a;
            if (sharpen > 0) {
                double br = 0, bg = 0, bb = 0, bw2 = 0;
                for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                    int xx = x + dx, yy = y + dy; if (xx < 0 || yy < 0 || xx >= n || yy >= n) continue;
                    int j = yy * n + xx; double aj = PA[j]; if (aj < 0.12) continue;
                    br += PR[j]; bg += PG[j]; bb += PB[j]; bw2 += aj;
                }
                if (bw2 > 0) { r += sharpen * (r - br / bw2); g += sharpen * (g - bg / bw2); b += sharpen * (b - bb / bw2); }
            }
            int R6 = (int)Math.Round(Math.Max(0, Math.Min(1, r)) * 63), G6 = (int)Math.Round(Math.Max(0, Math.Min(1, g)) * 63), B6 = (int)Math.Round(Math.Max(0, Math.Min(1, b)) * 63);
            col[i] = (R6 << 12) | (G6 << 6) | B6;
            // 4. Opaque inside, three soft levels on the silhouette edge
            alp[i] = a > 0.88 ? 255 : (a > 0.62 ? 192 : (a > 0.37 ? 128 : 64));
        }

        // 5. Runs + rects; loosen the colour tolerance until the picture fits the rect budget
        List<uint> best = null;
        for (int tol = 1; tol <= 10; ++tol) {
            best = Rects(col, alp, n, tol);
            if (best.Count / 2 <= maxRects) break;
        }
        if (best.Count / 2 > 65535) best.RemoveRange(65535 * 2, best.Count - 65535 * 2);
        return best;
    }
}
"@

$base = "https://raw.githubusercontent.com/ragetools/rage.tools/main"
$kindCode = @{ vehicles = [byte][char]'V'; peds = [byte][char]'P'; weapons = [byte][char]'W' }
New-Item -ItemType Directory -Force $CacheDir | Out-Null

$entries = New-Object System.Collections.Generic.List[object]
$allRuns = New-Object System.Collections.Generic.List[uint32]

foreach ($kind in $Kinds) {
    $kdir = Join-Path $CacheDir $kind
    New-Item -ItemType Directory -Force $kdir | Out-Null
    $listPath = Join-Path $kdir "names.json"
    if (-not (Test-Path $listPath)) { Invoke-WebRequest -UseBasicParsing -TimeoutSec 60 "$base/data/gta6/pictures/$kind.json" -OutFile $listPath }
    $names = Get-Content $listPath -Raw | ConvertFrom-Json
    $sheetCount = [math]::Ceiling($names.Count / 64)
    Write-Host "[$kind] $($names.Count) pictures in $sheetCount sheets"
    for ($si = 0; $si -lt $sheetCount; ++$si) {
        $sheetPath = Join-Path $kdir "$si.webp"
        if (-not (Test-Path $sheetPath)) {
            # Download to .part first so an interrupted download never leaves a truncated sheet in the cache
            $part = "$sheetPath.part"
            Invoke-WebRequest -UseBasicParsing -TimeoutSec 60 "$base/img/gta6/sheets/$kind/$si.webp" -OutFile $part
            Move-Item -Force $part $sheetPath
        }
        $fs = [IO.File]::OpenRead($sheetPath)
        try {
            $dec = [Windows.Media.Imaging.BitmapDecoder]::Create($fs, [Windows.Media.Imaging.BitmapCreateOptions]::None, [Windows.Media.Imaging.BitmapCacheOption]::OnLoad)
            $frame = [Windows.Media.Imaging.FormatConvertedBitmap]::new($dec.Frames[0], [Windows.Media.PixelFormats]::Bgra32, $null, 0)
        } finally { $fs.Close() }
        $w = $frame.PixelWidth; $h = $frame.PixelHeight
        $bytes = New-Object byte[] ($w * $h * 4)
        $frame.CopyPixels($bytes, $w * 4, 0)
        $cell = [int]($w / 8)
        for ($ci = 0; $ci -lt 64; ++$ci) {
            $idx = $si * 64 + $ci
            if ($idx -ge $names.Count) { break }
            $runs = [ShadesPreviewBaker]::Bake($bytes, $w, ($ci % 8) * $cell, [math]::Floor($ci / 8) * $cell, $cell, $Size, $MaxRects, $Sharpen)
            if ($runs.Count -eq 0) { continue }
            # $allRuns holds (geo, col) pairs: First / Count are in rects
            $entries.Add([pscustomobject]@{ Kind = $kindCode[$kind]; Hash = [ShadesPreviewBaker]::Joaat([string]$names[$idx]); First = [int]($allRuns.Count / 2); Count = [int]($runs.Count / 2) })
            $allRuns.AddRange($runs)
        }
    }
}

$ms = New-Object IO.MemoryStream
$bw = New-Object IO.BinaryWriter($ms)
if ($Size -lt 16 -or $Size -gt 255) { throw "Size must be 16..255" }
$bw.Write([byte[]][char[]]"SHPV"); $bw.Write([byte]2); $bw.Write([byte]$Size); $bw.Write([uint16]0)
$bw.Write([uint32]$entries.Count)
foreach ($e in $entries) {
    $bw.Write([byte]$e.Kind); $bw.Write([byte]0); $bw.Write([uint16]([math]::Min($e.Count, 65535)))
    $bw.Write([uint32]$e.Hash); $bw.Write([uint32]$e.First)
}
foreach ($r in $allRuns) { $bw.Write([uint32]$r) }
$bw.Flush()
$outFull = [IO.Path]::GetFullPath($OutFile)
New-Item -ItemType Directory -Force (Split-Path $outFull) | Out-Null
[IO.File]::WriteAllBytes($outFull, $ms.ToArray())
$avg = if ($entries.Count) { [math]::Round(($allRuns.Count / 2) / $entries.Count) } else { 0 }
Write-Host "[previews.spack] $($ms.Length) bytes | $($entries.Count) pictures | avg $avg rects each -> $outFull"
