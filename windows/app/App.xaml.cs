using System;
using System.IO;
using System.Threading;
using System.Windows.Threading;

namespace SyncSonic.Windows;

public partial class App : System.Windows.Application
{
    private static Mutex? _appMutex;

    public static void ReleaseAppMutex()
    {
        try
        {
            _appMutex?.Dispose();
        }
        catch
        {
        }
        _appMutex = null;
    }

    public static void LogCrash(string source, Exception? ex)
    {
        try
        {
            var dir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "SyncSonic");
            Directory.CreateDirectory(dir);
            var logPath = Path.Combine(dir, "crash.log");
            File.AppendAllText(logPath, $"[{DateTime.Now:yyyy-MM-dd HH:mm:ss}] [{source}]\n{ex}\n\n");
        }
        catch
        {
        }
    }

    protected override void OnStartup(System.Windows.StartupEventArgs e)
    {
        AppDomain.CurrentDomain.UnhandledException += (_, args) =>
        {
            LogCrash("AppDomain", args.ExceptionObject as Exception);
        };
        DispatcherUnhandledException += (_, args) =>
        {
            LogCrash("Dispatcher", args.Exception);
        };
        _appMutex = new Mutex(false, "SyncSonicAppMutex");
        base.OnStartup(e);
    }

    protected override void OnExit(System.Windows.ExitEventArgs e)
    {
        ReleaseAppMutex();
        base.OnExit(e);
    }
}
