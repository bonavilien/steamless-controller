// Passive capture tool: logs raw Windows mouse input and Puck HID input reports on one QPC clock.
// Read-only: never sends feature or output reports and never injects input.
// Build: tools\build-tools.cmd   Usage: capture.exe <label> [seconds]   |   capture.exe --probe
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32.SafeHandles;

static class N {
  [StructLayout(LayoutKind.Sequential)] public struct SP_IFDATA { public int cb; public Guid g; public int flags; public IntPtr r; }
  [StructLayout(LayoutKind.Sequential)] public struct ATTR { public int Size; public ushort Vid, Pid, Ver; }
  [StructLayout(LayoutKind.Sequential)] public struct CAPS {
    public ushort Usage, UsagePage, InLen, OutLen, FeatLen;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 17)] public ushort[] res;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 10)] public ushort[] counts;
  }
  [StructLayout(LayoutKind.Sequential)] public struct RID { public ushort page, usage; public int flags; public IntPtr hwnd; }
  [DllImport("kernel32.dll")] public static extern IntPtr GetStdHandle(int n);
  [DllImport("kernel32.dll")] public static extern bool GetConsoleMode(IntPtr h, out uint m);
  [DllImport("kernel32.dll")] public static extern bool SetConsoleMode(IntPtr h, uint m);
  [DllImport("hid.dll")] public static extern void HidD_GetHidGuid(out Guid g);
  [DllImport("hid.dll")] public static extern bool HidD_GetAttributes(SafeFileHandle h, ref ATTR a);
  [DllImport("hid.dll")] public static extern bool HidD_GetPreparsedData(SafeFileHandle h, out IntPtr p);
  [DllImport("hid.dll")] public static extern bool HidD_FreePreparsedData(IntPtr p);
  [DllImport("hid.dll")] public static extern int HidP_GetCaps(IntPtr p, out CAPS c);
  [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)] public static extern IntPtr SetupDiGetClassDevs(ref Guid g, IntPtr e, IntPtr w, int f);
  [DllImport("setupapi.dll", SetLastError = true)] public static extern bool SetupDiEnumDeviceInterfaces(IntPtr s, IntPtr d, ref Guid g, int i, ref SP_IFDATA o);
  [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)] public static extern bool SetupDiGetDeviceInterfaceDetail(IntPtr s, ref SP_IFDATA i, IntPtr d, int n, out int req, IntPtr z);
  [DllImport("setupapi.dll")] public static extern bool SetupDiDestroyDeviceInfoList(IntPtr s);
  [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] public static extern SafeFileHandle CreateFile(string n, uint a, uint sh, IntPtr sa, uint d, uint f, IntPtr t);
  [DllImport("kernel32.dll", SetLastError = true)] public static extern bool ReadFile(SafeFileHandle h, byte[] b, int n, out int r, IntPtr o);
  [DllImport("user32.dll", SetLastError = true)] public static extern bool RegisterRawInputDevices(RID[] r, int n, int cb);
  [DllImport("user32.dll")] public static extern int GetRawInputData(IntPtr h, uint cmd, IntPtr d, ref int cb, int hdr);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetRawInputDeviceInfo(IntPtr h, uint cmd, StringBuilder d, ref int n);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}

class Log {
  readonly StreamWriter w; readonly long t0 = Stopwatch.GetTimestamp(); bool closed;
  public Log(string p) { w = new StreamWriter(p, false, new UTF8Encoding(false), 1 << 20); }
  public void W(long qpc, string s) {
    double us = (qpc - t0) * 1e6 / Stopwatch.Frequency;
    lock (w) { if (closed) return; w.Write(us.ToString("F1", System.Globalization.CultureInfo.InvariantCulture)); w.Write(','); w.WriteLine(s); }
  }
  public void Close() { lock (w) { closed = true; w.Flush(); w.Close(); } }
}

