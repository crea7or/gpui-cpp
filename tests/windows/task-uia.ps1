param([Parameter(Mandatory)][string]$Executable,
      [ValidateSet('automatic','hardware','warp')][string]$Mode='automatic')
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes
$settings = @{ FilePath=(Resolve-Path -LiteralPath $Executable).Path; PassThru=$true; WindowStyle='Normal' }
if ($Mode -ne 'automatic') { $settings.ArgumentList = "--$Mode" }
function Wait-ForEvidence([string]$Step,[scriptblock]$Probe) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    do {
        try {
            $found = & $Probe
            if ($found) { return $found }
        } catch [Windows.Automation.ElementNotAvailableException] {}
        Start-Sleep -Milliseconds 50
    } while ($timer.Elapsed.TotalSeconds -lt 6)
    throw "No evidence for $Step on $Mode"
}
function Find-TaskElement($Root,[string]$Name) {
    $condition = New-Object Windows.Automation.PropertyCondition([Windows.Automation.AutomationElement]::NameProperty,$Name)
    $Root.FindFirst([Windows.Automation.TreeScope]::Children,$condition)
}
function Invoke-TaskElement($Element) {
    $Element.GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern).Invoke()
}
$process = Start-Process @settings
try {
    $desktop = [Windows.Automation.AutomationElement]::RootElement
    $condition = New-Object Windows.Automation.PropertyCondition([Windows.Automation.AutomationElement]::ProcessIdProperty,$process.Id)
    $hosts = Wait-ForEvidence 'two task windows' {
        $matchesFound = @($desktop.FindAll([Windows.Automation.TreeScope]::Children,$condition) | Where-Object { $_.Current.Name -eq 'GPUI' })
        if ($matchesFound.Count -eq 2) { $matchesFound }
    }
    $primary,$peer = $hosts
    $button = Wait-ForEvidence 'counter' { Find-TaskElement $primary '+   Counter     0' }
    $edit = Wait-ForEvidence 'search' { Find-TaskElement $primary 'Search tasks' }
    if ($edit.Current.ControlType -ne [Windows.Automation.ControlType]::Edit -or
        $button.Current.ControlType -ne [Windows.Automation.ControlType]::Button) { throw 'Wrong task roles' }
    Invoke-TaskElement $button
    $null = Wait-ForEvidence 'shared counter' { Find-TaskElement $peer '+   Counter     1' }
    $scroll = $primary.GetCurrentPattern([Windows.Automation.ScrollPattern]::Pattern)
    $scroll.SetScrollPercent(-1,100)
    $row = Wait-ForEvidence 'virtual last row' { Find-TaskElement $primary 'Task 10000' }
    if ($row.Current.ControlType -ne [Windows.Automation.ControlType]::ListItem -or
        $row.Current.BoundingRectangle.Height -le 0) { throw 'Invalid last row' }
    $rowAction = $row.GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern)
    $rowAction.Invoke()
    $null = Wait-ForEvidence 'focus on Task 10000' { $row.Current.HasKeyboardFocus }
    $value = $edit.GetCurrentPattern([Windows.Automation.ValuePattern]::Pattern)
    $value.SetValue('Task 9999')
    # Task 9999 is also visible before filtering. Wait for the posted UIA
    # request and the new list snapshot before reading the document range.
    $null = Wait-ForEvidence 'filtered row' {
        $value.Current.Value -eq 'Task 9999' -and
        (Find-TaskElement $primary 'Task 9999') -and
        !(Find-TaskElement $primary 'Task 10000')
    }
    $null = Wait-ForEvidence 'search focus' { $edit.Current.HasKeyboardFocus }
    $doc = $edit.GetCurrentPattern([Windows.Automation.TextPattern]::Pattern).DocumentRange
    if ($doc.GetText(-1) -ne 'Task 9999') { throw 'Wrong search document' }
    $window = $primary.GetCurrentPattern([Windows.Automation.WindowPattern]::Pattern)
    $window.SetWindowVisualState([Windows.Automation.WindowVisualState]::Minimized)
    $null = Wait-ForEvidence 'minimize' { $window.Current.WindowVisualState -eq 'Minimized' }
    $null = Wait-ForEvidence 'offscreen search while minimized' { $edit.Current.IsOffscreen }
    if ($doc.GetBoundingRectangles().Length -ne 0 -or
        $edit.GetCurrentPattern([Windows.Automation.TextPattern]::Pattern).GetVisibleRanges().Length -ne 0) {
        throw 'Minimized text still has visible geometry'
    }
    $window.SetWindowVisualState([Windows.Automation.WindowVisualState]::Normal)
    $null = Wait-ForEvidence 'restore' { $window.Current.WindowVisualState -eq 'Normal' }
    $null = Wait-ForEvidence 'restored search geometry' {
        !$edit.Current.IsOffscreen -and $doc.GetBoundingRectangles().Length -gt 0
    }
    if ($value.Current.Value -ne 'Task 9999') { throw 'Lost search during minimize' }
    if (Find-TaskElement $primary 'Task 10000') { throw 'Filtered row still published' }
    try {
        $rowAction.Invoke()
        throw 'Removed provider remained usable'
    } catch [Windows.Automation.ElementNotAvailableException] {}
    $other = Find-TaskElement $peer 'Search tasks'
    if ($other.GetCurrentPattern([Windows.Automation.ValuePattern]::Pattern).Current.Value -ne '') { throw 'Filter leaked across windows' }
    $value.SetValue('')
    # Clearing preserves the visible anchor near the end. A new provider
    # for the same key must never revive the old provider.
    $null = Wait-ForEvidence 'restored last row' {
        $value.Current.Value -eq '' -and (Find-TaskElement $primary 'Task 10000')
    }
    try {
        $rowAction.Invoke()
        throw 'Old provider revived after clearing search'
    } catch [Windows.Automation.ElementNotAvailableException] {}
    $scroll.SetScrollPercent(-1,0)
    $null = Wait-ForEvidence 'restored first row' { Find-TaskElement $primary 'Task 1' }
    $window.Close()
    $null = Wait-ForEvidence 'one survivor' { $desktop.FindAll([Windows.Automation.TreeScope]::Children,$condition).Count -eq 1 }
    Invoke-TaskElement (Find-TaskElement $peer '+   Counter     1')
    $null = Wait-ForEvidence 'survivor interaction' { Find-TaskElement $peer '+   Counter     2' }
    $peer.GetCurrentPattern([Windows.Automation.WindowPattern]::Pattern).Close()
    if (!$process.WaitForExit(5000) -or $process.ExitCode -ne 0) { throw 'Task shutdown failed' }
    Write-Output "$Mode two-window UIA passed including stale row and independent search"
} finally {
    if (!$process.HasExited) {
        $null = $process.CloseMainWindow()
        if (!$process.WaitForExit(2000)) { $process.Kill() }
    }
}
