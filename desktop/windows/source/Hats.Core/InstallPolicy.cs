using System.Text.Json;

namespace Hats.Core;

public sealed record InstallPlan(string[] Replace, string[] Copy, string[] Directories, string[] Preserved, string[] Sysmodules, Dictionary<string, string> AutomaticallyPreserved);

public static class InstallPolicy
{
    public const string HomeMenuTheme = "atmosphere/contents/0100000000001000";
    public static bool IsAndroidConfig(string path) =>
        Paths.Key(path) is "bootloader/ini/android.ini" or "bootloader/ini/00-android.ini";

    public static string[] LoadPreserved(string config)
    {
        var paths = new HashSet<string>(Catalog.Current.Defaults, StringComparer.OrdinalIgnoreCase);
        if (File.Exists(config))
        {
            using var json = JsonDocument.Parse(File.ReadAllText(config));
            if (!json.RootElement.TryGetProperty("preserve_paths", out var list) || list.ValueKind != JsonValueKind.Array) throw new InvalidDataException("The protection file must contain a preserve_paths list.");
            foreach (var item in list.EnumerateArray())
            {
                if (item.ValueKind != JsonValueKind.String) throw new InvalidDataException("Protected paths must be text.");
                var path = item.GetString()!; Paths.ValidateRelative(path); paths.Add(Paths.Key(path));
            }
        }
        return paths.Order().ToArray();
    }
    public static bool IsPack(string root) => File.Exists(Path.Combine(root, "atmosphere", "package3")) && Directory.Exists(Path.Combine(root, "switch")) && Directory.Exists(Path.Combine(root, "bootloader"));
    public static string FindPack(string root)
    {
        var matches = new[] { root }.Concat(Directory.EnumerateDirectories(root)).Where(IsPack).ToArray();
        return matches.Length == 1 ? matches[0] : throw new InvalidDataException("The ZIP must contain one HATS pack with atmosphere/package3, bootloader and switch.");
    }
    // A previous manifest may be stale or edited. Only accept known services
    // with a matching executable and startup flag in the same component.
    static HashSet<string> PreviousModules(string path)
    {
        var result = new HashSet<string>();
        if (!File.Exists(path) || new FileInfo(path).Length > 4 * 1024 * 1024) return result;
        try
        {
            using var doc = JsonDocument.Parse(File.ReadAllText(path));
            if (doc.RootElement.ValueKind != JsonValueKind.Object ||
                !doc.RootElement.TryGetProperty("components", out var list) || list.ValueKind != JsonValueKind.Object) return result;
            foreach (var c in list.EnumerateObject())
            {
                if (c.Value.ValueKind != JsonValueKind.Object || !c.Value.TryGetProperty("files", out var files) ||
                    files.ValueKind != JsonValueKind.Array) continue;
                var names = files.EnumerateArray().Where(v => v.ValueKind == JsonValueKind.String)
                    .Select(v => Paths.Key(v.GetString()!)).ToHashSet();
                foreach (var id in new[] { "00ff0000636c6bff", "00ff0000a53bb665", "00ff0000b378d640",
                    "0100000000000352", "0100000000000f12", "010000000000bd00", "4200000000000000",
                    "420000000000000b", "4200000000003103", "420000000007e51a", "420000000007e51b",
                    "420000000052474d", "42000062616b6101", "690000000000000d" })
                {
                    var prefix = "atmosphere/contents/" + id + "/";
                    if (names.Contains(prefix + "exefs.nsp") && names.Contains(prefix + "flags/boot2.flag")) result.Add(id);
                }
            }
        }
        catch (JsonException) { /* An unreadable old manifest grants no cleanup rights. */ }
        return result;
    }