class Win : NativeWindow {
  readonly Log log; readonly Dictionary<IntPtr, int> ids = new Dictionary<IntPtr, int>(); public long Events, Buttons;
  public Win(Log l) {
    log = l;
    var cp = new CreateParams(); cp.Parent = new IntPtr(-3); CreateHandle(cp);
    var r = new N.RID[1]; r[0].page = 1; r[0].usage = 2; r[0].flags = 0x100; r[0].hwnd = Handle;  // RIDEV_INPUTSINK
    if (!N.RegisterRawInputDevices(r, 1, Marshal.SizeOf(typeof(N.RID)))) throw new Exception("RegisterRawInputDevices " + Marshal.GetLastWin32Error());
  }
  protected override void WndProc(ref Message m) {
    if (m.Msg == 0xFF) {
      long q = Stopwatch.GetTimestamp();
      int hdr = 8 + 2 * IntPtr.Size, cb = 0;
      N.GetRawInputData(m.LParam, 0x10000003, IntPtr.Zero, ref cb, hdr);
      IntPtr b = Marshal.AllocHGlobal(cb);
      try {
        if (N.GetRawInputData(m.LParam, 0x10000003, b, ref cb, hdr) > 0 && Marshal.ReadInt32(b, 0) == 0) {
          IntPtr dev = Marshal.ReadIntPtr(b, 8);
          int id;
          if (!ids.TryGetValue(dev, out id)) {
            id = ids.Count; ids[dev] = id; string name = "INJECTED_OR_NULL";
            if (dev != IntPtr.Zero) { int n = 512; var sb = new StringBuilder(512); N.GetRawInputDeviceInfo(dev, 0x20000007, sb, ref n); name = sb.ToString(); }
            log.W(q, "D," + id + "," + name);
          }
          // RAWMOUSE at hdr: usFlags(2) pad(2) buttonFlags(2) buttonData(2) ulRawButtons(4) lLastX(4) lLastY(4) extra(4)
          int fl = Marshal.ReadInt16(b, hdr) & 0xFFFF, bf = Marshal.ReadInt16(b, hdr + 4) & 0xFFFF, bd = Marshal.ReadInt16(b, hdr + 6);
          int dx = Marshal.ReadInt32(b, hdr + 12), dy = Marshal.ReadInt32(b, hdr + 16); uint ex = (uint)Marshal.ReadInt32(b, hdr + 20);
          log.W(q, "M," + id + "," + fl + "," + dx + "," + dy + "," + bf + "," + bd + "," + ex); Events++; if ((bf & 0x3FF) != 0) Buttons++;
        }
      } finally { Marshal.FreeHGlobal(b); }
    }
    base.WndProc(ref m);
  }
}

