$ErrorActionPreference = 'Stop'
nuget install Microsoft.Windows.WDK.ARM64 -OutputDirectory pk | Out-Null
function Dir1($file, $like) { (Get-ChildItem pk -Recurse -Filter $file | Where-Object FullName -like $like | Select-Object -First 1).DirectoryName }
$km = Dir1 ntddk.h '*\km'; $shared = Dir1 ntdef.h '*\shared'; $crt = Dir1 vadefs.h '*'
if (-not $crt) { $crt = "$env:VCToolsInstallDir\include" }
$wdf = Dir1 wdf.h '*\kmdf\1.15'; $klib = Dir1 ntoskrnl.lib '*arm64*'; $wlib = Dir1 WdfLdr.lib '*arm64\1.15'
New-Item -ItemType Directory out -Force | Out-Null
cl /nologo /c /kernel /W3 /GS /D_ARM64_ /D_WIN32_WINNT=0x0A00 /DNTDDI_VERSION=0x0A000008 /DKMDF_VERSION_MAJOR=1 /DKMDF_VERSION_MINOR=15 /I"$km" /I"$shared" /I"$wdf" /I"$km\crt" /I"$env:VCToolsInstallDir\include" driver\goodix.c /Foout\goodix.obj
if ($LASTEXITCODE) { throw 'compile failed' }
link /nologo /driver /subsystem:native /machine:arm64 /entry:FxDriverEntry /nodefaultlib /out:out\goodix.sys out\goodix.obj "/libpath:$klib" "/libpath:$wlib" ntoskrnl.lib hal.lib ntstrsafe.lib vhfkm.lib WdfLdr.lib WdfDriverEntry.lib BufferOverflowFastFailK.lib
if ($LASTEXITCODE) { throw 'link failed' }
Copy-Item driver\goodix.inf out\
$cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=Riva Test' -CertStoreLocation Cert:\CurrentUser\My
$sign = (Get-ChildItem pk, "${env:ProgramFiles(x86)}\Windows Kits\10\bin" -Recurse -Filter signtool.exe | Where-Object FullName -like '*x64*' | Select-Object -First 1).FullName
& $sign sign /fd SHA256 /sha1 $cert.Thumbprint out\goodix.sys
if ($LASTEXITCODE) { throw 'sign failed' }
Remove-Item out\goodix.obj
