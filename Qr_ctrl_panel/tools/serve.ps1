# SPDX-License-Identifier: MIT
#
# Minimal local web server for the Bluetooth companion page.
#
# Web Bluetooth only works in a secure context. "localhost" counts as secure,
# but opening the HTML file directly does not, so run this script and use:
#
#     http://localhost:8000
#
# Usage:
#     powershell -ExecutionPolicy Bypass -File tools\serve.ps1
#
param(
  [int]$Port = 8000,
  [switch]$NoBrowser
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$page = Join-Path $root 'src\qr_controller.html'

if (-not (Test-Path $page)) {
  throw "Companion page not found: $page"
}

$listener = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Loopback, $Port)
$listener.Start()
$url = "http://localhost:$Port/"

Write-Host ""
Write-Host "  QR Panel - Bluetooth remote" -ForegroundColor Green
Write-Host "  $url"
Write-Host "  Press Ctrl+C to stop."
Write-Host ""

if (-not $NoBrowser) {
  Start-Process $url
}

try {
  while ($true) {
    $client = $listener.AcceptTcpClient()
    try {
      # Browsers open idle pre-connect sockets; without a timeout the single
      # accept loop blocks on one of them and every real request hangs.
      $client.ReceiveTimeout = 4000
      $client.SendTimeout = 4000
      $stream = $client.GetStream()
      $reader = [System.IO.StreamReader]::new($stream, [System.Text.Encoding]::ASCII, $false, 1024, $true)
      $requestLine = $reader.ReadLine()
      if ([string]::IsNullOrWhiteSpace($requestLine)) { continue }
      while ($reader.ReadLine()) { }  # drain request headers

      $path = '/'
      if ($requestLine -match '^GET\s+(\S+)\s+HTTP/') { $path = $matches[1] }
      $path = ($path -split '\?')[0]

      if ($path -eq '/' -or $path -eq '/index.html' -or $path -eq '/qr_controller.html') {
        $body = [System.IO.File]::ReadAllBytes($page)
        $status = '200 OK'
        $type = 'text/html; charset=utf-8'
      } else {
        $body = [System.Text.Encoding]::UTF8.GetBytes('Not found')
        $status = '404 Not Found'
        $type = 'text/plain; charset=utf-8'
      }

      $head = "HTTP/1.1 $status`r`nContent-Type: $type`r`nContent-Length: $($body.Length)`r`nCache-Control: no-store`r`nConnection: close`r`n`r`n"
      $headBytes = [System.Text.Encoding]::ASCII.GetBytes($head)
      $stream.Write($headBytes, 0, $headBytes.Length)
      $stream.Write($body, 0, $body.Length)
      $stream.Flush()
    } catch {
      # A browser may close a connection early; keep serving.
    } finally {
      $client.Close()
    }
  }
} finally {
  $listener.Stop()
}
