param([string]$Exe)
$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @'
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Threading.Tasks;

public sealed class FixtureServer : IDisposable {
    public readonly Dictionary<string,byte[]> Files = new();
    public readonly ConcurrentQueue<(string name, double time)> Requests = new();
    public readonly ConcurrentQueue<(string name, long start, long end)> Ranges = new();
    readonly TcpListener server = new(IPAddress.Loopback, 0);
    public int Start() {
        server.Start();
        _ = Accept();
        return ((IPEndPoint)server.LocalEndpoint).Port;
    }
    async Task Accept() {
        try {
            while (true) _ = Reply(await server.AcceptTcpClientAsync());
        } catch (SocketException) {} catch (ObjectDisposedException) {}
    }
    async Task Reply(TcpClient client) {
        using (client) try {
            using var stream = client.GetStream();
            using var input = new StreamReader(stream);
            var first = await input.ReadLineAsync();
            if (first == null) return;
            var parts = first.Split(' ');
            var method = parts[0];
            var name = parts[1].TrimStart('/');
            Requests.Enqueue((name, Stopwatch.GetTimestamp() / (double)Stopwatch.Frequency));
            long? rangeStart = null, rangeEnd = null;
            string line;
            while (!string.IsNullOrEmpty(line = await input.ReadLineAsync())) {
                if (line.StartsWith("Range: bytes=", StringComparison.OrdinalIgnoreCase)) {
                    var spec = line.Substring(13).Trim().Split('-');
                    if (spec.Length == 2 && long.TryParse(spec[0], out var rs) && long.TryParse(spec[1], out var re)) {
                        rangeStart = rs; rangeEnd = re;
                    }
                }
            }
            if (name == "BAN-43-32532/danmakufu-nc/releases/latest" || name == "bad-gh/releases/latest" || name == "store-gh/releases/latest") {
                var loc = $"http://127.0.0.1:{((IPEndPoint)server.LocalEndpoint).Port}/{name.Replace("/releases/latest", "")}/releases/tag/v0.4.0";
                await stream.WriteAsync(Encoding.ASCII.GetBytes($"HTTP/1.1 302 Found\r\nLocation: {loc}\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"));
                return;
            }
            var ok = Files.TryGetValue(name, out var data);
            data ??= Array.Empty<byte>();
            var delay = name switch {
                "slow/manifest.json" or "cancel/dnc.exe" => 5000,
                "mirror/manifest.json" or "backup/manifest.json" => 150,
                "fast/manifest.json" => 20, _ => 0
            };
            await Task.Delay(delay);
            if (!ok) {
                await stream.WriteAsync(Encoding.ASCII.GetBytes("HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n"));
                return;
            }
            if (method == "HEAD") {
                await stream.WriteAsync(Encoding.ASCII.GetBytes($"HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: {data.Length}\r\nAccept-Ranges: bytes\r\n\r\n"));
                return;
            }
            if (rangeStart.HasValue && rangeEnd.HasValue) {
                Ranges.Enqueue((name, rangeStart.Value, rangeEnd.Value));
                var s = Math.Max(0, rangeStart.Value);
                var e = Math.Min(data.Length - 1, rangeEnd.Value);
                var len = (int)(e - s + 1);
                await stream.WriteAsync(Encoding.ASCII.GetBytes($"HTTP/1.1 206 Partial Content\r\nConnection: close\r\nContent-Range: bytes {s}-{e}/{data.Length}\r\nContent-Length: {len}\r\n\r\n"));
                await stream.WriteAsync(data, (int)s, len);
                return;
            }
            await stream.WriteAsync(Encoding.ASCII.GetBytes($"HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: {data.Length}\r\n\r\n"));
            await stream.WriteAsync(data, 0, name is "disconnect/dnc.exe" or "disconnect/dnc_config.exe" ? data.Length/2 : data.Length);
        } catch (IOException) {} catch (SocketException) {}
    }
    public void Dispose() => server.Stop();
}
'@
$server = [FixtureServer]::new()
$work = [IO.Directory]::CreateTempSubdirectory('dnc-update-').FullName
$key = [Security.Cryptography.ECDsa]::Create([Security.Cryptography.ECCurve+NamedCurves]::nistP256)
function Get-FixtureDigest([byte[]]$Data) {
    [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($Data)).ToLowerInvariant()
}
try {
    $utf = [Text.Encoding]::UTF8
    $game = $utf.GetBytes('new game')
    $config = $utf.GetBytes('new config')
    $tool = [IO.File]::ReadAllBytes((Join-Path (Split-Path $Exe) 'dnc_archiver.exe'))
    foreach ($mode in 'ok','same','slow','bad','short','long','corrupt','cancel','disconnect','mirror','backup','fast','alternate','linked') {
        $manifest = @{
            version = (@{same='0.3.0';cancel='0.5.0'}[$mode] ?? '0.4.0')
            dnc_file='dnc.exe'; dnc_sha256=Get-FixtureDigest $game; dnc_size=$game.Length
            config_file='dnc_config.exe'; config_sha256=Get-FixtureDigest $config; config_size=$config.Length
            notes_en='New release'; notes_zh='新版本'; notes_ja='更新'
        }
        if ($mode -eq 'same') { $manifest.revision = 1 }
        if ($mode -eq 'linked') {
            $manifest.archiver_url='dnc_archiver.exe'
            $manifest.archiver_size=$tool.Length
            $manifest.archiver_sha256=Get-FixtureDigest $tool
            $server.Files['linked/dnc_archiver.exe']=$tool
        }
        $body=$utf.GetBytes(($manifest | ConvertTo-Json -Compress))
        $server.Files["$mode/manifest.sig"]=$key.SignData($body,[Security.Cryptography.HashAlgorithmName]::SHA256)
        if ($mode -eq 'bad') { $body += [byte]32 }
        $server.Files["$mode/manifest.json"]=$body
        $server.Files["$mode/dnc.exe"]=(@{short=$utf.GetBytes('new gam');long=$utf.GetBytes('new game!')}[$mode] ?? $game)
        $server.Files["$mode/dnc_config.exe"]=($mode -eq 'corrupt' ? $utf.GetBytes('bad config') : $config)
    }
    function New-SignedZip([byte[]]$GameBytes, [byte[]]$ConfigBytes, [byte[]]$ManifestBytes, [byte[]]$SigBytes, [IO.Compression.CompressionLevel]$Level, [bool]$TamperSig) {
        $ms = [IO.MemoryStream]::new()
        $za = [IO.Compression.ZipArchive]::new($ms, [IO.Compression.ZipArchiveMode]::Create, $true)
        foreach ($pair in @(@('dnc.exe', $GameBytes), @('dnc_config.exe', $ConfigBytes))) {
            $e = $za.CreateEntry($pair[0], $Level)
            $es = $e.Open()
            $es.Write($pair[1], 0, $pair[1].Length)
            $es.Dispose()
        }
        # Keep the ZIP larger than both tail windows so a full download cannot satisfy a probe.
        $padding = $za.CreateEntry('padding.bin', [IO.Compression.CompressionLevel]::NoCompression).Open()
        $padding.Write([byte[]]::new(65536), 0, 65536)
        $padding.Dispose()
        $za.Dispose()
        $sigHex = [Convert]::ToHexString($SigBytes).ToLowerInvariant()
        if ($TamperSig) { $sigHex = ($sigHex[0] -eq '0' ? '1' : '0') + $sigHex.Substring(1) }
        [byte[]]$comment = $utf.GetBytes("DNC_MANIFEST_V1`n$sigHex`n") + $ManifestBytes
        $raw = $ms.ToArray()
        $raw[$raw.Length - 2] = [byte]($comment.Length -band 0xff)
        $raw[$raw.Length - 1] = [byte](($comment.Length -shr 8) -band 0xff)
        $out = [byte[]]::new($raw.Length + $comment.Length)
        [Buffer]::BlockCopy($raw, 0, $out, 0, $raw.Length)
        [Buffer]::BlockCopy($comment, 0, $out, $raw.Length, $comment.Length)
        return ,$out
    }
    $ghManifest = @{
        version='0.4.0'; revision=2
        dnc_file='dnc.exe'; dnc_sha256=Get-FixtureDigest $game; dnc_size=$game.Length
        config_file='dnc_config.exe'; config_sha256=Get-FixtureDigest $config; config_size=$config.Length
        notes_en='Zip release'; notes_zh='压缩包更新'; notes_ja='ZIP更新'
    }
    $ghBody = $utf.GetBytes(($ghManifest | ConvertTo-Json -Compress))
    $ghSig  = $key.SignData($ghBody, [Security.Cryptography.HashAlgorithmName]::SHA256)
    $server.Files['BAN-43-32532/danmakufu-nc/releases/download/v0.4.0/dnc_v0.4.0_win_x64.zip'] = New-SignedZip $game $config $ghBody $ghSig ([IO.Compression.CompressionLevel]::Optimal) $false
    $server.Files['bad-gh/releases/download/v0.4.0/dnc_v0.4.0_win_x64.zip'] = New-SignedZip $game $config $ghBody $ghSig ([IO.Compression.CompressionLevel]::Optimal) $true
    $longBody = $utf.GetBytes((' ' * 8192) + ($ghManifest | ConvertTo-Json -Compress))
    $longSig = $key.SignData($longBody, [Security.Cryptography.HashAlgorithmName]::SHA256)
    $server.Files['store-gh/releases/download/v0.4.0/dnc_v0.4.0_win_x64.zip'] = New-SignedZip $game $config $longBody $longSig ([IO.Compression.CompressionLevel]::NoCompression) $false
    $badShaZip = New-SignedZip ($utf.GetBytes('BAD GAME')) $config $ghBody $ghSig ([IO.Compression.CompressionLevel]::Optimal) $false
    $server.Files['oversize/manifest.json'] = [byte[]]::new(65537)
    $port = $server.Start()
    [void][IO.Directory]::CreateDirectory("$work/game")
    [IO.File]::Copy($Exe,"$work/game/dnc.exe")
    [IO.File]::WriteAllBytes("$work/fixture.exe",$tool)
    [IO.File]::WriteAllBytes("$work/bad-sha.zip",$badShaZip)
    [IO.File]::WriteAllBytes("$work/good.zip",$server.Files['BAN-43-32532/danmakufu-nc/releases/download/v0.4.0/dnc_v0.4.0_win_x64.zip'])
    foreach ($name in 'manifest.json','manifest.sig') { [IO.File]::WriteAllBytes("$work/$name",$server.Files["ok/$name"]) }
    $q = $key.ExportParameters($false).Q
    $public = [Convert]::ToHexString([byte[]]($q.X+$q.Y)).ToLowerInvariant()
    $start = [Diagnostics.ProcessStartInfo]::new("$work/game/dnc.exe","http://127.0.0.1:$port $public")
    $start.UseShellExecute=$false
    $start.CreateNoWindow=$true
    $start.WorkingDirectory=$work
    $start.Environment['DNC_NO_UPDATE']='1'
    $process=[Diagnostics.Process]::Start($start)
    if (!$process.WaitForExit(40000)) { $process.Kill($true); throw 'Timeout' }
    if ($process.ExitCode) { throw "Updater exit $($process.ExitCode)" }
    $rows=$server.Requests.ToArray()
    $fast=@($rows | Where-Object Item1 -eq 'fast/manifest.json')
    $slow=@($rows | Where-Object Item1 -eq 'slow/manifest.json')
    if ($fast.Count -ne 18 -or $slow.Count -ne 18) { throw "Expected 18 requests per source, fast=$($fast.Count) slow=$($slow.Count)" }
    foreach ($i in 0..17) {
        if ([Math]::Abs($fast[$i].Item2-$slow[$i].Item2) -ge 0.150) { throw 'Sources not concurrent' }
    }
    foreach ($repo in 'BAN-43-32532/danmakufu-nc','store-gh') {
        $zip = "$repo/releases/download/v0.4.0/dnc_v0.4.0_win_x64.zip"
        $ranges = @($server.Ranges.ToArray() | Where-Object Item1 -eq $zip)
        $windows = if ($repo -eq 'store-gh') { @(8192,65557) } else { @(8192) }
        if ($ranges.Count -ne $windows.Count) { throw "Unexpected Range count for $zip" }
        $size = $server.Files[$zip].Length
        for ($i=0; $i -lt $ranges.Count; ++$i) {
            if ($ranges[$i].Item2 -ne $size - $windows[$i] -or $ranges[$i].Item3 -ne $size - 1) {
                throw "Unexpected ZIP tail range for $zip"
            }
        }
        Write-Host "$repo tail bytes $($windows -join ', ')"
    }
    $paths=$rows.Item1
    foreach ($name in 'dnc.exe','dnc_config.exe') {
        $first=[array]::IndexOf($paths,"disconnect/$name")
        if ($first -lt 0 -or $first -ge [array]::IndexOf($paths,"mirror/$name") -or $paths -contains "backup/$name") { throw $name }
    }
    if (@($paths -eq 'linked/dnc_archiver.exe').Count -ne 3) { throw 'Unexpected archiver requests' }
} finally {
    $server.Dispose()
    $key.Dispose()
    if ((Split-Path $work -Leaf).StartsWith('dnc-update-') -and (Split-Path $work) -eq [IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetTempPath())) {
        Remove-Item -LiteralPath $work -Recurse -Force
    }
}
