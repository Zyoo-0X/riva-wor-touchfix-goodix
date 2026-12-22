$ErrorActionPreference = 'Stop'
nuget install Microsoft.Windows.WDK.ARM64 -Version 10.0.26100.1 -OutputDirectory pk -Source https://api.nuget.org/v3/index.json
if ($LASTEXITCODE) { throw 'nuget failed' }
function Find1($file, $like) {
  $f = Get-ChildItem pk -Recurse -File -Filter $file | Where-Object { $_.FullName -like $like } | Select-Object -First 1
  if (-not $f) { Get-ChildItem pk -Recurse -File -Filter $file | ForEach-Object { Write-Host $_.FullName }; throw "not found: $file ($like)" }
  Write-Host "found $($f.FullName)"
  $f.DirectoryName
}
$km = Find1 ntddk.h '*\km\*'
$shared = Find1 ntdef.h '*\shared\*'
$wdf = Find1 wdf.h '*\kmdf\1.15\*'
$klib = Find1 ntoskrnl.lib '*\km\arm64\*'
$wlib = Find1 WdfLdr.lib '*\arm64\1.15\*'
$env:INCLUDE = "$km\crt;$km;$shared;$wdf;$env:INCLUDE"
New-Item -ItemType Directory out -Force | Out-Null
cl /nologo /c /kernel /W3 /GS /D_ARM64_ /D_WIN32_WINNT=0x0A00 /DNTDDI_VERSION=0x0A000008 /DKMDF_VERSION_MAJOR=1 /DKMDF_VERSION_MINOR=15 driver\goodix.c /Foout\goodix.obj
if ($LASTEXITCODE) { throw 'compile failed' }
link /nologo /driver /subsystem:native /machine:arm64 /entry:FxDriverEntry /nodefaultlib /out:out\goodix.sys out\goodix.obj "/libpath:$klib" "/libpath:$wlib" ntoskrnl.lib hal.lib ntstrsafe.lib vhfkm.lib WdfLdr.lib WdfDriverEntry.lib BufferOverflowFastFailK.lib
if ($LASTEXITCODE) { throw 'link failed' }
Copy-Item driver\goodix.inf out\
$cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=Riva Test' -CertStoreLocation Cert:\CurrentUser\My
$sign = (Get-ChildItem pk, "${env:ProgramFiles(x86)}\Windows Kits\10\bin" -Recurse -Filter signtool.exe | Where-Object FullName -like '*x64*' | Select-Object -First 1).FullName
& $sign sign /fd SHA256 /sha1 $cert.Thumbprint out\goodix.sys
if ($LASTEXITCODE) { throw 'sign failed' }
Remove-Item out\goodix.obj
