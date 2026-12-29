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
            var name = first.Split(' ')[1].TrimStart('/');
            Requests.Enqueue((name, Stopwatch.GetTimestamp() / (double)Stopwatch.Frequency));
            while (!string.IsNullOrEmpty(await input.ReadLineAsync())) {}
            var ok = Files.TryGetValue(name, out var data);
            data ??= Array.Empty<byte>();
            var delay = name switch {
                "slow/manifest.json" or "cancel/dnc.exe" => 5000,
                "mirror/manifest.json" or "backup/manifest.json" => 150,
                "fast/manifest.json" => 20, _ => 0
            };
            await Task.Delay(delay);
            var status = ok ? "200 OK" : "404 Not Found";
            await stream.WriteAsync(Encoding.ASCII.GetBytes($"HTTP/1.1 {status}\r\nConnection: close\r\nContent-Length: {data.Length}\r\n\r\n"));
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
            version = (@{same='0.2.0';cancel='0.4.0'}[$mode] ?? '0.3.0')
            dnc_file='dnc.exe'; dnc_sha256=Get-FixtureDigest $game; dnc_size=$game.Length
            config_file='dnc_config.exe'; config_sha256=Get-FixtureDigest $config; config_size=$config.Length
            notes_en='New release'; notes_zh='新版本'; notes_ja='更新'
        }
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
    $port = $server.Start()
    [void][IO.Directory]::CreateDirectory("$work/game")
    [IO.File]::Copy($Exe,"$work/game/dnc.exe")
    [IO.File]::WriteAllBytes("$work/fixture.exe",$tool)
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
    if ($fast.Count -ne 18 -or $slow.Count -ne 18) { throw 'Request count' }
    foreach ($i in 0..17) {
        if ([Math]::Abs($fast[$i].Item2-$slow[$i].Item2) -ge 0.150) { throw 'Sources not concurrent' }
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
