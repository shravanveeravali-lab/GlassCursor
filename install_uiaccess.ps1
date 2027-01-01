# GlassCursor UIAccess Installer (Run as Administrator)
# 1. Creates & trusts a local self-signed Code Signing certificate
# 2. Installs GlassCursor.exe into C:\Program Files\GlassCursor\
# 3. Signs it so Windows allows it to draw above Start Menu, Search, Taskbar & Notifications

#Requires -RunAsAdministrator
$ErrorActionPreference = "Stop"

$scriptDir  = Split-Path -Parent $MyInvocation.MyCommand.Path
$srcExe     = Join-Path $scriptDir "build\GlassCursor_uiaccess.exe"
$installDir = "C:\Program Files\GlassCursor"
$destExe    = Join-Path $installDir "GlassCursor.exe"
$certSubject = "CN=GlassCursor Local UIAccess"

if (-not (Test-Path $srcExe)) {
    throw "Source binary not found: $srcExe"
}

Write-Host "[1/5] Stopping any running GlassCursor instances..." -ForegroundColor Cyan
Get-Process -Name "GlassCursor*" -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 300

Write-Host "[2/5] Finding or creating local Code Signing certificate..." -ForegroundColor Cyan
$cert = Get-ChildItem Cert:\LocalMachine\My | Where-Object { $_.Subject -eq $certSubject -and $_.HasPrivateKey } | Select-Object -First 1
if (-not $cert) {
    $cert = New-SelfSignedCertificate `
        -Type CodeSigningCert `
        -Subject $certSubject `
        -CertStoreLocation "Cert:\LocalMachine\My" `
        -NotAfter (Get-Date).AddYears(5) `
        -KeyAlgorithm RSA `
        -KeyLength 2048 `
        -HashAlgorithm SHA256
    Write-Host "    Created certificate: $($cert.Thumbprint)" -ForegroundColor Green
} else {
    Write-Host "    Reusing existing certificate: $($cert.Thumbprint)" -ForegroundColor Green
}

Write-Host "[3/5] Trusting certificate in LocalMachine\Root..." -ForegroundColor Cyan
$rootStore = New-Object System.Security.Cryptography.X509Certificates.X509Store("Root", "LocalMachine")
$rootStore.Open("ReadWrite")
$alreadyTrusted = $rootStore.Certificates | Where-Object { $_.Thumbprint -eq $cert.Thumbprint }
if (-not $alreadyTrusted) {
    $rootStore.Add($cert)
    Write-Host "    Certificate added to Trusted Root." -ForegroundColor Green
} else {
    Write-Host "    Certificate already trusted." -ForegroundColor Green
}
$rootStore.Close()

Write-Host "[4/5] Copying to $installDir and signing executable..." -ForegroundColor Cyan
if (-not (Test-Path $installDir)) {
    New-Item -ItemType Directory -Path $installDir -Force | Out-Null
}
Copy-Item -Path $srcExe -Destination $destExe -Force

$sig = Set-AuthenticodeSignature -FilePath $destExe -Certificate $cert -HashAlgorithm SHA256
if ($sig.Status -ne "Valid") {
    throw "Signature verification failed with status: $($sig.Status) ($($sig.StatusMessage))"
}
Write-Host "    Signed cleanly (Status: $($sig.Status))." -ForegroundColor Green

Write-Host "[5/5] Launching signed GlassCursor from Program Files..." -ForegroundColor Cyan
Start-Process -FilePath $destExe

Write-Host ""
Write-Host "DONE! GlassCursor is now installed with UIAccess and running from:" -ForegroundColor Green
Write-Host "  $destExe" -ForegroundColor White
Write-Host "It can now draw directly ON TOP of Start Menu, Search Menu, Taskbar, and Notifications!" -ForegroundColor Green
Write-Host ""
Write-Host "To uninstall the certificate later: remove '$certSubject' from certlm.msc (Personal + Trusted Root)." -ForegroundColor DarkGray
