using System;
using System.Runtime.InteropServices;
using System.Text;

namespace SyncSonic.Windows;

internal static class Utf8Buffer
{
    public static string Decode(byte[]? buffer)
    {
        if (buffer == null || buffer.Length == 0) return "";
        int len = Array.IndexOf(buffer, (byte)0);
        if (len < 0) len = buffer.Length;
        return len == 0 ? "" : Encoding.UTF8.GetString(buffer, 0, len);
    }

    public static byte[] Encode(string? value, int size)
    {
        var buf = new byte[size];
        if (string.IsNullOrEmpty(value) || size <= 1) return buf;
        int written = Encoding.UTF8.GetBytes(value, 0, value.Length, buf, 0);
        if (written >= size) buf[size - 1] = 0;
        return buf;
    }
}

[StructLayout(LayoutKind.Sequential)]
public struct SSDeviceInfo
{
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 256)]
    private byte[] _id;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 256)]
    private byte[] _name;
    public int is_capture;
    public int is_bluetooth;
    public int is_default;
    public uint sample_rate;
    public ushort channels;

    public string id
    {
        readonly get => Utf8Buffer.Decode(_id);
        set => _id = Utf8Buffer.Encode(value, 256);
    }

    public string name
    {
        readonly get => Utf8Buffer.Decode(_name);
        set => _name = Utf8Buffer.Encode(value, 256);
    }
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

[StructLayout(LayoutKind.Sequential)]
public struct SSEndpointStats
{
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 256)]
    private byte[] _id;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 256)]
    private byte[] _name;
    public int is_bluetooth;
    public int is_default;
    public int enabled;
    public int connected;
    public int is_source_passthrough;
    public float peak_level;
    public ulong underruns;
    public ulong frames_written;
    public SSListenerProfile profile;

    public string id
    {
        readonly get => Utf8Buffer.Decode(_id);
        set => _id = Utf8Buffer.Encode(value, 256);
    }

    public string name
    {
        readonly get => Utf8Buffer.Decode(_name);
        set => _name = Utf8Buffer.Encode(value, 256);
    }
}

[StructLayout(LayoutKind.Sequential)]
public struct SSNetworkClient
{
    public uint session_id;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 64)]
    private byte[] _name;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 64)]
    private byte[] _ip_address;
    public ushort port;
    public ulong packets_sent;

    public string name
    {
        readonly get => Utf8Buffer.Decode(_name);
        set => _name = Utf8Buffer.Encode(value, 64);
    }

    public string ip_address
    {
        readonly get => Utf8Buffer.Decode(_ip_address);
        set => _ip_address = Utf8Buffer.Encode(value, 64);
    }
}

[StructLayout(LayoutKind.Sequential)]
public struct SSCalibrationResult
{
    public int success;
    public float measured_latency_ms;
    public float confidence;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 256)]
    private byte[] _message;

    public string message
    {
        readonly get => Utf8Buffer.Decode(_message);
        set => _message = Utf8Buffer.Encode(value, 256);
    }
}

[StructLayout(LayoutKind.Sequential)]
public struct SSMediaStatus
{
    public int active;
    public int paused;
    public int loading;
    public int eof;
    public long position_ms;
    public long duration_ms;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 256)]
    private byte[] _error;

    public string error
    {
        readonly get => Utf8Buffer.Decode(_error);
        set => _error = Utf8Buffer.Encode(value, 256);
    }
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

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void ss_set_source(IntPtr handle, int source_mode, [MarshalAs(UnmanagedType.LPUTF8Str)] string loopback_device_id);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_set_output_enabled(IntPtr handle, [MarshalAs(UnmanagedType.LPUTF8Str)] string device_id, int enabled);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_update_listener_profile(IntPtr handle, [MarshalAs(UnmanagedType.LPUTF8Str)] string device_id, ref SSListenerProfile profile);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void ss_set_whisper_mic(IntPtr handle, int active, [MarshalAs(UnmanagedType.LPUTF8Str)] string capture_device_id);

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

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_calibrate_endpoint(IntPtr handle, [MarshalAs(UnmanagedType.LPUTF8Str)] string device_id, out SSCalibrationResult out_result);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_auto_align_all(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_start_network_host(
        IntPtr handle,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string room_name,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string pin,
        int codec_type);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void ss_stop_network_host(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_is_network_host_running(IntPtr handle);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_get_network_clients(IntPtr handle, [Out] SSNetworkClient[] out_arr, int max_count);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_get_local_ips(IntPtr handle, [Out] byte[] out_csv, int buf_len);

    public static (int Count, string Csv) GetLocalIps(IntPtr handle, int bufLen = 512)
    {
        var buf = new byte[Math.Max(64, bufLen)];
        int cnt = ss_get_local_ips(handle, buf, buf.Length);
        return (cnt, Utf8Buffer.Decode(buf));
    }

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int ss_media_play(IntPtr handle, [MarshalAs(UnmanagedType.LPUTF8Str)] string url_or_path);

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
