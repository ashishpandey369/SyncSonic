using System.Threading;

namespace SyncSonic.Windows;

public partial class App : System.Windows.Application
{
    private static Mutex? _appMutex;

    protected override void OnStartup(System.Windows.StartupEventArgs e)
    {
        _appMutex = new Mutex(false, "SyncSonicAppMutex");
        base.OnStartup(e);
    }

    protected override void OnExit(System.Windows.ExitEventArgs e)
    {
        _appMutex?.Dispose();
        _appMutex = null;
        base.OnExit(e);
    }
}
