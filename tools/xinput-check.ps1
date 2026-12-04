# Read-only: prints the four XInput slots once a second for 30 s.
Add-Type @"
using System;using System.Runtime.InteropServices;
public static class XCheck{ [StructLayout(LayoutKind.Sequential)] public struct S{public uint pkt;public ushort b;public byte lt,rt;public short lx,ly,rx,ry;}
[DllImport("xinput1_4.dll")] public static extern uint XInputGetState(uint i,out S s);}
"@
1..30 | ForEach-Object { $l = foreach ($i in 0..3) { $s = New-Object XCheck+S; $r = [XCheck]::XInputGetState($i, [ref]$s); if ($r -eq 0) { "slot$i buttons={0:x4} lt={1} rt={2} l={3},{4} r={5},{6}" -f $s.b,$s.lt,$s.rt,$s.lx,$s.ly,$s.rx,$s.ry } }; if ($l) { $l } else { "no XInput pad" }; Start-Sleep 1 }
