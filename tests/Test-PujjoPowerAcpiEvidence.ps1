# SPDX-License-Identifier: BSD-3-Clause
# Parse the actual script and compile the production helper, but never execute
# the collector or query the CI runner's firmware.
$ErrorActionPreference = 'Stop'
$tokens = $null
$errors = $null
$source = Join-Path $PSScriptRoot '..\scripts\ReadOnly-PujjoPowerAcpiEvidence.ps1'
$ast = [System.Management.Automation.Language.Parser]::ParseFile($source, [ref]$tokens, [ref]$errors)
if ($errors.Count -ne 0) { throw ($errors | Out-String) }
$code = @($ast.FindAll({
    param($node)
    $node -is [System.Management.Automation.Language.StringConstantExpressionAst] -and
    $node.Value.StartsWith('using System;')
}, $true))
if ($code.Count -ne 1) { throw 'Expected one embedded C# source block.' }
Add-Type -TypeDefinition $code[0].Value
[byte[]]$table = New-Object byte[] 36
[Array]::Copy([Text.Encoding]::ASCII.GetBytes('DSDT'), $table, 4)
[Array]::Copy([BitConverter]::GetBytes([uint32]36), 0, $table, 4, 4)
$sum = 0
foreach ($b in $table) { $sum = ($sum + $b) -band 255 }
$table[9] = [byte]((256 - $sum) -band 255)
[PujjoV17.TableReader]::Validate('DSDT', $table)
function Reject([string]$name, [byte[]]$bytes) {
    $rejected = $false
    try { [PujjoV17.TableReader]::Validate($name, $bytes) }
    catch { $rejected = $true }
    if (!$rejected) { throw 'Invalid synthetic ACPI table accepted.' }
}
Reject 'SSDT' $table
Reject 'DSDT' ([byte[]]@(1,2,3))
[byte[]]$badLength = $table.Clone()
$badLength[4] = 37
Reject 'DSDT' $badLength
[byte[]]$badChecksum = $table.Clone()
$badChecksum[35] = 1
Reject 'DSDT' $badChecksum
Write-Output 'PASS: PowerShell parser, production C# compilation, valid table and four rejection cases; no firmware access.'
