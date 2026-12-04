#Requires -RunAsAdministrator
# Removes what driver-install.ps1 added: the device, the driver package, and the two trusted certificate entries.
$root = Split-Path $PSScriptRoot
$state = Join-Path $root 'build\driver-install.json'
$devcon = Join-Path $root 'tools\wdk\c\tools\10.0.28000.0\x64\devcon.exe'
& $devcon remove 'root\ScBridgePad'
$infs = Get-WindowsDriver -Online | Where-Object { (Split-Path $_.OriginalFileName -Leaf) -eq 'scbpad.inf' } | Select-Object -ExpandProperty Driver
foreach ($i in $infs) { pnputil /delete-driver $i /uninstall }
if (Test-Path $state) {
  $t = (Get-Content $state -Raw | ConvertFrom-Json).thumbprint
  if ($t -notmatch '^[0-9A-F]{40}$') { throw "unexpected thumbprint in $state" }
  foreach ($s in 'Root', 'TrustedPublisher', 'My') { $p = "Cert:\LocalMachine\$s\$t"; if (Test-Path $p) { if ($s -eq 'My') { Remove-Item $p -DeleteKey } else { Remove-Item $p }; "removed certificate from $s" } }
  Remove-Item $state
}
'Left over (should be empty):'
Get-PnpDevice | Where-Object { $_.FriendlyName -like 'Steam Controller Bridge*' } | Format-Table Status, FriendlyName, InstanceId -AutoSize
Get-ChildItem Cert:\LocalMachine\Root, Cert:\LocalMachine\TrustedPublisher | Where-Object Subject -eq 'CN=Steam Controller Bridge (local)'
