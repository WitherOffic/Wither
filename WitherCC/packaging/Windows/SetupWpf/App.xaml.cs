using System.Windows;

namespace WitherSetup;

public partial class App : Application
{
    protected override async void OnStartup(StartupEventArgs e)
    {
        base.OnStartup(e);
#if WITHER_GITHUB_LOCAL_OWNERSHIP_REVIEW
        ShutdownMode=ShutdownMode.OnExplicitShutdown;
        if(e.Args is not ["--private-github-ownership-review"]){Shutdown(60);return;}
        try { await Task.Run(SetupRetailUpdateEnrollment.TestFreshGithubOwnership);Shutdown(0); }
        catch (Exception ex) { System.IO.File.WriteAllText(System.IO.Path.Combine(AppContext.BaseDirectory,"ownership-error.log"),ex.ToString());Shutdown(65);}
#elif WITHER_UPDATE_SLOT_PROVISIONING
        // This distinct staging build may exercise the real installer transaction only with owned fixtures.
        ShutdownMode=ShutdownMode.OnExplicitShutdown;
        try {
            if (e.Args is not ["--self-test-update-slot"]) { Shutdown(60); return; }
            var result=await Task.Run(SetupUpdateSlotSelfTest.Run);
            System.IO.File.WriteAllText(System.IO.Path.Combine(System.IO.Path.GetTempPath(),"WitherUpdateSlotProof.txt"),result);
            Shutdown(0);
        } catch (Exception ex) {
            System.IO.File.WriteAllText(System.IO.Path.Combine(System.IO.Path.GetTempPath(),"WitherUpdateSlotProof.txt"),ex.ToString());
            Shutdown(65);
        }
#elif WITHER_OWNED_INSTALL_REHEARSAL
        // This distinct executable has no fallback to SetupPaths.Current or registration.
        ShutdownMode = ShutdownMode.OnExplicitShutdown;
        try {
            if(e.Args is ["--owned-clean-install-lab", var destination, var layout])
                Shutdown(await Task.Run(() => SetupEngine.InstallOwnedCleanRehearsal(destination, layout)));
            else if(e.Args is ["--owned-external-profile-install-lab", var outer, var profile, var mode])
                Shutdown(await Task.Run(() => SetupEngine.InstallOwnedCleanRehearsal(outer, mode, profile)));
            else if(e.Args is ["--owned-registered-layout-lab", var install, var data, var registration, var payload])
                Shutdown(await Task.Run(() => SetupEngine.InstallOwnedRegisteredRehearsal(install,data,registration,payload)));
            else Shutdown(60);
        } catch { Shutdown(65); }
#else
        if(e.Args is ["--wither-github-recover-installed"]) {
            ShutdownMode=ShutdownMode.OnExplicitShutdown;
#if WITHER_WINDOWS_GITHUB_UPDATER
            try { Shutdown(await Task.Run(SetupEngine.RunGitHubPreprobeRecovery)); }
            catch { Shutdown(90); }
#else
            Shutdown(87);
#endif
            return;
        }
        if(e.Args is ["--wither-github-installed-handoff"]) {
            ShutdownMode=ShutdownMode.OnExplicitShutdown;
#if WITHER_WINDOWS_GITHUB_UPDATER
            try { Shutdown(await Task.Run(SetupEngine.RunAdmittedGitHubUpdate)); }
            catch { Shutdown(90); }
#else
            Shutdown(87);
#endif
            return;
        }
        if (e.Args is ["--self-test-hold-lock", var file, var token, var mode])
        {
            ShutdownMode = ShutdownMode.OnExplicitShutdown;
            try
            {
                await Task.Run(() => SetupSelfTest.HoldFixtureLock(file, token, mode));
                Shutdown(0);
            }
            catch { Shutdown(1); }
            return;
        }
        if (e.Args is ["--verify-bundle"] or ["--verify-bundle-for", _])
        {
            ShutdownMode = ShutdownMode.OnExplicitShutdown;
            try
            {
                if (e.Args is [_, var hash] && !SetupPayload.Hashes().Launcher.Equals(hash, StringComparison.OrdinalIgnoreCase))
                    throw new System.IO.IOException("Хэш Wither.exe внутри установщика не совпадает.");
                await Task.Run(SetupPayload.Verify);
                Shutdown(0);
            }
            catch { Shutdown(1); }
            return;
        }
        if (e.Args is ["--self-test"] or ["--self-test", _])
        {
            ShutdownMode = ShutdownMode.OnExplicitShutdown;
            try
            {
                await Task.Run(() => SetupSelfTest.Run(e.Args.Length == 2 ? e.Args[1] : null));
                SetupWindow.VerifyScreens();
                await SetupWindow.VerifyInstallCancelAsync();
                ForceUpdateConfirmation.Verify();
                Shutdown(0);
            }
            catch (Exception ex) { System.IO.File.WriteAllText(System.IO.Path.Combine(System.IO.Path.GetTempPath(), "WitherSetupSelfTestError.txt"), ex.ToString()); Shutdown(1); }
            return;
        }
        MainWindow = new SetupWindow();
        MainWindow.Show();
#endif
    }
}
