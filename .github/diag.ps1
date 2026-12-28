$dbg = "C:\Program Files (x86)\Windows Kits\10\Debuggers\x64"
$exe = "$PWD\build\ImpTests_artefacts\Release\ImpTests.exe"
$env:IMP_TEST_ONLY = "reverse"; $env:IMP_TEST_ROUNDS = "15"
$fail = 0
foreach ($i in 1..20) { & $exe *> run.txt; "plain run ${i}: exit $LASTEXITCODE"; if ($LASTEXITCODE -ne 0) { $fail++ } }
"failures: $fail of 20"
if ($fail -eq 0) { exit 0 }
$env:_NO_DEBUG_HEAP = "1"
$env:_NT_SYMBOL_PATH = "$PWD\build\ImpTests_artefacts\Release;srv*C:\symbols*https://msdl.microsoft.com/download/symbols"
@'
.lines -e
sxd av
sxe -c ".echo ==HEAP==; .lastevent; !heap -s -v; .echo ==STACK==; kn 60; .echo ==ANALYZE==; !analyze -v; ~*kn 40; q" c0000374
g
.echo ==ENDED==
.lastevent
kn 60
q
'@ | Set-Content -Encoding ascii cdb.txt
foreach ($i in 1..3) {
  "=== cdb run $i"
  & "$dbg\cdb.exe" -G -lines -cf cdb.txt $exe 2>&1 | Set-Content "cdb$i.txt"
  Get-Content "cdb$i.txt" | Where-Object { $_ -notmatch "NatVis|ModLoad|Repositor" } | Select-Object -Last 700
}
exit 0
