#Requires -RunAsAdministrator
# Test install of the XInput pad driver. Changes made, all undone by driver-uninstall.ps1:
#  1. a new self-signed code-signing certificate; its public part goes to LocalMachine Root and TrustedPublisher
#  2. the private key is deleted right after signing, so nothing else can be signed with it
#  3. the driver package is added and one device root\ScBridgePad is created
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$pkg = Join-Path $root 'build\driver'
$state = Join-Path $root 'build\driver-install.json'
$devcon = Join-Path $root 'tools\wdk\c\tools\10.0.28000.0\x64\devcon.exe'
if (Test-Path $state) { throw "Already installed according to $state. Run driver-uninstall.ps1 first." }
foreach ($f in 'scbpad.dll', 'scbpad.inf', 'scbpad.cat') { if (-not (Test-Path (Join-Path $pkg $f))) { throw "missing $f" } }
$cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=Steam Controller Bridge (local)' -CertStoreLocation Cert:\LocalMachine\My -KeyExportPolicy NonExportable -KeyLength 3072 -HashAlgorithm SHA256 -NotAfter (Get-Date).AddYears(5)
$cer = Join-Path $env:TEMP "scb-$($cert.Thumbprint).cer"
try {
  # Written first so uninstall can clean up even if a later step fails.
  [pscustomobject]@{ thumbprint = $cert.Thumbprint; installed = (Get-Date).ToString('o') } | ConvertTo-Json | Out-File $state -Encoding utf8
  Export-Certificate -Cert $cert -FilePath $cer | Out-Null
  Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
  Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null
  $sig = Set-AuthenticodeSignature -FilePath (Join-Path $pkg 'scbpad.cat') -Certificate $cert -HashAlgorithm SHA256
  if ($sig.Status -ne 'Valid') { throw "catalog signature: $($sig.Status) $($sig.StatusMessage)" }
} finally {
  Remove-Item "Cert:\LocalMachine\My\$($cert.Thumbprint)" -DeleteKey -ErrorAction SilentlyContinue
  Remove-Item $cer -ErrorAction SilentlyContinue
}
if (Test-Path "Cert:\LocalMachine\My\$($cert.Thumbprint)") { throw "private key was not deleted; run driver-uninstall.ps1" }
& $devcon install (Join-Path $pkg 'scbpad.inf') 'root\ScBridgePad'
if ($LASTEXITCODE -gt 1) { throw "devcon exit code $LASTEXITCODE" }
Get-PnpDevice -PresentOnly | Where-Object { $_.FriendlyName -like 'Steam Controller Bridge*' } | Format-Table Status, FriendlyName, InstanceId -AutoSize
