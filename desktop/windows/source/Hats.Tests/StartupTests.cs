using System.Diagnostics;
using Hats.Core;

static class StartupTests
{
    public static void Register(Action<string, Action> test, string[] args)
    {
        if (!args.Contains("--startup")) return;
        var index = Array.IndexOf(args, "--app-exe");
        if (index < 0 || index + 1 >= args.Length) throw new ArgumentException("--startup needs --app-exe with the published Windows EXE.");
        foreach (var name in new[] { AppUpdateService.AssetName, "Magic-Monkei-HATS-Installer.x64 (1).exe", "MM HATS.exe" })
            test("WinUI stays responsive on a fresh launch of " + name, () => CheckLaunch(args[index + 1], name));
    }

    // Test the actual single-file publish. A title can appear before the first
    // WinUI layout pass fails, so keep checking the same process after activation.
    static void CheckLaunch(string source, string name)
    {
        var folder = Directory.CreateTempSubdirectory("hats-launch-");
        try
        {
            string exe = Path.Combine(folder.FullName, name);
            File.Copy(source, exe);
            var start = new ProcessStartInfo(exe) {
                WorkingDirectory = folder.FullName, UseShellExecute = false, WindowStyle = ProcessWindowStyle.Hidden
            };
            start.Environment["DOTNET_BUNDLE_EXTRACT_BASE_DIR"] = Path.Combine(folder.FullName, "extracted");
            start.Environment["HTTPS_PROXY"] = "http://127.0.0.1:1";
            start.Environment["NO_PROXY"] = "";
            using var app = Process.Start(start) ?? throw new IOException("Cannot start the published app.");
            try
            {
                var timeout = Stopwatch.StartNew();
                while (!app.HasExited && timeout.Elapsed < TimeSpan.FromSeconds(30))
                {
                    app.Refresh();
                    if (app.MainWindowTitle == "Magic Monkei · HATS Installer") break;
                    Thread.Sleep(100);
                }
                if (app.WaitForExit(4000)) throw new Exception($"Installer exited during startup (0x{app.ExitCode:X8}).");
                app.Refresh();
                if (app.MainWindowTitle != "Magic Monkei · HATS Installer" || !app.Responding)
                    throw new Exception("No responsive installer window. Close other copies before running this test.");
            }
            finally
            {
                if (!app.HasExited)
                {
                    app.CloseMainWindow();
                    if (!app.WaitForExit(10000)) throw new Exception("The test window did not close normally.");
                }
            }
            if (app.ExitCode != 0) throw new Exception($"Installer exited with 0x{app.ExitCode:X8}.");
        }
        finally { folder.Delete(true); }
    }
}
