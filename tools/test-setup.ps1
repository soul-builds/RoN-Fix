<#
.SYNOPSIS
  Tests IRoN-Setup.exe (command-line mode) on a scratch copy of the game made from the Steam install's
  ORIGINAL files: install, install again, Steam restoring a file, a player's own settings, the 4 GB flag,
  restore byte for byte, and refusing a different game build. Exit code = failures.
  With -Dll the same install/restore code runs from setup\tests\setup_test.dll inside a 32-bit PowerShell
  (used when Windows' Smart App Control will not run the unsigned exe on this PC).
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File tools\test-setup.ps1 -Setup dist\release-7\IRoN-Setup.exe
  powershell -ExecutionPolicy Bypass -File tools\test-setup.ps1 -Setup dist\release-7\IRoN-Setup.exe -Dll setup\tests\setup_test.dll
#>
param([Parameter(Mandatory)][string]$Setup, [string]$Dll)
$ErrorActionPreference = 'Stop'
$Setup = (Resolve-Path $Setup).Path
if ($Dll -and [IntPtr]::Size -ne 4) {
	# the DLL is 32-bit: run this whole script again in 32-bit PowerShell
	& "$env:WINDIR\SysWOW64\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File $PSCommandPath -Setup $Setup -Dll (Resolve-Path $Dll).Path
	exit $LASTEXITCODE
}
if ($Dll) {
	Add-Type -Namespace S -Name T -MemberDefinition ('[DllImport(@"' + $Dll + '", CharSet = CharSet.Unicode)] public static extern int setup_test_run(int action, string dir, string self, System.Text.StringBuilder o, int cap);' +
		'[DllImport(@"' + $Dll + '", CharSet = CharSet.Unicode)] public static extern int setup_test_bans_list(string dir, System.Text.StringBuilder o, int cap);' +
		'[DllImport(@"' + $Dll + '", CharSet = CharSet.Unicode)] public static extern int setup_test_bans_unban(string dir, int row);' +
		'[DllImport(@"' + $Dll + '", CharSet = CharSet.Unicode)] public static extern void setup_test_shortcut(string progs, string target, int appStart);' +
		'[DllImport(@"' + $Dll + '")] public static extern void setup_test_refuse_loader(int on);' +
		'[DllImport(@"' + $Dll + '")] public static extern int setup_test_game(int action);' +
		'[DllImport(@"' + $Dll + '", CharSet = CharSet.Unicode)] public static extern int setup_test_report(int action, string where, int r, int kept, System.Text.StringBuilder o, int cap);' +
		'[DllImport(@"' + $Dll + '")] public static extern int setup_test_classify(int procs, int shown, int hung);' +
		'[DllImport(@"' + $Dll + '", CharSet = CharSet.Unicode)] public static extern int setup_test_packs(string dir, string dldir, byte[] key, int remove);' +
		'[DllImport(@"' + $Dll + '", CharSet = CharSet.Unicode)] public static extern int setup_test_taunts(string dir, string zip, int cancel, System.Text.StringBuilder o, int cap);' +
		'[DllImport(@"' + $Dll + '", CharSet = CharSet.Unicode)] public static extern int setup_test_taunt_pack(string dir, string dldir, byte[] key, out int version);')
}
$steam = 'C:\Program Files (x86)\Steam\steamapps\common\Rise of Nations'
$g = Join-Path ([IO.Path]::GetTempPath()) ('ronfix-setup-test-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory $g | Out-Null
$script:fails = 0; $script:passes = 0
function Check($ok, $what) { if ($ok) { $script:passes++; "PASS $what" } else { $script:fails++; "FAIL $what" } }
function Get-Sha($p) { if (Test-Path -LiteralPath $p) { (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash } else { $null } }
function Run([string[]]$a) {
	if ($Dll) {
		$sb = New-Object System.Text.StringBuilder 2048
		$action = if ($a[0] -eq '--restore') { 2 } elseif ($a -contains '--no-updates') { 1 } elseif ($a -contains 'yes') { 3 } elseif ($a -contains 'no') { 4 } else { 0 }
		$code = [S.T]::setup_test_run($action, $a[1].Trim('"'), $Setup, $sb, 2048)
		$script:lastmsg = $sb.ToString()
		return $code
	}
	$r = Join-Path $g 'result.txt'; Remove-Item $r -ErrorAction SilentlyContinue
	$p = Start-Process $Setup -ArgumentList ($a + @('--quiet', '--result', "`"$r`"")) -Wait -PassThru
	$script:lastmsg = if (Test-Path $r) { [IO.File]::ReadAllText($r, [Text.Encoding]::Unicode) } else { '' }
	$p.ExitCode
}
Add-Type -Namespace T -Name I -MemberDefinition @'
[DllImport("imagehlp.dll", CharSet = CharSet.Unicode)] public static extern uint MapFileAndCheckSumW(string file, out uint headerSum, out uint checkSum);
'@
function Laa($p) { $b = [IO.File]::ReadAllBytes($p); $e = [BitConverter]::ToInt32($b, 0x3C); ([BitConverter]::ToUInt16($b, $e + 22) -band 0x20) -ne 0 }
function SumOk($p) { $h = 0; $c = 0; [void][T.I]::MapFileAndCheckSumW($p, [ref]$h, [ref]$c); $h -eq $c }
function ClearLaa($p) {
	# makes the scratch exe look like a fresh Steam copy (Steam's has the flag from an earlier RoN-Fix)
	$b = [IO.File]::ReadAllBytes($p); $e = [BitConverter]::ToInt32($b, 0x3C)
	$v = [BitConverter]::GetBytes([uint16]([BitConverter]::ToUInt16($b, $e + 22) -band 0xFFDF)); $b[$e + 22] = $v[0]; $b[$e + 23] = $v[1]
	[IO.File]::WriteAllBytes($p, $b); $h = 0; $c = 0; [void][T.I]::MapFileAndCheckSumW($p, [ref]$h, [ref]$c)
	$v = [BitConverter]::GetBytes([uint32]$c); for ($i = 0; $i -lt 4; $i++) { $b[$e + 88 + $i] = $v[$i] }; [IO.File]::WriteAllBytes($p, $b)
}
try {
	Copy-Item "$steam\riseofnations.exe", "$steam\patriots.exe" $g
	Copy-Item "$steam\CrossplayNetLib_orig.dll" "$g\CrossplayNetLib.dll"
	# the game's own dssl.dll: kept as dssl_orig.dll by RoN-Fix up to 0.14, back in place from 0.15 on
	Copy-Item $(if (Test-Path "$steam\dssl_orig.dll") { "$steam\dssl_orig.dll" } else { "$steam\dssl.dll" }) "$g\dssl.dll"
	ClearLaa "$g\riseofnations.exe"; ClearLaa "$g\patriots.exe"
	$orig = @{}; foreach ($f in 'riseofnations.exe', 'patriots.exe', 'CrossplayNetLib.dll', 'dssl.dll') { $orig[$f] = Get-Sha "$g\$f" }
	Check (-not (Laa "$g\riseofnations.exe") -and (SumOk "$g\riseofnations.exe")) 'scratch game: fresh exe without the 4 GB flag'
	# a player's own setting from an older RoN-Fix
	Set-Content "$g\ronfix.ini" "[netfix]`r`nWaitReportSeconds=30`r`n" -Encoding ascii

	$code = Run @('--install', "`"$g`"", '--no-shortcut')
	Check ($code -eq 0) "install: exit 0 ($lastmsg)"
	$rel = Join-Path (Split-Path -Parent $PSScriptRoot) 'proxy\build'
	Check ((Get-Sha "$g\CrossplayNetLib.dll") -eq (Get-Sha "$rel\CrossplayNetLib.dll") -and (Get-Sha "$g\CrossplayNetLib_orig.dll") -eq $orig['CrossplayNetLib.dll']) 'install: loader in, original kept as CrossplayNetLib_orig.dll'
	Check ((Get-Sha "$g\dssl.dll") -eq $orig['dssl.dll'] -and -not (Test-Path "$g\dssl_orig.dll") -and (Test-Path "$g\ronfix-core.dll") -and (Test-Path "$g\ronfix-update.dll")) 'install: core and updater in; the game''s own dssl.dll untouched (no stand-in since 0.15)'
	Check ((Laa "$g\riseofnations.exe") -and (Laa "$g\patriots.exe") -and (SumOk "$g\riseofnations.exe") -and (SumOk "$g\patriots.exe")) 'install: 4 GB flag on both exes, header checksums valid'
	$ini = Get-Content "$g\ronfix.ini" -Raw
	Check ($ini -match 'WaitReportSeconds=30' -and $ini -match '\[update\][^\[]*Enabled=1' -and $ini -match '\[lobby\]' -and $ini -match 'Off=0') "install: the player's setting kept, new settings added"
	Check ((Get-Content "$g\ronfix\version.txt" -Raw) -match '^\d+ \S+' -and (Get-Sha "$g\ronfix\RoN-Fix.exe") -eq (Get-Sha $Setup)) 'install: version.txt and ronfix\RoN-Fix.exe'

	Check (-not ((Get-Content "$g\ronfix.ini" -Raw) -match 'Consent=')) 'install: no answer about logs yet = nothing is sent (the window asks before the first install)'
	$code = Run @('--install', "`"$g`"", '--no-shortcut', '--logs', 'yes')
	Check ($code -eq 0 -and (Get-Content "$g\ronfix.ini" -Raw) -match '\[upload\][^\[]*Consent=1') 'logs yes: ronfix.ini [upload] Consent=1'
	$code = Run @('--install', "`"$g`"", '--no-shortcut', '--logs', 'no')
	Check ($code -eq 0 -and (Get-Content "$g\ronfix.ini" -Raw) -match '\[upload\][^\[]*Consent=0') 'logs no: Consent=0'

	$code = Run @('--install', "`"$g`"", '--no-shortcut', '--no-updates')
	Check ($code -eq 0 -and (Get-Sha "$g\CrossplayNetLib_orig.dll") -eq $orig['CrossplayNetLib.dll'] -and ((Get-Content "$g\ronfix.ini" -Raw) -match '\[update\][^\[]*Enabled=0') -and (Get-Content "$g\ronfix.ini" -Raw) -match 'Consent=0') 'install again: fine, originals untouched, updates switched off, the logs answer kept'

	# Steam "Verify integrity" puts its own CrossplayNetLib.dll back over the loader
	Copy-Item "$g\CrossplayNetLib_orig.dll" "$g\CrossplayNetLib.dll" -Force
	$code = Run @('--install', "`"$g`"", '--no-shortcut')
	Check ($code -eq 0 -and (Get-Sha "$g\CrossplayNetLib.dll") -eq (Get-Sha "$rel\CrossplayNetLib.dll") -and (Get-Sha "$g\CrossplayNetLib_orig.dll") -eq $orig['CrossplayNetLib.dll']) 'install after Steam restored a file: loader back in'

	# an install from 0.14 or older: a stand-in dssl.dll with the game's own kept as dssl_orig.dll -> the original back
	Copy-Item "$g\dssl.dll" "$g\dssl_orig.dll" -Force
	Set-Content "$g\dssl.dll" 'old RoN-Fix sound stand-in'
	$code = Run @('--install', "`"$g`"", '--no-shortcut')
	Check ($code -eq 0 -and (Get-Sha "$g\dssl.dll") -eq $orig['dssl.dll'] -and -not (Test-Path "$g\dssl_orig.dll") -and (Get-Content "$g\ronfix\previous\dssl-standin.dll") -eq 'old RoN-Fix sound stand-in') 'install over 0.14: the game''s own dssl.dll is back, the stand-in kept in ronfix\previous'

	if ($Dll) {
		# a loader Windows would refuse (Smart App Control) is not put in: the game could not start
		Copy-Item "$g\CrossplayNetLib_orig.dll" "$g\CrossplayNetLib.dll" -Force
		[S.T]::setup_test_refuse_loader(1)
		$code = Run @('--install', "`"$g`"", '--no-shortcut')
		[S.T]::setup_test_refuse_loader(0)
		Check ($code -eq 1 -and $lastmsg -match 'Smart App Control' -and (Get-Sha "$g\CrossplayNetLib.dll") -eq $orig['CrossplayNetLib.dll'] -and -not (Test-Path "$g\ronfix\loader-check.dll")) "loader Windows would refuse: not installed, the game keeps its own file ($lastmsg)"
		$code = Run @('--install', "`"$g`"", '--no-shortcut')
		Check ($code -eq 0 -and (Get-Sha "$g\CrossplayNetLib.dll") -eq (Get-Sha "$rel\CrossplayNetLib.dll")) 'loader allowed again: installs'
	}

	# files that are already right are not written again: Smart App Control judges a rewritten DLL afresh, even when
	# its bytes did not change (it blocked a rewritten dssl.dll on 2026-11-27). ronfix\RoN-Fix.exe is not measured:
	# CopyFile keeps the source's time stamp, so a rewrite would not show.
	$same = 'CrossplayNetLib.dll', 'ronfix-core.dll', 'ronfix-update.dll', 'dssl.dll', 'ronfix\version.txt'
	$before = @{}; foreach ($f in $same) { $before[$f] = (Get-Item "$g\$f").LastWriteTimeUtc.Ticks }
	Start-Sleep -Milliseconds 1100
	$notes = "$g\ronfix\starts.txt", "$g\ronfix\core-skip.txt", "$g\ronfix\core-loading.txt" # what keeps IRoN out of the game after crashes at the start
	foreach ($f in $notes) { [IO.File]::WriteAllText($f, 'x') }
	$code = Run @('--install', "`"$g`"", '--no-shortcut')
	$touched = @($same | Where-Object { (Get-Item "$g\$_").LastWriteTimeUtc.Ticks -ne $before[$_] })
	Check ($code -eq 0 -and $touched.Count -eq 0) "install again: identical files left untouched (written again: $($touched -join ', '))"
	Check (@($notes | Where-Object { Test-Path $_ }).Count -eq 0) 'install again: IRoN is switched on, whatever kept it out of the game before'

	# 0.13 dropped better graphics: every install removes what 0.12 put in, and nothing else
	# ReShade 6.8.0's own ReShade32.dll, as 0.12 installed it (RONFIX_RESHADE32 = its path, if it is somewhere else)
	$reshade = if ($env:RONFIX_RESHADE32) { $env:RONFIX_RESHADE32 } else { Join-Path $env:USERPROFILE 'Tools\downloads\reshade-6.8.0\extracted\ReShade32.dll' }
	if (Test-Path $reshade) {
		$gfx = 'reshade-shaders\Shaders\SweetFX\SMAA.fx', 'reshade-shaders\Shaders\SweetFX\SMAA.fxh', 'reshade-shaders\Shaders\SweetFX\CAS.fx',
			'reshade-shaders\Shaders\SweetFX\Vibrance.fx', 'reshade-shaders\Shaders\SweetFX\Curves.fx', 'reshade-shaders\Shaders\SweetFX\Levels.fx',
			'reshade-shaders\Shaders\ReShade.fxh', 'reshade-shaders\Shaders\ReShadeUI.fxh', 'ronfix-graphics-subtle.ini', 'ronfix-graphics-strong.ini',
			'ReShade.ini', 'ReShade.log', 'ronfix\graphics.txt'
		function Put012 {
			New-Item -ItemType Directory -Force "$g\reshade-shaders\Shaders\SweetFX" | Out-Null
			foreach ($f in $gfx) { Set-Content "$g\$f" 'from 0.12' }
			Copy-Item $reshade "$g\dxgi.dll"
		}
		Put012
		Set-Content "$g\reshade-shaders\Shaders\Mine.fx" 'the player''s own shader'
		# the updater moves a dxgi.dll the game has loaded to this place (proxy/graphics012.h): the setup clears it too
		New-Item -ItemType Directory -Force "$g\ronfix\previous" | Out-Null
		Set-Content "$g\ronfix\previous\dxgi-reshade.dll" 'moved here by the updater'
		$code = Run @('--install', "`"$g`"", '--no-shortcut', '--graphics', 'strong')
		$left = @($gfx + 'dxgi.dll', 'ronfix\previous\dxgi-reshade.dll' | Where-Object { Test-Path "$g\$_" })
		Check ($code -eq 0 -and $left.Count -eq 0 -and $lastmsg -match 'Better graphics \(ReShade\) from RoN-Fix 0.12 was removed') "graphics: 0.12's ReShade removed by the install, --graphics ignored (left: $($left -join ', '))"
		Check ((Get-Content "$g\reshade-shaders\Shaders\Mine.fx") -eq 'the player''s own shader' -and -not (Test-Path "$g\reshade-shaders\Shaders\SweetFX")) "graphics: the player's own shader (and its folders) kept, empty folders gone"
		Remove-Item -Recurse -Force "$g\reshade-shaders"
		$code = Run @('--install', "`"$g`"", '--no-shortcut')
		Check ($code -eq 0 -and $lastmsg -notmatch 'Better graphics') 'graphics: nothing to remove -> no word about it'
		Put012
		Set-Content "$g\dxgi.dll" 'somebody else''s add-on'
		$code = Run @('--install', "`"$g`"", '--no-shortcut')
		Check ($code -eq 0 -and (Get-Content "$g\dxgi.dll") -eq 'somebody else''s add-on' -and -not (Test-Path "$g\ReShade.ini")) "graphics: another add-on's dxgi.dll is never deleted"
		Remove-Item "$g\dxgi.dll"
		Put012
	} else { "SKIP graphics removal tests: $reshade not found" }

	if ($Dll) {
		# the Start menu entry, in a scratch folder: it is called IRoN, and an entry under the old name (RoN-Fix, up
		# to 0.15) is renamed, never left as a second one. The installed app keeps its file name.
		$sm = Join-Path $g 'startmenu'; New-Item -ItemType Directory $sm | Out-Null
		$app = "$g\ronfix\RoN-Fix.exe"
		function Links { @(Get-ChildItem $sm -Filter *.lnk | Sort-Object Name | ForEach-Object { $_.Name }) -join ',' }
		function LinkTo($l) { (New-Object -ComObject WScript.Shell).CreateShortcut($l).TargetPath }
		[S.T]::setup_test_shortcut($sm, $app, 0)
		Check ((Links) -eq 'IRoN.lnk' -and (LinkTo "$sm\IRoN.lnk") -eq $app) "Start menu: an install writes one entry, IRoN, to ronfix\RoN-Fix.exe ($(Links))"
		$il = (New-Object -ComObject WScript.Shell).CreateShortcut("$sm\IRoN.lnk").IconLocation
		Check ($il -eq "$app,0") "Start menu: the entry names the app's own icon, so Windows does not show a cached old one ($il)"
		# as 0.15 left it: an entry called RoN-Fix; an update has replaced the app since
		Rename-Item "$sm\IRoN.lnk" 'RoN-Fix.lnk'
		[S.T]::setup_test_shortcut($sm, "$g\IRoN-Setup.exe", 1)
		Check ((Links) -eq 'RoN-Fix.lnk') "Start menu: a downloaded setup that is only opened leaves the old entry alone ($(Links))"
		[S.T]::setup_test_shortcut($sm, $app, 1)
		Check ((Links) -eq 'IRoN.lnk' -and (LinkTo "$sm\IRoN.lnk") -eq $app) "Start menu: the installed app, started after an update, renames the RoN-Fix entry to IRoN ($(Links))"
		Copy-Item "$sm\IRoN.lnk" "$sm\RoN-Fix.lnk"
		[S.T]::setup_test_shortcut($sm, $app, 0)
		Check ((Links) -eq 'IRoN.lnk') "Start menu: an install with both entries there leaves one, IRoN ($(Links))"
		# a test build of 0.16 called the entry Accord (never released): renamed the same way, and removed when IRoN is there
		Rename-Item "$sm\IRoN.lnk" 'Accord.lnk'
		[S.T]::setup_test_shortcut($sm, $app, 1)
		Check ((Links) -eq 'IRoN.lnk' -and (LinkTo "$sm\IRoN.lnk") -eq $app) "Start menu: an entry called Accord (0.16 test builds) becomes IRoN ($(Links))"
		Copy-Item "$sm\IRoN.lnk" "$sm\Accord.lnk"
		[S.T]::setup_test_shortcut($sm, $app, 0)
		Check ((Links) -eq 'IRoN.lnk') "Start menu: IRoN and Accord both there: one entry, IRoN ($(Links))"
		Remove-Item "$sm\IRoN.lnk"
		[S.T]::setup_test_shortcut($sm, $app, 1)
		Check ((Links) -eq '') "Start menu: no entry (the player removed it) = the app makes none when it starts ($(Links))"
		Remove-Item -Recurse -Force $sm

		# the "Banned players" window: list and unban (setup/bans.c), on the file format the core writes and reads
		$bf = "$g/ronfix-bans.txt"
		function Bans { $sb = New-Object System.Text.StringBuilder 8192; $n = [S.T]::setup_test_bans_list($g, $sb, 8192); $script:banlist = $sb.ToString(); $n }
		function BanBytes([string]$t) { [Text.Encoding]::UTF8.GetBytes($t) }
		Remove-Item $bf -ErrorAction SilentlyContinue
		Check ((Bans) -eq 0 -and $banlist -eq '') 'bans: no ronfix-bans.txt = nobody banned'
		# what the core writes (entity id + Steam ID, UTF-8 name), hand edits: LF only, Steam ID alone, a second line
		# for Bob, a note, a broken id, a last line without a line end
		$L = @("# my ban list`r`n", "3545F0E8065EBCDC 76561198000000001  # Bob, banned 2026-11-20`r`n",
			"AAAABBBBCCCCDDDD  # Zo$([char]0xEB) spams ready, banned 2026-11-21`r`n", "76561198000000003`n", "# note in the middle`r`n",
			"76561198000000001  # Bob again, by hand`r`n", "765611980000000  # 15 digits: no id`r`n", "eeeeffff00001111 # Carl, banned 2026-11-22")
		[IO.File]::WriteAllBytes($bf, (BanBytes ($L -join '')))
		$n = Bans; $rows = $banlist.TrimEnd("`n") -split "`n"
		Check ($n -eq 5 -and $rows[0] -eq "Bob`t2026-11-20`t3545F0E8065EBCDC 76561198000000001" -and $rows[1] -eq "Zo$([char]0xEB) spams ready`t2026-11-21`tAAAABBBBCCCCDDDD" -and $rows[2] -eq "76561198000000003`t`t76561198000000003" -and $rows[3] -eq "Bob again, by hand`t`t76561198000000001" -and $rows[4] -eq "Carl`t2026-11-22`teeeeffff00001111") "bans: 5 listed with name and date, the broken id is no ban ($($banlist -replace "`n", ' | '))"
		$code = [S.T]::setup_test_bans_unban($g, 0)
		$want = $L[0] + $L[2] + $L[3] + $L[4] + $L[6] + $L[7]
		Check ($code -eq 0 -and [Text.Encoding]::UTF8.GetString([IO.File]::ReadAllBytes($bf)) -ceq $want -and (Bans) -eq 3) 'bans: unban Bob removes both of his lines (same Steam ID), every other byte stays'
		$code = [S.T]::setup_test_bans_unban($g, 2)
		$want = $L[0] + $L[2] + $L[3] + $L[4] + $L[6]
		Check ($code -eq 0 -and [Text.Encoding]::UTF8.GetString([IO.File]::ReadAllBytes($bf)) -ceq $want -and (Bans) -eq 2) 'bans: unban the last line (no line end)'
		$h = [IO.File]::Open($bf, 'Open', 'Read', 'ReadWrite')  # how the game holds it while reading (no delete sharing)
		try { $code = [S.T]::setup_test_bans_unban($g, 0) } finally { $h.Close() }
		Check ($code -eq 2 -and [Text.Encoding]::UTF8.GetString([IO.File]::ReadAllBytes($bf)) -ceq $want -and -not (Test-Path "$bf.new")) 'bans: file held open the whole time -> "not changed" message, file untouched'
		[void][S.T]::setup_test_bans_unban($g, 0); $code = [S.T]::setup_test_bans_unban($g, 0)
		Check ($code -eq 0 -and -not (Test-Path $bf) -and (Bans) -eq 0) 'bans: last ban gone -> the file is deleted (comments and the broken id with it)'
		# PlayFab ids without leading zeros (15 hex digits for 6% of players, as short as one) are ids; a Steam ID cut
		# short is not
		[IO.File]::WriteAllBytes($bf, (BanBytes "ABCDEF012345678  # Dee, banned 2026-11-23`r`nF  # Eve, banned 2026-11-24`r`n765611980000000  # cut short`r`n"))
		$n = Bans; $rows = $banlist.TrimEnd("`n") -split "`n"
		Check ($n -eq 2 -and $rows[0] -eq "Dee`t2026-11-23`tABCDEF012345678" -and $rows[1] -eq "Eve`t2026-11-24`tF") "bans: 15- and 1-digit PlayFab ids are listed, a Steam ID cut short is not ($($banlist -replace "`n", ' | '))"
		Remove-Item $bf -ErrorAction SilentlyContinue
		[IO.File]::WriteAllBytes($bf, (BanBytes (('3545F0E8065EBCDC  # ' + ('x' * 80) + "`r`n") * 900)))
		$before = Get-Sha $bf
		Check ((Bans) -eq -1 -and [S.T]::setup_test_bans_unban($g, 0) -eq 1 -and (Get-Sha $bf) -eq $before) 'bans: a file over 64 KB is left alone (edit it in Notepad)'
		Remove-Item $bf
	}

	# the art and sound packs the setup downloads (setup/packs.c): a signed list, then each pack's files checked before
	# they are written; the test packs are synthetic (tools/make-pack-test.py), the key is this script's own
	if ($Dll) {
		$pk = Join-Path (Split-Path $PSScriptRoot) 'setup\tests\packs'
		$dl = Join-Path ([IO.Path]::GetTempPath()) ('ronfix-packs-test-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
		New-Item -ItemType Directory $dl | Out-Null
		Copy-Item "$pk\test-1.irpk", "$pk\bad-1.irpk" $dl
		$key = [Security.Cryptography.CngKey]::Create([Security.Cryptography.CngAlgorithm]::ECDsaP256)
		$pub = $key.Export([Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)
		$ecdsa = New-Object Security.Cryptography.ECDsaCng $key
		$ecdsa.HashAlgorithm = [Security.Cryptography.CngAlgorithm]::Sha256
		function PackList($lines) { $b = [Text.Encoding]::UTF8.GetBytes(($lines -join "`n") + "`n"); [IO.File]::WriteAllBytes("$dl\packs.txt", $b); [IO.File]::WriteAllBytes("$dl\packs.txt.sig", $ecdsa.SignData($b)) }
		function PackLine($v, $file) { $f = Get-Item "$dl\$file"; "art $v $($f.Length) $((Get-FileHash $f.FullName).Hash.ToLower()) art-$v/$file Test pack" }
		$want = Get-Content "$pk\test-1.txt" | Where-Object { $_ } | ForEach-Object { $a = $_ -split ' '; [pscustomobject]@{ F = Join-Path $g ($a[0] -replace '/', '\'); N = [long]$a[1]; H = $a[2] } }
		function PackFilesOk { foreach ($w in $want) { if (-not (Test-Path $w.F) -or (Get-Item $w.F).Length -ne $w.N -or (Get-FileHash $w.F).Hash.ToLower() -ne $w.H) { return $false } }; $true }
		function PackFilesGone { foreach ($w in $want) { if (Test-Path $w.F) { return $false } }; -not (Test-Path "$g\ronfix\packs\art.txt") }

		PackList @('# test', (PackLine 1 'test-1.irpk'))
		$n = [S.T]::setup_test_packs($g, $dl, $pub, 0)
		Check ($n -eq 1 -and (PackFilesOk) -and (Get-Content "$g\ronfix\packs\art.txt")[0] -eq 'version 1') "packs: a signed list and its pack: every file written as listed (FLAC sounds as WAV, stored files as they are) ($n)"
		Check ([S.T]::setup_test_packs($g, $dl, $pub, 0) -eq 0 -and (PackFilesOk)) 'packs: the same version again: nothing to do'
		[IO.File]::WriteAllBytes("$dl\packs.txt.sig", (New-Object byte[] 64))
		Check ([S.T]::setup_test_packs($g, $dl, $null, 0) -eq -30) 'packs: a list without a good signature (IRoN''s keys) is refused'
		PackList @((PackLine 2 'test-1.irpk') -replace ' [0-9a-f]{64} ', (' ' + ('0' * 64) + ' '))
		Check ([S.T]::setup_test_packs($g, $dl, $pub, 0) -eq -31 -and (PackFilesOk)) 'packs: a pack that does not match its list is refused, the installed one stays'
		PackList @((PackLine 2 'bad-1.irpk'))
		$n = [S.T]::setup_test_packs($g, $dl, $pub, 0)
		Check ($n -eq -14 -and (PackFilesGone) -and -not (Test-Path (Join-Path (Split-Path $g) 'evil.txt')) -and -not (Test-Path "$g\evil.txt")) "packs: a pack with a name outside ronfix\hires / ronfix\sounds is refused, nothing of it left ($n)"
		PackList @((PackLine 1 'test-1.irpk'))
		[void][S.T]::setup_test_packs($g, $dl, $pub, 0)
		Check ((PackFilesOk) -and [S.T]::setup_test_packs($g, $dl, $pub, 1) -eq 0 -and (PackFilesGone)) 'packs: unticked: exactly the files the pack wrote are removed'
		[void][S.T]::setup_test_packs($g, $dl, $pub, 0)  # in place for the restore below
		Remove-Item $dl -Recurse -Force
	}

	# a taunt pack from the player's own .zip (setup/taunts.c). The sounds here are made up: a RIFF header and a tag
	if ($Dll) {
		Add-Type -AssemblyName System.IO.Compression
		$td = Join-Path ([IO.Path]::GetTempPath()) ('ronfix-taunt-test-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
		New-Item -ItemType Directory $td | Out-Null
		function Wav([string]$tag) { $b = New-Object byte[] 400; [Text.Encoding]::ASCII.GetBytes('RIFF').CopyTo($b, 0); [Text.Encoding]::ASCII.GetBytes('WAVE').CopyTo($b, 8); [Text.Encoding]::ASCII.GetBytes($tag).CopyTo($b, 44); , $b }
		function Zip($file, $entries) { # name, bytes, name, bytes, ...
			$fs = [IO.File]::Create("$td\$file"); $za = New-Object IO.Compression.ZipArchive $fs, ([IO.Compression.ZipArchiveMode]::Create)
			for ($i = 0; $i -lt $entries.Count; $i += 2) { $s = $za.CreateEntry($entries[$i]).Open(); $s.Write($entries[$i + 1], 0, $entries[$i + 1].Length); $s.Dispose() }
			$za.Dispose(); $fs.Dispose()
		}
		function Taunts($zip, $cancel = 0) { $sb = New-Object System.Text.StringBuilder 2048; $n = [S.T]::setup_test_taunts($g, $(if ($zip) { "$td\$zip" } else { [NullString]::Value }), $cancel, $sb, 2048); $script:tmsg = $sb.ToString(); $n }
		function TauntIs($num, $tag) { $f = "$g\ronfix\taunts\$num.wav"; (Test-Path $f) -and [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($f), 44, $tag.Length) -eq $tag }
		function TauntList { [Text.Encoding]::UTF8.GetString([IO.File]::ReadAllBytes("$g\ronfix\taunts\taunts.txt")) }
		$tdir = "$g\ronfix\taunts"

		# names alone: the number in front, the text from the rest; not a taunt: 50, 1000, no number, a folder's number, no RIFF
		Zip 'plain.zip' @('rob/', (New-Object byte[] 0), 'rob/102 haha_you.wav', (Wav 'A102'), 'rob/465 first.wav', (Wav 'A465'), 'rob/465 second.wav', (Wav 'B465'), 'rob/880 - Don''t be  alarmed.WAV', (Wav 'A880'),
			'999.wav', (Wav 'A999'), '50 no.wav', (Wav 'A50'), '1000 no.wav', (Wav 'A1000'), 'none.wav', (Wav 'Anone'), '300/x.wav', (Wav 'A300'), '301 text.wav', ([Text.Encoding]::ASCII.GetBytes('not a sound' * 10)), '../../302 up.wav', (Wav 'A302'))
		$n = Taunts 'plain.zip'
		Check ($n -eq 5 -and (TauntIs 102 'A102') -and (TauntIs 465 'B465') -and (TauntIs 880 'A880') -and (TauntIs 999 'A999') -and (TauntIs 302 'A302') -and @(Get-ChildItem $tdir).Count -eq 6 -and -not (Test-Path "$g\ronfix\taunts.new")) "taunts: each numbered .wav from 101 to 999 becomes ronfix\taunts\<number>.wav, of two the last one; nothing else is written ($n)"
		Check ((TauntList) -ceq "102`thaha you`r`n302`tup`r`n465`tsecond`r`n880`tDon't be alarmed`r`n999`tTaunt 999`r`n" -and $tmsg -match '5 taunts' -and $tmsg -match 'same taunts') "taunts: without a list the texts come from the names ($((TauntList) -replace "`r`n", ' | '))"

		# with the pack's own list next to the .zip: its file and text count, also where its name has a blank too many; an
		# entry about another file (the game's own list) does not
		$xml = '<?xml version="1.0" encoding="UTF-8"?><ROOT><TAUNTS><TAUNT index="1" file=".\sounds\taunts\yes-3.wav"><STRING>Yes.</STRING></TAUNT>' +
			'<TAUNT index="102" file=".\sounds\taunts\rob\102 haha_you.wav " id="" volume="255"><STRING>Ha &amp; &#34;ha&quot; caf' + [char]0xE9 + '</STRING></TAUNT>' +
			'<TAUNT index="465" file=".\sounds\taunts\rob\465 FIRST.wav"><STRING>' + "`r`n  " + ('long ' * 40) + '</STRING></TAUNT>' +
			'<TAUNT index="880" file=".\sounds\taunts\no-2.wav"><STRING>No.</STRING></TAUNT><TAUNT index="700" file="none.wav"><STRING>named</STRING></TAUNT>' +
			'<TAUNT index="5000" file="50 no.wav"><STRING>x</STRING></TAUNT></TAUNTS></ROOT>'
		[IO.File]::WriteAllText("$td\sound.xml", $xml, (New-Object Text.UTF8Encoding $false))
		$n = Taunts 'plain.zip'; $l = (TauntList) -split "`r`n"
		Check ($n -eq 6 -and (TauntIs 465 'A465') -and (TauntIs 700 'Anone') -and $l[0] -ceq ("102`tHa & `"ha`" caf" + [char]0xE9) -and $l[2].StartsWith("465`tlong long") -and $l[2].EndsWith('...') -and $l[2].Length -le 104 -and $l[3] -ceq "700`tnamed" -and $l[4] -ceq "880`tDon't be alarmed") "taunts: the pack's sound.xml next to the .zip names the files and texts ($($l -join ' | '))"
		# the same list as Windows-1252 and inside the .zip
		Remove-Item "$td\sound.xml"
		Zip 'listed.zip' @('rob/sound.xml', ([Text.Encoding]::GetEncoding(1252).GetBytes($xml)), 'rob/102 haha_you.wav', (Wav 'C102'))
		$n = Taunts 'listed.zip'
		Check ($n -eq 1 -and (TauntIs 102 'C102') -and (TauntList) -ceq ("102`tHa & `"ha`" caf" + [char]0xE9 + "`r`n") -and @(Get-ChildItem $tdir).Count -eq 2) 'taunts: a list inside the .zip counts as well; a new pack replaces the old one whole'

		# what cannot be used leaves the pack that is there alone
		[IO.File]::WriteAllBytes("$td\bad.zip", (Wav 'no zip')); Zip 'none.zip' @('readme.txt', (Wav 'x'), 'yes.wav', (Wav 'x'))
		$b = [IO.File]::ReadAllBytes("$td\listed.zip"); $at = [Text.Encoding]::ASCII.GetString($b).IndexOf('haha_you.wav') + 14; $b[$at] = $b[$at] -bxor 0x55; $b[$at + 3] = $b[$at + 3] -bxor 0x55; [IO.File]::WriteAllBytes("$td\damaged.zip", $b)
		$r = @('bad.zip', 'none.zip', 'damaged.zip', 'missing.zip' | ForEach-Object { Taunts $_ }) + (Taunts 'plain.zip' 1)
		Check (($r -join ' ') -eq '-61 -62 -62 -60 -64' -and (TauntIs 102 'C102') -and @(Get-ChildItem $tdir).Count -eq 2 -and -not (Test-Path "$g\ronfix\taunts.new")) "taunts: no .zip, no taunts in it, a damaged one, none at all, Cancel: refused, the old pack stays ($($r -join ' '))"

		# removed by the button: exactly these names, the player's own file in the folder stays
		[IO.File]::WriteAllText("$g\ronfix\sound-ronfix.xml", 'x'); [IO.File]::WriteAllText("$g\ronfix\sound-ronfix.xml.7", 'x'); [IO.File]::WriteAllText("$tdir\mine.txt", 'mine')
		$n = Taunts $null
		Check ($n -eq 0 -and @(Get-ChildItem $tdir).Count -eq 1 -and (Test-Path "$tdir\mine.txt") -and -not (Test-Path "$g\ronfix\sound-ronfix.xml") -and -not (Test-Path "$g\ronfix\sound-ronfix.xml.7") -and (Test-Path "$td\plain.zip")) 'taunts: removed: the sounds, the list and the copies of the game''s list; the player''s own file and .zip stay'
		Remove-Item "$tdir\mine.txt"
		# the hosted pack, as the setup's box installs it once downloaded: a signed list and the .zip it names
		$pk = New-Object Security.Cryptography.ECDsaCng 256; $pk.HashAlgorithm = [Security.Cryptography.CngAlgorithm]::Sha256
		$tpub = $pk.Key.Export([Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)
		function TauntList2($v, $sha, $key) { $b = [Text.Encoding]::ASCII.GetBytes("taunts $v $((Get-Item "$td\Rise-of-Babel-taunts.zip").Length) $sha taunts-1/Rise-of-Babel-taunts.zip Rise of Babel taunts`n"); [IO.File]::WriteAllBytes("$td\taunts.txt", $b); [IO.File]::WriteAllBytes("$td\taunts.txt.sig", $key.SignData($b)) }
		Copy-Item "$td\plain.zip" "$td\Rise-of-Babel-taunts.zip"
		$tsha = (Get-FileHash "$td\Rise-of-Babel-taunts.zip").Hash.ToLower(); $v = 0
		TauntList2 1 $tsha $pk
		$n = [S.T]::setup_test_taunt_pack($g, $td, $tpub, [ref]$v); $n2 = [S.T]::setup_test_taunt_pack($g, $td, $tpub, [ref]$v)
		Check ($n -eq 5 -and $n2 -eq 5 -and $v -eq 1 -and (Get-Content "$tdir\pack.txt") -eq 'taunts 1' -and (TauntIs 102 'A102')) "taunts: the hosted pack its signed list names goes in with its version; the same version again changes nothing ($n $n2 $v)"
		TauntList2 2 ('0' * 64) $pk
		$n = [S.T]::setup_test_taunt_pack($g, $td, $tpub, [ref]$v)
		$other = New-Object Security.Cryptography.ECDsaCng 256; $other.HashAlgorithm = [Security.Cryptography.CngAlgorithm]::Sha256
		TauntList2 2 $tsha $other
		$n2 = [S.T]::setup_test_taunt_pack($g, $td, $tpub, [ref]$v)
		Check ($n -eq -31 -and $n2 -eq -30 -and $v -eq 1) "taunts: a pack that does not match its list, or a list without the right signature, is refused; version 1 stays ($n $n2)"
		[IO.File]::WriteAllText("$g\ronfix\sound-ronfix.xml", 'x')  # in place for the restore below
		$code = Run @('--install', "`"$g`"", '--no-shortcut')
		Check ($code -eq 0 -and (TauntIs 102 'A102')) 'taunts: an install over it (an update) keeps the pack'
		Remove-Item $td -Recurse -Force
	}

	# problem reports (setup/report.c): the game's order next to the app, the switch, the sentence for each result
	if ($Dll) {
		$rf = "$g\ronfix\report.txt"
		function Order($text, $age = 0) {
			if ($null -ne $text) { [IO.File]::WriteAllText($rf, $text); (Get-Item $rf).LastWriteTimeUtc = [DateTime]::UtcNow.AddSeconds(-$age) }
			$sb = New-Object System.Text.StringBuilder 64; $n = [S.T]::setup_test_report(0, "$g\ronfix\RoN-Fix.exe", 0, 0, $sb, 64); "$n $sb $(Test-Path $rf)"
		}
		$r = @('menu', "mark`r`n", 'crash' | ForEach-Object { Order $_ })
		Check (($r -join ', ') -eq '1 menu False, 1 mark False, 1 crash False') "report: the game's order is read once and taken away ($($r -join ', '))"
		$r = @((Order 'menu' 600), (Order 'menu' -600), (Order 'format c:'), (Order ''), (Order $null))
		Check (@($r | Where-Object { $_ -notmatch '^0 .*False$' }).Count -eq 0) "report: an old order, one from the future, another word, an empty file, none: nothing opens ($($r -join ', '))"
		$sb = New-Object System.Text.StringBuilder 900; $keep = [IO.File]::ReadAllBytes("$g\ronfix.ini"); $asked = @()
		foreach ($v in "[report]`r`nEnabled=1`r`n", "[report]`r`nEnabled=0`r`n", "[net]`r`nx=1`r`n") { [IO.File]::WriteAllText("$g\ronfix.ini", $v); $asked += [S.T]::setup_test_report(1, $g, 0, 0, $sb, 900) }
		[IO.File]::WriteAllBytes("$g\ronfix.ini", $keep)
		$out = if ((Get-Content (Join-Path $PSScriptRoot '..\proxy\report_on.h') -Raw) -match '(?m)^#define REPORT_SHIPPED 1') { 1 } else { 0 }
		Check (($asked -join ' ') -eq "1 0 $out") "report: the question at Restore follows [report] Enabled, and what this version ships when the key is missing ($($asked -join ' '))"
		$words = foreach ($k in 1..4) { foreach ($kept in 0, 1) { [void][S.T]::setup_test_report(2, $g, $k, $kept, $sb, 900); $sb.ToString() } }
		Check (@($words | Where-Object { $_.Length -lt 60 -or $_.Length -gt 420 }).Count -eq 0 -and @($words | Where-Object { $_ -match 'Nothing is lost' }).Count -ge 3) 'report: every result has its sentence, whole'
	}

	# what the interface size leaves: the art pack the player unzipped, its readme, IRoN's Options copies; plus one
	# file of the player's own in the pack's folder, which must stay (and the folder with it)
	$hi = "$g\ronfix\hires"; New-Item -ItemType Directory "$hi\cursors" -Force | Out-Null
	$art = @("$hi\index.txt", "$hi\sc_main_cursor.rgba.x", "$hi\CTW-longbanner.rgba.x", "$hi\cursors\101.cur", "$hi\cursors\101@24.cur",
	         "$g\IRoN-interface-art-README.txt", "$g\ronfix\optionswin-ronfix.xml", "$g\ronfix\help-ronfix.xml",
	         "$g\ronfix\game-wrote-help.xml", "$g\ronfix\game-wrote-string_lookup.xml")
	foreach ($f in $art) { [IO.File]::WriteAllText($f, 'x') }
	[IO.File]::WriteAllText("$hi\my-notes.txt", 'mine')
	# the new look's files: its two programs, the fetched art, its folders
	foreach ($d in 'front', 'ui-sounds', 'match', 'pending') { New-Item -ItemType Directory "$g\ronfix\$d" -Force | Out-Null }
	$look = @('ronfix-front.dll', 'ronfix-match.dll') + @('land.irl', 'build.irb', 'units.iru', 'units.iru.new', 'menus.irf', 'battle.irf', 'front\a b.jpg', 'ui-sounds\index.txt', 'match\list.txt', 'pending\art-0123.part' | ForEach-Object { "ronfix\$_" }) | ForEach-Object { "$g\$_" }
	foreach ($f in $look) { [IO.File]::WriteAllText($f, 'x') }

	$code = Run @('--restore', "`"$g`"", '--no-shortcut') # or the player's real Steam shortcuts get Steam's icon back
	Check ($code -eq 0) "restore: exit 0 ($lastmsg)"
	$left = @($art | Where-Object { Test-Path $_ })
	Check ($left.Count -eq 0 -and -not (Test-Path "$hi\cursors") -and (Test-Path "$hi\my-notes.txt")) "restore: the art pack, its readme and IRoN's Options copies removed; the player's own file stays ($($left -join ', '))"
	$left = @($look | Where-Object { Test-Path $_ })
	Check ($left.Count -eq 0 -and -not (Test-Path "$g\ronfix\front") -and -not (Test-Path "$g\ronfix\match") -and -not (Test-Path "$g\ronfix\ui-sounds")) "restore: the new look's files and folders are removed ($($left -join ', '))"
	if ($Dll) { Check ((PackFilesGone) -and -not (Test-Path "$g\ronfix\sounds")) 'restore: the packs the setup installed are removed too' }
	if ($Dll) { Check (-not (Test-Path "$g\ronfix\taunts") -and -not (Test-Path "$g\ronfix\sound-ronfix.xml")) 'restore: the taunt pack is removed too' }
	Remove-Item "$hi\my-notes.txt"; Remove-Item $hi
	$same = $true; foreach ($f in $orig.Keys) { if ((Get-Sha "$g\$f") -ne $orig[$f]) { $same = $false; "  differs: $f" } }
	Check $same 'restore: riseofnations.exe, patriots.exe, CrossplayNetLib.dll, dssl.dll byte for byte the originals'
	Check (-not (Test-Path "$g\CrossplayNetLib_orig.dll") -and -not (Test-Path "$g\ronfix-core.dll") -and -not (Test-Path "$g\ronfix-update.dll") -and -not (Test-Path "$g\ronfix\version.txt") -and -not (Test-Path "$g\dxgi.dll") -and -not (Test-Path "$g\reshade-shaders")) 'restore: no RoN-Fix code (and no graphics) left in the game folder'

	# a game stuck in the background (2026-12-01: a friend's setup said "running" while his Task Manager showed no game):
	# a process named riseofnations.exe without any window, made from a copy of Windows' ping
	if (Get-Process riseofnations, patriots -ErrorAction SilentlyContinue) { 'SKIP stuck game: a real Rise of Nations is running' } else {
		$fake = Join-Path $g 'fakebin'; New-Item -ItemType Directory $fake | Out-Null
		Copy-Item "$env:WINDIR\System32\PING.EXE" "$fake\riseofnations.exe"
		$psi = New-Object Diagnostics.ProcessStartInfo "$fake\riseofnations.exe", '-n 120 127.0.0.1'
		$psi.UseShellExecute = $false; $psi.CreateNoWindow = $true; $psi.RedirectStandardOutput = $true
		$fp = [Diagnostics.Process]::Start($psi)
		try {
			Start-Sleep -Milliseconds 500
			$before = Get-Sha "$g\CrossplayNetLib.dll"
			$code = Run @('--install', "`"$g`"", '--no-shortcut')
			Check ($code -eq 1 -and $lastmsg -match 'in the background' -and $lastmsg -match 'Task Manager' -and (Get-Sha "$g\CrossplayNetLib.dll") -eq $before) "stuck game: install refused, nothing changed, the message says where it runs and what to do ($lastmsg)"
			if ($Dll) {
				Check ([S.T]::setup_test_game(0) -eq 2) 'stuck game: a game process without a window counts as stuck, not as an open game'
				Check ([S.T]::setup_test_classify(0, 0, 0) -eq 0 -and [S.T]::setup_test_classify(1, 1, 0) -eq 1 -and [S.T]::setup_test_classify(2, 1, 0) -eq 1 -and
				       [S.T]::setup_test_classify(1, 0, 0) -eq 2 -and [S.T]::setup_test_classify(1, 2, 2) -eq 2) 'stuck game: open = a visible window that answers; no window, or only windows that do not answer = stuck'
				# game_end() ends every game process: only while the stand-in is the only one (a real game started meanwhile stays)
				if (@(Get-Process riseofnations, patriots -ErrorAction SilentlyContinue | Where-Object { $_.Id -ne $fp.Id }).Count) { 'SKIP stuck game end: a real Rise of Nations started meanwhile' } else {
					Check ([S.T]::setup_test_game(1) -eq 1 -and $fp.WaitForExit(5000) -and [S.T]::setup_test_game(0) -eq 0) 'stuck game: ended when the player says so, then not running'
				}
			}
		} finally { if (-not $fp.HasExited) { $fp.Kill() }; $fp.Dispose() }
	}

	# the Community Balance Patch (CBP): every Install takes it off the PC. The rules themselves are covered by
	# proxy\tests\cbpclean_tests.c; here the setup's part: a scratch Steam library (the Workshop's copy too), the
	# player's folders (LOCALAPPDATA and APPDATA point into the scratch folder meanwhile), the order with the 4 GB
	# setting, and what the setup says.
	$lib = "$g\lib\steamapps"; $c = "$lib\common\Rise of Nations"; $ws = "$lib\workshop\content\287450"
	$realLocal = $env:LOCALAPPDATA; $realRoam = $env:APPDATA
	function Put($path, $text) { New-Item -ItemType Directory -Force (Split-Path -Parent $path) | Out-Null; [IO.File]::WriteAllText($path, $text) }
	function Txt($path) { if (Test-Path -LiteralPath $path) { [IO.File]::ReadAllText($path) } else { $null } }
	try {
		$env:LOCALAPPDATA = "$g\local"; $env:APPDATA = "$g\roam"
		New-Item -ItemType Directory -Force $c, $env:LOCALAPPDATA, $env:APPDATA | Out-Null
		foreach ($f in $orig.Keys) { Copy-Item "$g\$f" $c }
		$marked = "<?xml version=`"1.0`"?>`r`n<ROOT>`r`n<!-- CBP Alpha 11 -->`r`n</ROOT>`r`n"
		$clean = "<?xml version=`"1.0`"?>`r`n<ROOT>`r`n<!-- the game's own -->`r`n</ROOT>`r`n"
		# CBP's setup (a .NET program: the CLR header's directory entry is set) in the launcher's place
		Move-Item "$c\patriots.exe" "$c\patriots.exe (original)"
		$pe = New-Object byte[] 512; $pe[0] = 0x4D; $pe[1] = 0x5A; $pe[0x3C] = 0x80; $pe[0x80] = 0x50; $pe[0x81] = 0x45
		$pe[0x98] = 0x0B; $pe[0x99] = 0x01; $pe[0x98 + 96 + 14 * 8 + 1] = 0x20
		[IO.File]::WriteAllBytes("$c\patriots.exe", $pe)
		foreach ($f in 'CBPLauncher.exe', 'CBPSetupGUI.exe', 'riseofnations_CBP.exe', 'CBP.delta', 'Data\CBPa11_help.xml', 'mods\Community Balance Patch\a.txt', 'CBP\logs\a.log') { Put "$c\$f" 'cbp' }
		Put "$c\version.txt" '2.11.00.00'; Put "$c\readme.txt" 'mine'; Put "$c\mods\OtherMod\z.txt" 'another mod'
		Put "$c\Data\help.xml" $marked; Put "$c\CBP\Original files\help.xml" $clean
		Put "$c\Data\unitrules.xml" $marked # changed by CBP, no clean copy
		$row = ' 0          "Community Balance/Bugfix Patch (CBP)"     1          {0}       No      0           0            76561198000000007   2287791153' + "`r`n" +
		       ' 1          "Some Other Mod"                           2          Yes       No      0           0            76561198000000001   1111111111' + "`r`n"
		[IO.File]::WriteAllText("$c\mods\mod-status.txt", ($row -f 'Yes'), (New-Object Text.UnicodeEncoding $false, $false))
		foreach ($f in '2287791153\CBPLauncher.exe', '2287791153\Community Balance Patch\Data\x.xml', '2528425253\CBPSetup.exe') { Put "$ws\$f" 'cbp' }
		Put "$ws\1111111111\a.txt" 'another mod'
		Put "$env:LOCALAPPDATA\MHLoppy\CBPLauncher.exe_Url_abc\0.6.9.5\user.config" 'cbp'
		$dat = "$env:APPDATA\Microsoft Games\Rise of Nations\PlayerProfile\Me.dat"
		Put $dat '<ROOT><LAST_GAME_NAME>#ICON169 my room</LAST_GAME_NAME></ROOT>'

		$code = Run @('--install', "`"$c`"", '--no-shortcut')
		Check ($code -eq 0 -and $lastmsg -match 'is installed' -and $lastmsg -match 'CBP\) was removed, but' -and $lastmsg -match 'verify') "CBP: installed, and the setup says that a file CBP changed has no clean copy ($lastmsg)"
		$left = @('CBPLauncher.exe', 'CBPSetupGUI.exe', 'riseofnations_CBP.exe', 'CBP.delta', 'version.txt', 'Data\CBPa11_help.xml', 'mods\Community Balance Patch', 'patriots.exe (original)' | Where-Object { Test-Path -LiteralPath "$c\$_" })
		Check ($left.Count -eq 0) "CBP: its files leave the game folder ($($left -join ', '))"
		Check ((Txt "$c\Data\help.xml") -eq $clean -and (Txt "$c\Data\unitrules.xml") -eq $marked -and (Test-Path "$c\CBP\Original files\help.xml")) 'CBP: a game file comes back from its backup; one without a clean copy stays, and so do the backups'
		Check ((Txt "$c\readme.txt") -eq 'mine' -and (Txt "$c\mods\OtherMod\z.txt") -eq 'another mod' -and (Txt "$ws\1111111111\a.txt") -eq 'another mod') 'CBP: the player''s own files and other mods stay, on the Workshop side too'
		Check (-not (Test-Path "$ws\2287791153") -and -not (Test-Path "$ws\2528425253")) 'CBP: both of its Workshop folders are gone'
		Check ([IO.File]::ReadAllText("$c\mods\mod-status.txt", [Text.Encoding]::Unicode) -eq ($row -f 'No ')) 'CBP: its row of the game''s mod list is off, the other mod''s row is unchanged'
		Check (-not (Test-Path "$env:LOCALAPPDATA\MHLoppy") -and (Txt $dat) -eq '<ROOT><LAST_GAME_NAME>my room</LAST_GAME_NAME></ROOT>') 'CBP: its settings and its icon in the player''s profile are gone'
		Check ((Laa "$c\patriots.exe") -and (SumOk "$c\patriots.exe") -and (Get-Item "$c\patriots.exe").Length -eq (Get-Item "$g\patriots.exe").Length) 'CBP: the game''s own launcher is back, with the 4 GB flag'

		# Steam's file check puts the last file right: the next install finishes, and the one after it has nothing to say
		Put "$c\Data\unitrules.xml" $clean
		$code = Run @('--install', "`"$c`"", '--no-shortcut')
		Check ($code -eq 0 -and $lastmsg -match 'CBP\) was removed from this PC' -and -not (Test-Path "$c\CBP")) "CBP: the next install removes its backups too ($lastmsg)"
		$code = Run @('--install', "`"$c`"", '--no-shortcut')
		Check ($code -eq 0 -and $lastmsg -match 'is installed' -and $lastmsg -notmatch 'CBP') "CBP: once it is gone, an install does not mention it ($lastmsg)"
		$code = Run @('--restore', "`"$c`"", '--no-shortcut')
		$same = $true; foreach ($f in $orig.Keys) { if ((Get-Sha "$c\$f") -ne $orig[$f]) { $same = $false; "  differs: $f" } }
		Check ($code -eq 0 -and $same) 'CBP: after a restore the game''s own files are byte for byte the originals, the launcher too'
	} finally { $env:LOCALAPPDATA = $realLocal; $env:APPDATA = $realRoam }

	# another game build: refused, nothing changed
	$b = [IO.File]::ReadAllBytes("$g\riseofnations.exe"); $e = [BitConverter]::ToInt32($b, 0x3C); $b[$e + 8] = $b[$e + 8] -bxor 1
	[IO.File]::WriteAllBytes("$g\riseofnations.exe", $b)
	$before = Get-Sha "$g\CrossplayNetLib.dll"
	$code = Run @('--install', "`"$g`"", '--no-shortcut')
	Check ($code -eq 1 -and (Get-Sha "$g\CrossplayNetLib.dll") -eq $before -and -not (Test-Path "$g\CrossplayNetLib_orig.dll")) "another game build: refused, nothing changed ($lastmsg)"
} finally {
	Remove-Item -Recurse -Force $g -ErrorAction SilentlyContinue
}
"setup: $passes passed, $fails failed"
exit $fails
