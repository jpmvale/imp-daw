$dbg = "C:\Program Files (x86)\Windows Kits\10\Debuggers\x64"
$exe = "$PWD\build\ImpTests_artefacts\Release\ImpTests.exe"
$env:IMP_TEST_ONLY = "reverse"; $env:IMP_TEST_ROUNDS = "15"
$fail = 0
foreach ($i in 1..12) { & $exe *> run.txt; "plain run ${i}: exit $LASTEXITCODE"; if ($LASTEXITCODE -ne 0) { $fail++ } }
"failures: $fail of 12"
if ($fail -eq 0) { exit 0 }
$env:_NO_DEBUG_HEAP = "1"
$env:_NT_SYMBOL_PATH = "$PWD\build\ImpTests_artefacts\Release;srv*C:\symbols*https://msdl.microsoft.com/download/symbols"
@'
.lines -e
sxd av
sxe -c ".echo ==HEAP==; .lastevent; !heap -s; kn 60; ~*kn 40; q" c0000374
g
.echo ==ENDED==
.lastevent
kn 60
q
'@ | Set-Content -Encoding ascii cdb.txt
foreach ($i in 1..8) {
  "=== cdb run $i"
  & "$dbg\cdb.exe" -G -lines -cf cdb.txt $exe 2>&1 | Set-Content "cdb$i.txt"
  if (Select-String -Path "cdb$i.txt" -Pattern "^==HEAP==" -Quiet) {
    $n = (Select-String -Path "cdb$i.txt" -Pattern "^==HEAP==" | Select-Object -First 1).LineNumber
    Get-Content "cdb$i.txt" | Select-Object -Skip ($n - 1) -First 500
  } else { Get-Content "cdb$i.txt" | Select-Object -Last 25 }
}
exit 0
