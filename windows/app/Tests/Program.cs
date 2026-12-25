using System;
using System.Diagnostics;
using System.Text;
using SyncSonic.Windows;

IntPtr h = NativeBridge.ss_create();
Debug.Assert(h != IntPtr.Zero, "ss_create failed");

var devs = new SSDeviceInfo[32];
int n = NativeBridge.ss_list_devices(h, 0, devs, devs.Length);
Console.WriteLine($"[C# P/Invoke] Listed {n} render device(s)");
for (int i = 0; i < n; i++)
{
    Console.WriteLine($"  - {devs[i].name} (BT={devs[i].is_bluetooth}, Default={devs[i].is_default}, {devs[i].sample_rate}Hz)");
}

var ips = new StringBuilder(256);
int ipCnt = NativeBridge.ss_get_local_ips(h, ips, ips.Capacity);
Debug.Assert(ipCnt >= 1, "No local IP returned");
Console.WriteLine($"[C# P/Invoke] Local IPs: {ips}");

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
Debug.Assert(Math.Abs(prof.volume - 1.25f) < 0.001f);
Debug.Assert(prof.mono_downmix == 1);
Debug.Assert(prof.eq_preset == (byte)EqPresetOption.BassBoost);

NativeBridge.ss_set_source(h, 1, "");
Debug.Assert(NativeBridge.ss_start_engine(h) == 1);
System.Threading.Thread.Sleep(60);
float peak = NativeBridge.ss_get_capture_peak(h);
Debug.Assert(peak > 0.01f, $"Expected non-zero test tone peak, got {peak}");
NativeBridge.ss_stop_engine(h);

NativeBridge.ss_destroy(h);
Console.WriteLine("ALL C# P/INVOKE & VIEWMODEL TESTS PASSED!");
