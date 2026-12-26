using System;
using System.Runtime.InteropServices;

namespace SyncSonic.Windows;

[StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
public struct SSDeviceInfo
{
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)]
    public string id;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)]
    public string name;
    public int is_capture;
    public int is_bluetooth;
    public int is_default;
    public uint sample_rate;
    public ushort channels;
}

[StructLayout(LayoutKind.Sequential)]
public struct SSListenerProfile
{
    public float volume;
    public float delay_ms;
    public int muted;
    public int mono_downmix;
    public byte eq_preset;
    public float bass_db;
    public float mid_db;
    public float treble_db;
}

[StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
public struct SSEndpointStats
{
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)]
    public string id;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)]
    public string name;
    public int is_bluetooth;
    public int is_default;
    public int enabled;
    public int connected;
    public int is_source_passthrough;
    public float peak_level;
    public ulong underruns;
    public ulong frames_written;
    public SSListenerProfile profile;
}

[StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
public struct SSNetworkClient
{
    public uint session_id;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 64)]
    public string name;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 64)]
    public string ip_address;
    public ushort port;
    public ulong packets_sent;
}

[StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
public struct SSCalibrationResult
{
    public int success;
    public float measured_latency_ms;
    public float confidence;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)]
    public string message;
}

[StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
public struct SSMediaStatus
{
    public int active;
    public int paused;
    public int loading;
    public int eof;
    public long position_ms;
    public long duration_ms;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)]
    public string error;
}

public static class NativeBridge
{
    private const string DllName = "syncsonic_engine.dll";

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern IntPtr ss_create();

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void ss_destroy(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_list_devices(IntPtr handle, int capture_devices, [Out] SSDeviceInfo[] out_arr, int max_count);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    public static extern void ss_set_source(IntPtr handle, int source_mode, string loopback_device_id);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    public static extern int ss_set_output_enabled(IntPtr handle, string device_id, int enabled);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    public static extern int ss_update_listener_profile(IntPtr handle, string device_id, ref SSListenerProfile profile);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    public static extern void ss_set_whisper_mic(IntPtr handle, int active, string capture_device_id);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_start_engine(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void ss_stop_engine(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_is_engine_running(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern float ss_get_capture_peak(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_poll_devices_changed(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_get_output_stats(IntPtr handle, [Out] SSEndpointStats[] out_arr, int max_count);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    public static extern int ss_calibrate_endpoint(IntPtr handle, string device_id, out SSCalibrationResult out_result);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_auto_align_all(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    public static extern int ss_start_network_host(IntPtr handle, string room_name, string pin, int codec_type);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void ss_stop_network_host(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_is_network_host_running(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_get_network_clients(IntPtr handle, [Out] SSNetworkClient[] out_arr, int max_count);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    public static extern int ss_get_local_ips(IntPtr handle, System.Text.StringBuilder out_csv, int buf_len);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    public static extern int ss_media_play(IntPtr handle, string url_or_path);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void ss_media_pause(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void ss_media_resume(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void ss_media_stop(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void ss_media_seek(IntPtr handle, long position_ms);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void ss_media_get_status(IntPtr handle, out SSMediaStatus out_status);
}
