# Target-PC real-time validation

This procedure measures the shipped fixed-64 configuration on the actual Windows PC. GitHub-hosted runner timings are useful for regression checks, but they are not a substitute for testing the target CPU.

## What the tests measure

`PhysicalPianoPluginRealtimeTests.exe` constructs the real JUCE processor and directly calls its `processBlock()` implementation at 48 kHz. For each block size (32, 64, 128, 256, 512, and 1024 samples), it prepares a fresh processor, sends 64 distinct MIDI note-ons in the first callback, checks that callback for zero allocations and a deadline pass, then measures nine sustained callbacks. It also checks that output samples remain finite.

The test deadline is the audio block duration:

`block duration = block samples / 48000`

At 48 kHz, 32 samples is 0.667 ms, 64 is 1.333 ms, 128 is 2.667 ms, 256 is 5.333 ms, 512 is 10.667 ms, and 1024 is 21.333 ms.

`PhysicalPianoRealtimePerformanceTests.exe` is an additional engine-only diagnostic. It sweeps 8 / 12 / 16 / 24 modes at 64 voices and the same block sizes, but it does not include the whole JUCE callback. Use the plugin callback test as the primary acceptance check.

## Run the test executables from the Windows CI artifact

1. Download the `PhysicalPiano-Windows-x64-Release` artifact from the latest successful workflow run for the exact PR head. Extract the complete ZIP to a local folder. The artifact includes the Standalone/VST3 build and, from this workflow revision onward, the test executables under `Release` and `Tests/Release`.
2. Close CPU-heavy applications. Connect the PC to AC power and select the Windows Best performance power mode. Do not run the benchmark under a debugger.
3. Open PowerShell in the extracted artifact folder and run:

```powershell
$pluginTest = Get-ChildItem -Path . -Recurse -Filter PhysicalPianoPluginRealtimeTests.exe |
    Select-Object -First 1 -ExpandProperty FullName

if (-not $pluginTest) { throw "PhysicalPianoPluginRealtimeTests.exe was not found in the artifact." }

for ($run = 1; $run -le 3; $run++) {
    $log = if ($run -eq 1) { ".\plugin-rt-local.txt" } else { ".\plugin-rt-local-$run.txt" }
    & $pluginTest 2>&1 | Tee-Object -FilePath $log
    if ($LASTEXITCODE -ne 0) { throw "Full plugin callback real-time test failed on run $run." }
}
\`\`\`

Running three independent repetitions helps expose timing variation from Windows scheduling and transient background work.

5. Record the system and power configuration alongside the three logs:

```powershell
Get-CimInstance Win32_Processor |
    Format-List Name, NumberOfCores, NumberOfLogicalProcessors, MaxClockSpeed |
    Out-File .\pc-spec.txt

Get-ComputerInfo |
    Select-Object WindowsProductName, WindowsVersion, OsBuildNumber |
    Format-List |
    Out-File .\pc-spec.txt -Append

powercfg /getactivescheme | Out-File .\pc-spec.txt -Append
```

## Acceptance criteria and interpretation

For every `PLUGIN_RT_LOAD` line, both `note_on_budget_pct` and `max_budget_pct` must be at or below 100, and both allocation counters must be 0. The executable returns a nonzero exit code when a measured gate fails.

The program invokes the processor directly with in-memory buffers. It does not open an audio device, model DAW scheduling, or include other plugins and system audio workloads. Passing this test demonstrates that the measured callback fits the computed block budget under the test conditions; it does not guarantee uninterrupted real-time behavior in every host or under arbitrary system load.

Share `plugin-rt-local.txt`, the two repeat logs, and `pc-spec.txt` to compare the target PC against the hosted-runner baseline. Do not change the DSP mode count or disable SIMD merely to force a pass; first preserve the failing logs so the actual bottleneck can be isolated.
