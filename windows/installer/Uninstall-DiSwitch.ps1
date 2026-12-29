$ErrorActionPreference = 'Stop'
$key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{9D7CFAD8-8985-4A53-8DAA-5A9158491B6C}_is1'
if (-not (Test-Path -LiteralPath $key)) {
    throw 'DiSwitch is not installed for the current Windows user.'
}

$command = Get-ItemPropertyValue -LiteralPath $key -Name UninstallString
if ($command -notmatch '^"([^"]+)"$') {
    throw 'The registered DiSwitch uninstaller path is invalid.'
}

Start-Process -FilePath $Matches[1]
