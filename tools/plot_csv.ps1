# Od CSV fajla iz tools\measure.cmd pravi PNG grafike i tabelu (prvi, prosek, maksimum, poslednji).
# Upotreba: powershell -ExecutionPolicy Bypass -File tools\plot_csv.ps1 docs\merenja\faza8_umdh.csv
# Radi u Windows PowerShell-u 5.1 (koristi .NET Framework grafikone).
param([Parameter(Mandatory = $true)][string]$Csv)

Add-Type -AssemblyName System.Windows.Forms.DataVisualization
Add-Type -AssemblyName System.Drawing

$file = Get-Item -LiteralPath $Csv
$rows = @(Import-Csv -LiteralPath $file.FullName)
if ($rows.Count -lt 2) { Write-Error "CSV nema dovoljno uzoraka."; exit 1 }

$columns = @($rows[0].PSObject.Properties.Name | Select-Object -Skip 1)
$culture = [Globalization.CultureInfo]::InvariantCulture
$base = Join-Path $file.DirectoryName $file.BaseName

function Get-Values($column) {
    foreach ($row in $rows) {
        $text = ([string]$row.$column).Trim().Replace(',', '.')
        $number = 0.0
        if ([double]::TryParse($text, [Globalization.NumberStyles]::Float, $culture, [ref]$number)) { $number }
    }
}

$table = @("| Counter | prvi | prosek | maksimum | poslednji |", "|---|---|---|---|---|")
foreach ($column in $columns) {
    $v = @(Get-Values $column)
    if ($v.Count -eq 0) { continue }
    $m = $v | Measure-Object -Average -Maximum
    # ime bez imena racunara: \\PC\Process(X)\Y  ->  Process(X)\Y
    $name = $column -replace '^\\\\[^\\]+\\', ''
    $table += "| {0} | {1:N1} | {2:N1} | {3:N1} | {4:N1} |" -f $name, $v[0], $m.Average, $m.Maximum, $v[-1]
}
$table | Set-Content -Encoding UTF8 -LiteralPath "$($base)_tabela.md"

# Jedan grafik po vrsti counter-a, sa linijom za svaki proces
$graphs = @{
    "cpu"     = "% Processor Time"
    "memorija" = "Private Bytes"
    "handle"  = "Handle Count"
    "niti"    = "Thread Count"
}
foreach ($key in $graphs.Keys) {
    $selected = @($columns | Where-Object { $_.EndsWith($graphs[$key]) })
    if ($selected.Count -eq 0) { continue }

    $chart = New-Object System.Windows.Forms.DataVisualization.Charting.Chart
    $chart.Width = 1200
    $chart.Height = 600
    $area = New-Object System.Windows.Forms.DataVisualization.Charting.ChartArea
    $area.AxisX.Title = "sekunde"
    $area.AxisY.Title = $graphs[$key]
    $area.AxisY.IsStartedFromZero = $true
    $chart.ChartAreas.Add($area)
    $chart.Legends.Add((New-Object System.Windows.Forms.DataVisualization.Charting.Legend))

    foreach ($column in $selected) {
        $label = if ($column -match 'Process\(([^)]+)\)') { $Matches[1] } else { $column }
        $series = New-Object System.Windows.Forms.DataVisualization.Charting.Series $label
        $series.ChartType = "Line"
        $series.BorderWidth = 2
        foreach ($value in @(Get-Values $column)) { [void]$series.Points.AddY($value) }
        $chart.Series.Add($series)
    }
    $chart.SaveImage("$($base)_$key.png", "Png")
    $chart.Dispose()
}
Write-Host "Gotovo: $($base)_tabela.md i PNG grafici."