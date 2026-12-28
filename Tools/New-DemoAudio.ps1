# 見本のプロジェクトの音（Samples/Demo/Assets/Audio/）を、計算で作る。
# 48000 Hz、16 bit、モノラルの WAV。何回実行しても、同じバイト列になる。
param(
    [string]$OutDir = (Join-Path $PSScriptRoot '..\Samples\Demo\Assets\Audio')
)
$ErrorActionPreference = 'Stop'
$SAMPLE_RATE = 48000

function Write-Wav([string]$Path, [double[]]$Samples) {
    $dataSize = $Samples.Length * 2
    $stream = [System.IO.File]::Create($Path)
    $writer = [System.IO.BinaryWriter]::new($stream)
    try {
        $writer.Write([System.Text.Encoding]::ASCII.GetBytes('RIFF'))
        $writer.Write([uint32](36 + $dataSize))
        $writer.Write([System.Text.Encoding]::ASCII.GetBytes('WAVEfmt '))
        $writer.Write([uint32]16)
        # PCM、モノラル。
        $writer.Write([uint16]1)
        $writer.Write([uint16]1)
        $writer.Write([uint32]$SAMPLE_RATE)
        $writer.Write([uint32]($SAMPLE_RATE * 2))
        $writer.Write([uint16]2)
        $writer.Write([uint16]16)
        $writer.Write([System.Text.Encoding]::ASCII.GetBytes('data'))
        $writer.Write([uint32]$dataSize)
        foreach ($sample in $Samples) {
            $writer.Write([int16][Math]::Round($sample * 32767, [MidpointRounding]::AwayFromZero))
        }
    }
    finally {
        $writer.Dispose()
    }
}

New-Item -ItemType Directory -Force $OutDir | Out-Null

# 4 秒で、3 つの周波数がどれも整数回になる。くり返しのつなぎ目が切れない。
$bgmFrames = $SAMPLE_RATE * 4
$bgm = [double[]]::new($bgmFrames)
for ($i = 0; $i -lt $bgmFrames; $i++) {
    $t = 2.0 * [Math]::PI * $i / $SAMPLE_RATE
    $bgm[$i] = 0.1 * ([Math]::Sin(220.0 * $t) + [Math]::Sin(277.25 * $t) + [Math]::Sin(329.75 * $t))
}
Write-Wav (Join-Path $OutDir 'bgm_loop.wav') $bgm

# 終わりで音が切れてノイズにならないよう、最後の 10 ms は直線で 0 にする。
$chimeFrames = $SAMPLE_RATE / 2
$fadeFrames = $SAMPLE_RATE / 100
$chime = [double[]]::new($chimeFrames)
for ($i = 0; $i -lt $chimeFrames; $i++) {
    $seconds = $i / $SAMPLE_RATE
    $value = 0.4 * [Math]::Exp(-8.0 * $seconds) * [Math]::Sin(2.0 * [Math]::PI * 880.0 * $seconds)
    $remaining = $chimeFrames - $i
    if ($remaining -le $fadeFrames) {
        $value *= ($remaining - 1) / $fadeFrames
    }
    $chime[$i] = $value
}
Write-Wav (Join-Path $OutDir 'chime.wav') $chime
Write-Output "Demo audio written: $OutDir"
