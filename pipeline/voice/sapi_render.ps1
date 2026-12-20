param(
    [Parameter(Mandatory = $true)][string]$JobsJson
)

# Offline Windows SAPI renderer used by pipeline/voice/generate_voice.py.
# Each job: { id, voice, rate, text, out }.  Output is 22.05 kHz mono 16-bit
# PCM WAV; Python then applies the broadcast/radio DSP chain and trims silence.
Add-Type -AssemblyName System.Speech

$jobs = Get-Content -Raw -Encoding UTF8 $JobsJson | ConvertFrom-Json
$fmt = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(
    22050,
    [System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen,
    [System.Speech.AudioFormat.AudioChannel]::Mono)

foreach ($job in $jobs) {
    $synth = New-Object System.Speech.Synthesis.SpeechSynthesizer
    try {
        try {
            $synth.SelectVoice([string]$job.voice)
        } catch {
            Write-Warning ("voice not installed, using default: " + $job.voice)
        }
        $synth.Rate = [int]$job.rate
        $synth.Volume = 100
        $synth.SetOutputToWaveFile([string]$job.out, $fmt)
        $synth.Speak([string]$job.text)
    } finally {
        $synth.Dispose()
    }
    Write-Output ("SAPI rendered " + $job.id)
}
