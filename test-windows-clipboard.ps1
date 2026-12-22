# Distributed under the terms in LICENSE, including the OpenSSL exception.
#requires -Version 5.1
<#
.SYNOPSIS
Tests the exact native Windows bitmap used in the authenticated loopback test.
.DESCRIPTION
Run in Windows PowerShell on the sending and receiving PCs. Source names
the sender on BOTH PCs. DryRun generates the test data without touching
the clipboard. Publish replaces the sender's clipboard. Verify compares
the first 50,331,688 DIB bytes on the receiving PC, ignoring allocation
padding. Type the Verify command in advance. Pasting it during the test
can replace the test bitmap. Move the pointer from sender to receiver
after Publish, then press Enter to run Verify. Check the log times to
distinguish a new transfer from a pre-existing copy. For the reverse
direction use -Source Server on both PCs and swap Publish and Verify.
.EXAMPLE
.\test-windows-clipboard.ps1 -Source Client -Action Publish
.EXAMPLE
.\test-windows-clipboard.ps1 -Source Client -Action Verify
#>
[CmdletBinding(SupportsShouldProcess)]
param(
    [ValidateSet('DryRun','Publish','Verify')]
    [string] $Action = 'DryRun',
    [ValidateSet('Server','Client')]
    [string] $Source = 'Server'
)
$ErrorActionPreference = 'Stop'
if (-not ('InputLeapBitmapTest' -as [type])) {
    Add-Type -ReferencedAssemblies System.Windows.Forms -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;
public static class InputLeapBitmapTest {
    const int Size = 40 + 4096 * 3072 * 4;
    const uint CF_DIB = 8;
    [DllImport("user32.dll", SetLastError=true)] static extern bool OpenClipboard(IntPtr hwnd);
    [DllImport("user32.dll")] static extern bool CloseClipboard();
    [DllImport("user32.dll", SetLastError=true)] static extern bool EmptyClipboard();
    [DllImport("user32.dll", SetLastError=true)] static extern IntPtr SetClipboardData(uint fmt, IntPtr h);
    [DllImport("user32.dll", SetLastError=true)] static extern IntPtr GetClipboardData(uint fmt);
    [DllImport("kernel32.dll", SetLastError=true)] static extern IntPtr GlobalAlloc(uint flags, UIntPtr length);
    [DllImport("kernel32.dll")] static extern IntPtr GlobalFree(IntPtr h);
    [DllImport("kernel32.dll", SetLastError=true)] static extern IntPtr GlobalLock(IntPtr h);
    [DllImport("kernel32.dll")] static extern bool GlobalUnlock(IntPtr h);
    [DllImport("kernel32.dll")] static extern UIntPtr GlobalSize(IntPtr h);
    public static byte[] Create(bool fromClient) {
        var bytes = new byte[Size];
        // Match NetworkTests.authenticatedLoopbackTransfer, including the
        // 40-byte BITMAPINFOHEADER and the final bit of the return image.
        bytes[0] = 40; bytes[5] = 16; bytes[9] = 12; bytes[12] = 1; bytes[14] = 32;
        for (int i=40; i<Size; ++i) bytes[i]=(byte)(i%251);
        if (fromClient) bytes[Size-1] ^= 1;
        return bytes;
    }
    static void Open(IntPtr hwnd) {
        for (int i=0; !OpenClipboard(hwnd); i++) {
            if (i==9) throw new Win32Exception();
            Thread.Sleep(10);
        }
    }
    public static void Publish(byte[] bytes) {
        var owner = new NativeWindow();
        owner.CreateHandle(new CreateParams());
        IntPtr h = IntPtr.Zero;
        try {
            h = GlobalAlloc(2, (UIntPtr)bytes.Length);
            if (h==IntPtr.Zero) throw new Win32Exception();
            var p = GlobalLock(h);
            if (p==IntPtr.Zero) throw new Win32Exception();
            try { Marshal.Copy(bytes, 0, p, bytes.Length); }
            finally { GlobalUnlock(h); }
            Open(owner.Handle);
            try {
                if (!EmptyClipboard() || SetClipboardData(CF_DIB,h)==IntPtr.Zero) throw new Win32Exception();
                h = IntPtr.Zero;
            } finally { CloseClipboard(); }
        } finally {
            if (h!=IntPtr.Zero) GlobalFree(h);
            owner.DestroyHandle();
        }
    }
    public static byte[] ReadTestDib() {
        var bytes = new byte[Size];
        Open(IntPtr.Zero);
        try {
            var h = GetClipboardData(CF_DIB);
            if (h==IntPtr.Zero || GlobalSize(h).ToUInt64() < Size)
                throw new InvalidOperationException("Expected the full test DIB. No matching payload found.");
            var p = GlobalLock(h);
            if (p==IntPtr.Zero) throw new Win32Exception();
            try { Marshal.Copy(p, bytes, 0, Size); }
            finally { GlobalUnlock(h); }
        } finally { CloseClipboard(); }
        return bytes;
    }
    public static void Check(byte[] expected, byte[] actual) {
        if (expected.Length!=Size || actual.Length!=Size)
            throw new InvalidOperationException("Unexpected DIB length");
        for (int i=0; i<Size; i++)
            if (expected[i]!=actual[i]) throw new InvalidOperationException("DIB differs at byte "+i);
    }
}
'@
}
$expected = [InputLeapBitmapTest]::Create($Source -eq 'Client')
switch ($Action) {
    'Publish' {
        if (-not $PSCmdlet.ShouldProcess('Windows clipboard', 'Replace contents with a 48 MiB test bitmap')) { return }
        [InputLeapBitmapTest]::Publish($expected)
    }
    'Verify'  { [InputLeapBitmapTest]::Check($expected, [InputLeapBitmapTest]::ReadTestDib()) }
    'DryRun'  { [InputLeapBitmapTest]::Check($expected, [InputLeapBitmapTest]::Create($Source -eq 'Client')) }
}
$sha = [System.Security.Cryptography.SHA256]::Create()
try { $fingerprint = [BitConverter]::ToString($sha.ComputeHash($expected)).Replace('-','') }
finally { $sha.Dispose() }
[pscustomobject]@{ Action=$Action; Source=$Source; DibBytes=$expected.Length; ClipboardBytes=($expected.Length+12); SHA256=$fingerprint }
