using System;
using System.Runtime.InteropServices;
using SyncSonic.Windows;

static void Check(bool cond, string msg)
{
    if (!cond) throw new InvalidOperationException($"Test failed: {msg}");
}

IntPtr h = NativeBridge.ss_create();
Check(h != IntPtr.Zero, "ss_create failed");

var devs = new SSDeviceInfo[32];
int n = NativeBridge.ss_list_devices(h, 0, devs, devs.Length);
Console.WriteLine($"[C# P/Invoke] Listed {n} render device(s)");
for (int i = 0; i < n; i++)
{
    Console.WriteLine($"  - {devs[i].name} (BT={devs[i].is_bluetooth}, Default={devs[i].is_default}, {devs[i].sample_rate}Hz)");
}

var (ipCnt, ips) = NativeBridge.GetLocalIps(h);
Check(ipCnt >= 1, "No local IP returned");
Console.WriteLine($"[C# P/Invoke] Local IPs: {ips}");

Console.WriteLine($"[C# Struct Sizes] DeviceInfo={Marshal.SizeOf<SSDeviceInfo>()}, EndpointStats={Marshal.SizeOf<SSEndpointStats>()}, MediaStatus={Marshal.SizeOf<SSMediaStatus>()}");

var vm = new EndpointViewModel
{
    Id = "test-id",
    Name = "Test Buds",
    IsBluetooth = true,
    Volume = 1.25f,
    DelayMs = 42.0f,
    MonoDownmix = true,
    EqPreset = EqPresetOption.BassBoost
};
var prof = vm.ToNativeProfile();
Check(Math.Abs(prof.volume - 1.25f) < 0.001f, "profile volume mismatch");
Check(prof.mono_downmix == 1, "profile mono mismatch");
Check(prof.eq_preset == (byte)EqPresetOption.BassBoost, "profile eq mismatch");

NativeBridge.ss_set_source(h, 1, "");
Check(NativeBridge.ss_start_engine(h) == 1, "ss_start_engine failed");
System.Threading.Thread.Sleep(60);
float peak = NativeBridge.ss_get_capture_peak(h);
Check(peak > 0.01f, $"Expected non-zero test tone peak, got {peak}");
NativeBridge.ss_stop_engine(h);

NativeBridge.ss_destroy(h);
Console.WriteLine("ALL C# P/INVOKE & VIEWMODEL TESTS PASSED!");