    public static InstallPlan Plan(string source, string sd, IEnumerable<string>? preserve = null)
    {
        source = Paths.Root(source); sd = Paths.Root(sd);
        if (Paths.Overlap(source, sd)) throw new IOException("The extracted pack and SD card must be separate folders.");
        if (!Directory.Exists(sd)) throw new IOException("The SD card is no longer connected.");
        if (!IsPack(source)) throw new InvalidDataException("Incomplete HATS pack: atmosphere/package3, bootloader and switch are required.");
        var protectedPaths = new HashSet<string>(Catalog.Current.Defaults.Select(Paths.Key));
        foreach (var path in preserve ?? []) { Paths.ValidateRelative(path); protectedPaths.Add(Paths.Key(path)); }
        // Card-specific state is never part of a firmware upgrade, even if a
        // different card's data accidentally made it into the selected ZIP.
        protectedPaths.UnionWith(new[] {
            "nintendo", "emummc", "sdbackup", "backup", "backups", "games", "usb_content",
            "switch/games", "switch/ports", "config/mm-tools/hats-staging", "config/mm-tools/managed-sysmodules.txt", "config/nx-fancontrol", "config/nexusmanager",
            "config/nexus-manager", "atmosphere/usb_content", "atmosphere/usb_badges",
            "atmosphere/config/usb_slot_preferences.bin", "atmosphere/usb_content-repair.pending",
            "atmosphere/automatic_backups", "atmosphere/crash_reports", "atmosphere/erpt_reports",
            "atmosphere/fatal_reports", "atmosphere/dumps", "atmosphere/logs"
        });
        foreach (var root in new[] { sd, source })
        {
            var ams = Paths.Checked(root, "atmosphere");
            if (!Directory.Exists(ams)) continue;
            foreach (var item in Paths.Children(ams))
            {
                var key = Paths.Key(Paths.Relative(root, item));
                if (key.StartsWith("atmosphere/usb_content-", StringComparison.Ordinal) ||
                    key.StartsWith("atmosphere/usb_map", StringComparison.Ordinal)) protectedPaths.Add(key);
            }
        }
        var hosts = Paths.Checked(sd, "atmosphere/hosts");
        if (Directory.Exists(hosts))
            foreach (var file in Paths.Children(hosts))
                if (!File.Exists(Paths.Checked(source, Paths.Relative(sd, file))))
                    protectedPaths.Add(Paths.Key(Paths.Relative(sd, file)));
        // Keep Android in place. Successful installs never restore old boot files.
        foreach (var name in new[] { "bootloader/ini/android.ini", "bootloader/ini/00-android.ini" })
            if (File.Exists(Paths.Checked(sd, name))) protectedPaths.Add(name);
        bool Excluded(string path) => Paths.Under(Paths.Key(path), HomeMenuTheme) || protectedPaths.Any(p => Paths.Under(Paths.Key(path), p));
        // Distinguish explicit exclusions from the implicit protection added
        // below for incoming title folders containing only user modifications.
        var explicitPaths = protectedPaths.ToArray();
        var modules = new Dictionary<string, string>();
        var packContents = Paths.Checked(source, "atmosphere/contents");
        if (Directory.Exists(packContents) && !Excluded("atmosphere/contents"))
            foreach (var folder in Paths.Children(packContents))
            {
                var relative = Paths.Relative(source, folder); var id = Path.GetFileName(folder).ToLowerInvariant();
                if (Excluded(relative)) continue;
                if (!System.Text.RegularExpressions.Regex.IsMatch(id, "^[0-9a-f]{16}$") || !File.Exists(Paths.Checked(source, relative + "/exefs.nsp"))) { protectedPaths.Add(Paths.Key(relative)); continue; }
                modules[id] = relative;
                foreach (var name in new[] { "romfs", "romfs.bin", "exefs", "cheats" }) protectedPaths.Add(Paths.Key(relative + "/" + name));
            }
        // A removed module can still launch via its boot flag. Retire only
        // known HATS service files, never arbitrary games or whole title trees.
        var retired = new List<string>();
        var previousModules = PreviousModules(Paths.Checked(sd, "manifest.json"));
        var contents = Paths.Checked(sd, "atmosphere/contents");
        if (Directory.Exists(contents))
            foreach (var item in Paths.Children(contents))
            {
                var id = Path.GetFileName(item).ToLowerInvariant();
                if (modules.ContainsKey(id)) continue;
                var relative = Paths.Relative(sd, item);
                if (Directory.Exists(item) && (id is "0000000000534c56" or "4200000000000010" or
                    "420000004e585250" or "4200000000484d59" || previousModules.Contains(id)))
                {
                    foreach (var name in new[] { "flags/boot2.flag", "exefs.nsp", "toolbox.json", "mitm.lst" })
                    {
                        var path = relative + "/" + name;
                        if (!explicitPaths.Any(p => Paths.Under(Paths.Key(path), p)) &&
                            File.Exists(Paths.Checked(sd, path))) retired.Add(path);
                    }
                }
                protectedPaths.Add(Paths.Key(relative));
            }

        var incoming = new List<string>(); var directories = new List<string>();
        void Scan(string folder)
        {
            foreach (var item in Paths.Children(folder))
            {
                var relative = Paths.Relative(source, item);
                if (Excluded(relative)) continue;
                Paths.Checked(source, relative);
                if (Directory.Exists(item)) { directories.Add(relative); Scan(item); } else incoming.Add(relative);
            }
        }
        Scan(source);
        var automatic = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var candidates = incoming.Where(p => p.StartsWith("switch/", StringComparison.OrdinalIgnoreCase) && (p.EndsWith(".nro", StringComparison.OrdinalIgnoreCase) || p.StartsWith("switch/.overlays/", StringComparison.OrdinalIgnoreCase) && p.EndsWith(".ovl", StringComparison.OrdinalIgnoreCase)));
        static string Owner(string path)
        {
            var parts = path.Split('/');
            if (parts.Length == 2 || parts[1].Equals(".overlays", StringComparison.OrdinalIgnoreCase)) return parts.Length <= 3 ? path : path[..path.LastIndexOf('/')];
            return parts[0] + "/" + parts[1];
        }
        void Protect(string path, string reason) { protectedPaths.Add(Paths.Key(path)); automatic.TryAdd(path, reason); }
        // The selected, verified HATS archive defines its utility files. A stale
        // name/author catalogue must not drop HOC, new overlays, or renamed apps.
        foreach (var relative in candidates)
        {
            var group = Owner(relative);
            if (Excluded(relative)) continue;
            if (Catalog.Current.GameNames.Contains(AppIdentifier.Normalize(Path.GetFileNameWithoutExtension(relative))))
            { Protect(group, "game, port or emulator name"); continue; }
            if (group != relative)
            {
                var reason = AppIdentifier.GameFolderReason(Paths.Checked(source, group))
                    ?? AppIdentifier.GameFolderReason(Paths.Checked(sd, group));
                if (reason != null) Protect(group, reason);
            }
        }
        var managedApps = candidates.Where(p => !Excluded(p)).Select(Paths.Key).ToHashSet();
        var managedDirs = managedApps.Select(p => p.Split('/')).Where(p => p.Length > 2).Select(p => p[1]).ToHashSet();
        var switchFolder = Paths.Checked(sd, "switch");
        if (Directory.Exists(switchFolder))
            foreach (var item in Paths.Children(switchFolder))
                if (Directory.Exists(item) && !directories.Any(p => Paths.Key(p) == "switch/" + Path.GetFileName(item).ToLowerInvariant()))
                {
                    var relative = Paths.Relative(sd, item);
                    if (!Excluded(relative)) Protect(relative, "unrelated app, game or port folder");
                }

        var replace = new List<string>(retired);
        void SelectReplacement(string relative)
        {
            if (Excluded(relative)) return;
            var target = Paths.Checked(sd, relative);
            if (!Paths.Exists(target)) return;
            if (protectedPaths.Any(p => Paths.Under(p, Paths.Key(relative))))
            {
                if (!Directory.Exists(target)) throw new IOException($"Protected folder conflicts with a file: {relative}");
                foreach (var child in Paths.Children(target)) SelectReplacement(Paths.Relative(sd, child));
            }
            else replace.Add(relative);
        }
        foreach (var folder in new[] { "atmosphere", "bootloader" })
        {
            var target = Paths.Checked(sd, folder);
            if (!Paths.Exists(target)) continue;
            if (!Directory.Exists(target)) throw new IOException($"Expected an SD card directory: {folder}");
            if (folder == "atmosphere") { foreach (var child in Paths.Children(target)) if (!Path.GetFileName(child).Equals("contents", StringComparison.OrdinalIgnoreCase)) SelectReplacement(Paths.Relative(sd, child)); }
            else SelectReplacement(folder);
        }
        foreach (var relative in modules.Values) SelectReplacement(relative);
        // Back up and remove the stale HOME Menu theme even when no pack file
        // replaces it. Never reinstall an incoming theme for an old firmware.
        if (Paths.Exists(Paths.Checked(sd, HomeMenuTheme))) replace.Add(HomeMenuTheme);
        var copies = new List<string>();
        foreach (var relative in incoming)
        {
            if (Excluded(relative)) continue;
            var target = Paths.Checked(sd, relative);
            // A HATS archive may ship older installer assets. Only fill in
            // missing files, as the Switch installer does on its own updates.
            if (Paths.Under(Paths.Key(relative), "config/mm-tools") && File.Exists(target))
            {
                Protect(relative, "existing MM installer resource");
                continue;
            }
            if (relative.StartsWith("switch/", StringComparison.OrdinalIgnoreCase) && Paths.Exists(target))
            {
                if (!File.Exists(target)) throw new IOException($"App file conflicts with an SD directory: {relative}");
                replace.Add(relative);
            }
            else if (Paths.Exists(target) && !File.Exists(target)) throw new IOException($"Pack file conflicts with an SD directory: {relative}");
            if (Paths.Exists(target) && !replace.Any(p => Paths.Under(Paths.Key(relative), Paths.Key(p)))) replace.Add(relative);
            copies.Add(relative);
        }
        // Fail before backup/removal if the pack is incomplete or an exclusion
        // would silently split an essential service from the rest of its files.
        var manifest = Paths.Checked(source, "manifest.json");
        if (File.Exists(manifest))
        {
            var planned = copies.Select(Paths.Key).ToHashSet();
            using var doc = JsonDocument.Parse(File.ReadAllText(manifest));
            if (doc.RootElement.TryGetProperty("components", out var components))
                foreach (var component in components.EnumerateObject())
                {
                    if (!component.Value.TryGetProperty("files", out var files)) continue;
                    foreach (var member in files.EnumerateArray())
                    {
                        var key = Paths.Key(member.GetString() ?? "");
                        if (key.StartsWith("atmosphere/contents/", StringComparison.Ordinal) &&
                            (key.EndsWith("/exefs.nsp") || key.EndsWith("/flags/boot2.flag")) &&
                            !Paths.Under(key, HomeMenuTheme) && (!planned.Contains(key) ||
                                (key.EndsWith("/exefs.nsp") && new FileInfo(Paths.Checked(source, key)).Length == 0)))
                            throw new InvalidDataException($"Missing or excluded {component.Name} file: {key}. Check the ZIP and protection list.");
                    }
                }
            foreach (var key in new[] { "atmosphere/package3", "bootloader/hekate_ipl.ini" })
                if (!planned.Contains(key) || new FileInfo(Paths.Checked(source, key)).Length == 0)
                    throw new InvalidDataException($"Missing, empty or protected boot file: {key}.");
        }
        var outputDirs = directories.Where(p => !Excluded(p)).ToArray();
        foreach (var relative in outputDirs)
        {
            var target = Paths.Checked(sd, relative);
            if (Paths.Exists(target) && !Directory.Exists(target)) throw new IOException($"Pack directory conflicts with an SD file: {relative}");
        }
        return new(replace.Distinct(StringComparer.OrdinalIgnoreCase).ToArray(), copies.ToArray(), outputDirs, protectedPaths.Order().ToArray(), modules.Keys.Order().ToArray(), automatic);
    }
}