static class P {
  static List<string> Paths() {
    Guid g; N.HidD_GetHidGuid(out g); var res = new List<string>();
    IntPtr s = N.SetupDiGetClassDevs(ref g, IntPtr.Zero, IntPtr.Zero, 0x12);
    for (int i = 0; ; i++) {
      var d = new N.SP_IFDATA(); d.cb = Marshal.SizeOf(typeof(N.SP_IFDATA));
      if (!N.SetupDiEnumDeviceInterfaces(s, IntPtr.Zero, ref g, i, ref d)) break;
      int req; N.SetupDiGetDeviceInterfaceDetail(s, ref d, IntPtr.Zero, 0, out req, IntPtr.Zero);
      IntPtr b = Marshal.AllocHGlobal(req); Marshal.WriteInt32(b, 8);
      if (N.SetupDiGetDeviceInterfaceDetail(s, ref d, b, req, out req, IntPtr.Zero)) res.Add(Marshal.PtrToStringUni(new IntPtr(b.ToInt64() + 4)));
      Marshal.FreeHGlobal(b);
    }
    N.SetupDiDestroyDeviceInfoList(s); return res;
  }
  static SafeFileHandle Open(string p, out N.CAPS c, out N.ATTR a, out string err) {
    c = new N.CAPS(); a = new N.ATTR(); err = null;
    var h = N.CreateFile(p, 0x80000000, 3, IntPtr.Zero, 3, 0, IntPtr.Zero);
    if (h.IsInvalid) { err = "open error " + Marshal.GetLastWin32Error(); return null; }
    a.Size = Marshal.SizeOf(typeof(N.ATTR)); N.HidD_GetAttributes(h, ref a);
    IntPtr pp; if (N.HidD_GetPreparsedData(h, out pp)) { N.HidP_GetCaps(pp, out c); N.HidD_FreePreparsedData(pp); }
    return h;
  }
  static void StartReader(Log log, string p, int id, SafeFileHandle h, int len, long[] counter) {
    log.W(Stopwatch.GetTimestamp(), "H," + id + "," + p + ",in=" + len);
    var t = new Thread(delegate() {
      var b = new byte[len]; int r;
      while (N.ReadFile(h, b, len, out r, IntPtr.Zero)) {
        long q = Stopwatch.GetTimestamp(); Interlocked.Increment(ref counter[0]);
        log.W(q, "R," + id + "," + BitConverter.ToString(b, 0, r).Replace("-", ""));
      }
      log.W(Stopwatch.GetTimestamp(), "X," + id + ",read error " + Marshal.GetLastWin32Error());
    });
    t.IsBackground = true; t.Priority = ThreadPriority.AboveNormal; t.Start();
  }
  [DllImport("xinput1_4.dll")] static extern uint XInputGetState(uint i, out XS s);
  [DllImport("winmm.dll")] static extern uint timeBeginPeriod(uint p);
  [StructLayout(LayoutKind.Sequential)] struct XS { public uint pkt; public ushort b; public byte lt, rt; public short lx, ly, rx, ry; }
  // Polls all four XInput slots every millisecond and logs each change: P,slot,packet,buttons,lt,rt,lx,ly,rx,ry (or P,slot,gone).
  static void StartXInputPoll(Log log) {
    var t = new Thread(delegate() {
      timeBeginPeriod(1); var last = new XS[4]; var had = new bool[4];
      for (;;) {
        for (uint i = 0; i < 4; i++) {
          XS s; bool ok = XInputGetState(i, out s) == 0;
          if (ok && (!had[i] || s.pkt != last[i].pkt)) log.W(Stopwatch.GetTimestamp(), string.Format("P,{0},{1},{2:x4},{3},{4},{5},{6},{7},{8}", i, s.pkt, s.b, s.lt, s.rt, s.lx, s.ly, s.rx, s.ry));
          else if (!ok && had[i]) log.W(Stopwatch.GetTimestamp(), "P," + i + ",gone");
          had[i] = ok; if (ok) last[i] = s;
        }
        Thread.Sleep(1);
      }
    });
    t.IsBackground = true; t.Priority = ThreadPriority.AboveNormal; t.Start();
  }
  // Right-trackpad session for Steam's "As Mouse": short strokes, lift between strokes; the analysis pairs Steam's mouse output
  // with the raw pad data, so the exact path does not matter.
  static readonly string[][] TrackpadSteps = {
    new[] {"5", "Hands off the controller. Do not touch your real mouse during the whole test."},
    new[] {"15", "RIGHT pad: slow left-right swipes. Lift your thumb between swipes."},
    new[] {"15", "RIGHT pad: slow up-down swipes. Lift between swipes."},
    new[] {"15", "RIGHT pad: slow DIAGONAL swipes, all four directions. Lift between swipes."},
    new[] {"15", "RIGHT pad: FAST left-right swipes. Lift at the end of each."},
    new[] {"15", "RIGHT pad: FAST up-down swipes. Lift at the end of each."},
    new[] {"15", "RIGHT pad: FAST diagonal swipes. Lift at the end of each."},
    new[] {"20", "RIGHT pad: FLICKS. Quick flick, lift, then wait until the cursor stops. Repeat in different directions."},
    new[] {"15", "RIGHT pad: small slow circles, thumb kept on the pad."},
    new[] {"5", "Hands off. Almost done."},
  };
  // Pad press session for Steam's Soft_Press (desktop layout: right pad click = left mouse button). The analysis pairs pad
  // pressure with Steam's button events, so the exact force does not matter; a wide range of pressures does.
  static readonly string[][] PressSteps = {
    new[] {"5", "Hands off the controller. Keep the mouse pointer over THIS window. Do not touch your real mouse."},
    new[] {"20", "RIGHT pad, centre, thumb still: press VERY slowly harder until it clicks, then release VERY slowly. Repeat."},
    new[] {"15", "RIGHT pad: quick firm presses, about one per second."},
    new[] {"15", "RIGHT pad: light presses that do NOT click, a bit harder each time. Thumb still."},
    new[] {"15", "RIGHT pad: hold a firm press 2 seconds, release, repeat. Try near the edges too."},
    new[] {"5", "Hands off. Almost done."},
  };
  static string[][] Steps = {
    new[] {"5", "Hands off the controller."},
    new[] {"10", "LEFT stick: slowly push right to the edge and back, then left, then up, then down."},
    new[] {"8", "LEFT stick: two slow full circles along the edge."},
    new[] {"5", "LEFT stick: tiny wiggles around the centre."},
    new[] {"10", "RIGHT stick: slowly push right to the edge and back, then left, up, down."},
    new[] {"8", "RIGHT stick: two slow full circles along the edge."},
    new[] {"8", "LEFT trigger: press slowly all the way, release slowly. Twice."},
    new[] {"8", "RIGHT trigger: press slowly all the way, release slowly. Twice."},
    new[] {"6", "Both triggers: 4 quick full presses each."},
    new[] {"12", "Press each once: A, B, X, Y, both bumpers, the 4 rear buttons, both small buttons, both stick clicks."},
    new[] {"5", "Hands off. Almost done."},
  };
  static int GuideLength() { int s = 0; foreach (var x in Steps) s += int.Parse(x[0]); return s; }
  static void StartGuide(Log log) {
    var t = new Thread(delegate() {
      if (Steps != TrackpadSteps && Steps != PressSteps) {
        bool pad = false;
        for (int w = 0; w < 20 && !pad; w++) { for (uint i = 0; i < 4; i++) { XS s; if (XInputGetState(i, out s) == 0) pad = true; } if (!pad) Thread.Sleep(100); }
        Console.WriteLine(pad ? "XInput pad found. Starting." : "WARNING: no XInput pad visible. The recording will still run, but tell Claude about this warning.");
        log.W(Stopwatch.GetTimestamp(), "G,-1,xinput pad visible=" + pad);
      }
      for (int k = 0; k < Steps.Length; k++) {
        int n = int.Parse(Steps[k][0]);
        log.W(Stopwatch.GetTimestamp(), "G," + k + "," + Steps[k][1].Replace(",", ";"));
        try { Console.Beep(880, 120); } catch { }
        Console.WriteLine(); Console.WriteLine("STEP " + (k + 1) + "/" + Steps.Length + ": " + Steps[k][1]);
        for (int s = n; s > 0; s--) { Console.Write("  " + s + " "); Thread.Sleep(1000); }
      }
      Console.WriteLine(); Console.WriteLine("DONE. You can let go.");
      try { Console.Beep(440, 400); } catch { }
    });
    t.IsBackground = true; t.Start();
  }
  [STAThread] static int Main(string[] av) {
    bool probe = av.Length == 0 || av[0] == "--probe";
    var devs = new List<string>(); foreach (var p in Paths()) if (p.ToLowerInvariant().Contains("vid_28de")) devs.Add(p);
    if (probe) {
      foreach (var p in devs) {
        N.CAPS c; N.ATTR a; string e; var h = Open(p, out c, out a, out e);
        Console.WriteLine(p + "\n   " + (h == null ? e : string.Format("pid {0:x4} ver {1:x4} usage {2:x4}:{3:x4} in {4} out {5} feature {6}", a.Pid, a.Ver, c.UsagePage, c.Usage, c.InLen, c.OutLen, c.FeatLen)));
        if (h != null) h.Close();
      }
      return 0;
    }
    N.SetProcessDPIAware();
    // Turn off console QuickEdit: a click in this window (Steam clicks during the press test) would otherwise freeze it.
    { IntPtr ci = N.GetStdHandle(-10); uint cm; if (N.GetConsoleMode(ci, out cm)) N.SetConsoleMode(ci, (cm & ~0x40u) | 0x80u); }
    int secs = av.Length > 1 ? int.Parse(av[1]) : 30;
    bool xinput = Array.IndexOf(av, "--xinput") >= 0, guided = Array.IndexOf(av, "--guided") >= 0;
    if (Array.IndexOf(av, "--guided-trackpad") >= 0) { guided = true; Steps = TrackpadSteps; }
    if (Array.IndexOf(av, "--guided-press") >= 0) { guided = true; Steps = PressSteps; }
    if (guided) secs = Math.Max(secs, GuideLength() + 1);
    // Captures go next to the tools folder, whatever the working directory (Steam starts shortcuts elsewhere).
    string root = Path.GetDirectoryName(Path.GetDirectoryName(System.Reflection.Assembly.GetEntryAssembly().Location));
    Directory.CreateDirectory(Path.Combine(root, "captures"));
    string file = Path.Combine(root, "captures", DateTime.Now.ToString("yyyyMMdd-HHmmss") + "_" + av[0] + ".csv");
    var log = new Log(file);
    log.W(Stopwatch.GetTimestamp(), "I,label=" + av[0] + ",start=" + DateTime.UtcNow.ToString("o") + ",qpcfreq=" + Stopwatch.Frequency + ",steam=" + (Process.GetProcessesByName("steam").Length > 0));
    long[] reports = new long[1]; int slot = 0;
    foreach (var p in devs) {
      N.CAPS c; N.ATTR a; string e; var h = Open(p, out c, out a, out e);
      if (h == null || c.UsagePage < 0xFF00) { if (h != null) h.Close(); continue; }   // vendor collections only
      StartReader(log, p, slot++, h, c.InLen, reports);
    }
    var win = new Win(log);
    if (xinput) StartXInputPoll(log);
    if (guided) StartGuide(log);
    Console.WriteLine("Recording " + secs + " s to " + file);
    var tm = new System.Windows.Forms.Timer(); tm.Interval = secs * 1000; tm.Tick += delegate { Application.ExitThread(); }; tm.Start();
    Application.Run();
    log.Close(); Console.WriteLine("Done. mouse events " + win.Events + ", mouse button events " + win.Buttons + ", HID reports " + reports[0]);
    if (Steps == PressSteps && win.Buttons == 0) Console.WriteLine("WARNING: no mouse clicks were recorded. Tell Claude about this warning.");
    return 0;
  }
}
