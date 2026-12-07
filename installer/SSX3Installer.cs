// SSX 3 PC port - installer and launcher.
//
// Gets this project's source (ssx3-recomp-source.zip of its release; no game code or data) and runs
// its scripts\build-ssx3.ps1 against the player's own original Xbox SSX 3 disc image, which installs
// the build tools, recompiles the game on this PC and produces the playable folder. Adapted from the
// SSX (2012) port's installer.
//
// For .NET Framework 4.x (part of Windows), built with Visual Studio's C# compiler (Roslyn):
//   installer\build-installer.ps1

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;

[assembly: AssemblyTitle("SSX 3 PC Port")]
[assembly: AssemblyDescription("Builds the SSX 3 PC port from your own original Xbox disc image")]
[assembly: AssemblyProduct("SSX 3 PC Port")]
[assembly: AssemblyCompany("AmarilloNL")]
[assembly: AssemblyCopyright("Copyright (c) 2026 AmarilloNL, MIT License")]
[assembly: AssemblyVersion("1.3.2.0")]
[assembly: AssemblyFileVersion("1.3.2.0")]
[assembly: AssemblyInformationalVersion("1.3.2")]

// Windows shell link (.lnk) interfaces, for the desktop shortcut.
[ComImport, Guid("00021401-0000-0000-C000-000000000046")] class ShellLink { }

[ComImport, InterfaceType(ComInterfaceType.InterfaceIsIUnknown), Guid("000214F9-0000-0000-C000-000000000046")]
interface IShellLinkW {
  void GetPath([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder file, int max, IntPtr data, int flags);
  void GetIDList(out IntPtr list);
  void SetIDList(IntPtr list);
  void GetDescription([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder name, int max);
  void SetDescription([MarshalAs(UnmanagedType.LPWStr)] string name);
  void GetWorkingDirectory([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder dir, int max);
  void SetWorkingDirectory([MarshalAs(UnmanagedType.LPWStr)] string dir);
  void GetArguments([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder args, int max);
  void SetArguments([MarshalAs(UnmanagedType.LPWStr)] string args);
  void GetHotkey(out short hotkey);
  void SetHotkey(short hotkey);
  void GetShowCmd(out int cmd);
  void SetShowCmd(int cmd);
  void GetIconLocation([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder path, int max, out int index);
  void SetIconLocation([MarshalAs(UnmanagedType.LPWStr)] string path, int index);
  void SetRelativePath([MarshalAs(UnmanagedType.LPWStr)] string path, int reserved);
  void Resolve(IntPtr hwnd, int flags);
  void SetPath([MarshalAs(UnmanagedType.LPWStr)] string file);
}

static class Program {
  [DllImport("user32.dll")] static extern bool SetProcessDPIAware();

  // ssx3-recomp.exe is the one program the player starts, from the folder SSX 3 lives in: it builds
  // the game into source\ next to itself, and everything the game keeps (saves, shader cache,
  // settings) stays in that folder too. It builds exactly its own release: the port's source is that
  // release's ssx3-recomp-source.zip, checked by its SHA-256. The Update button replaces this exe with
  // the latest release's (scripts\update-setup.ps1), which then rebuilds.
  // Without a built game it opens the setup; with one it opens on the Play page. Any other
  // arguments, or --play, start the game straight away with them (minus --play).
  [STAThread]
  static int Main(string[] args) {
    Install.RemoveReplacedExe();
    if (args.Length > 0 && Array.IndexOf(HeadlessOptions, args[0].Split('=')[0]) >= 0) return Headless(args);
    string folder = Install.Folder;
    // --rebuild: started by the Update button after replacing this exe; rebuilds with the ISO the game uses.
    bool rebuild = args.Length > 0 && args[0] == "--rebuild";
    bool setup = rebuild || (args.Length > 0 && args[0] == "--setup");
    if (!setup && args.Length > 0 && Install.Built(folder)) {
      try {
        Process game = Install.StartGame(folder, Array.FindAll(args, a => a != "--play"));
        // RecompLauncher (recomplauncher.json starts ssx3-recomp.exe --play) follows the program it
        // started: stay until the game closes, for its play time, save backups and exit codes.
        if (!Install.UnderLauncher) return 0;
        game.WaitForExit();
        return game.ExitCode;
      } catch (Exception ex) {
        MessageBox.Show("SSX 3 couldn't be started: " + ex.Message, "SSX 3", MessageBoxButtons.OK, MessageBoxIcon.Warning);
      }
    }
    try { SetProcessDPIAware(); } catch (Exception) { }
    Application.EnableVisualStyles();
    Application.SetCompatibleTextRenderingDefault(false);
    Application.Run(new InstallerForm(folder, setup, rebuild));
    return 0;
  }

  static readonly string[] HeadlessOptions = {
    "--game", "--iso", "--folder", "--portable", "--no-menu", "--prepare", "--accept-vs-license" };

  const string Usage = "Usage: ssx3-recomp.exe [--prepare] --game <your SSX 3 .iso, or its extracted folder> " +
                       "[--folder <folder>]";

  // Without a window, for a launcher: builds as the window does (into <folder>, by default the one
  // ssx3-recomp.exe is in; the game ends up in <folder>\source\dist\SSX3\ssx3.exe; no desktop
  // shortcut), the build's output on stdout. Options take their value after a space or after =.
  // --game (or --iso): the disc image, or the extracted disc's folder or its default.xbe.
  // Exit codes: 0 the game is built, 2 wrong options, 1 something unexpected, else the builder's
  // (scripts\build-ssx3.ps1): 10-12 the copy of the game, 30-32 the build tools, 40 a download,
  // 50 the build.
  // --prepare (RecompLauncher's setup step, recomplauncher.json): prints only "progress <0-1> <step>"
  // lines (the build's output still goes to build-ssx3.log) and, when it fails, the reason as its
  // last line.
  // --accept-vs-license: the setup screen's required tick for the Visual Studio Build Tools' license
  // (RecompLauncher enforces it); accepted, nothing more to do here.
  static int Headless(string[] args) {
    string iso = null;
    string folder = Install.Folder;
    bool prepare = false;
    for (int i = 0; i < args.Length; i++) {
      string name = args[i], value = null;
      int eq = name.IndexOf('=');
      if (name.StartsWith("--") && eq > 2) {
        value = name.Substring(eq + 1);
        name = name.Substring(0, eq);
      } else if (Array.IndexOf(new[] { "--game", "--iso", "--folder" }, name) >= 0) {
        if (i + 1 >= args.Length) { Console.Error.WriteLine(Usage); return 2; }
        value = args[++i];
      }
      if (name == "--iso" || name == "--game") iso = value;
      else if (name == "--folder") folder = value;
      else if (name == "--prepare" && value == null) prepare = true;
      else if (name == "--accept-vs-license" && value == null) { }
      else if (name == "--portable") { }  // always portable now; kept so older command lines still work
      else if (name == "--no-menu") { }  // (the Linux installer's option: one launcher command line for both)
      else { Console.Error.WriteLine(Usage); return 2; }
    }
    if (iso == null) { Console.Error.WriteLine(Usage); return 2; }
    if (!File.Exists(iso) && !Directory.Exists(iso)) { Console.WriteLine("Your copy of SSX 3 wasn't found: " + iso); return 10; }
    Action<string> line = delegate(string text) { if (text != null) Console.WriteLine(text); };
    PrepareProgress progress = prepare ? new PrepareProgress() : null;
    if (prepare) line = progress.OnLine;
    try {
      folder = Path.GetFullPath(folder);
      Install.UserData(folder);
      // RecompLauncher runs its setup step again for every release: this version built already.
      if (prepare && Install.Built(folder) && !Install.NeedsRebuild(folder)) {
        Console.WriteLine("progress 1 Already built");
        return 0;
      }
      if (prepare) Install.ClearBuilt(folder);  // written again when the build has finished
      int code = InstallerForm.Build(Path.GetFullPath(iso), folder, line, null);
      if (code == 0 && Install.Built(folder)) {
        Install.MarkBuilt(folder);
        return 0;
      }
      // The builder's reason (its ERROR line), last: RecompLauncher shows the last line with the code.
      Console.WriteLine(progress != null && progress.Error != null
                            ? progress.Error
                            : "The build failed. The full log is build-ssx3.log in " + Path.Combine(folder, "source"));
      return code >= 10 ? code : 50;
    } catch (Exception ex) {
      Console.Error.WriteLine(ex.ToString());
      Console.WriteLine("Setting up SSX 3 failed: " + ex.Message);
      return 1;
    }
  }
}

// --prepare's output: the build's steps and its ninja counts as RecompLauncher progress lines
// ("progress 0.42 Recompile the Xbox code"), the same progress the setup window shows.
class PrepareProgress {
  int stage;
  float shown = -1;
  // The builder's last "ERROR: ..." line, without the prefix: why it stopped.
  public string Error;

  public void OnLine(string text) {
    if (text == null) return;
    if (text.StartsWith("ERROR: ")) { Error = text.Substring(7).Trim(); return; }
    string name = stage == 2 ? InstallerForm.ToolOf(text) : null;
    if (name != null) {
      Console.WriteLine(string.Format(System.Globalization.CultureInfo.InvariantCulture,
                                      "progress {0:0.000} Installing {1}: Windows may ask for permission",
                                      Math.Max(shown, InstallerForm.StageStart[2]), name));
      return;
    }
    float frac = 0;
    if (text.StartsWith("==> ")) {
      int s = InstallerForm.StageOf(text.Substring(4));
      if (s <= stage && shown >= 0) return;
      if (s > stage) stage = s;
    } else {
      Match m = InstallerForm.NinjaStep.Match(text);
      if (!m.Success || stage != InstallerForm.BuildStage) return;
      float total = float.Parse(m.Groups[2].Value);
      if (total < 20) return;
      frac = float.Parse(m.Groups[1].Value) / total;
    }
    float value = Math.Min(.99f, InstallerForm.StageStart[stage] +
                                 (InstallerForm.StageStart[stage + 1] - InstallerForm.StageStart[stage]) * frac);
    if (value < shown + .005f) return;  // a line for each half percent at most
    shown = value;
    Console.WriteLine(string.Format(System.Globalization.CultureInfo.InvariantCulture, "progress {0:0.000} {1}",
                                    value, InstallerForm.Stages[stage]));
  }
}

// The SSX 3 folder is the one ssx3-recomp.exe is in: the build goes to source\ there, the game is
// source\dist\SSX3\ssx3.exe, and it always runs portable (a portable.txt next to ssx3.exe), so its
// saves, shader cache and settings stay in this folder too. Nothing is written anywhere else, and
// the folder can be moved or copied as a whole.
static class Install {
  public static string Self { get { return Path.GetFullPath(Application.ExecutablePath); } }
  public static string Folder { get { return Path.GetDirectoryName(Self); } }

  // Started by RecompLauncher, which installs and updates the port itself (RECOMPLAUNCHER=1).
  public static bool UnderLauncher { get { return Environment.GetEnvironmentVariable("RECOMPLAUNCHER") == "1"; } }

  public static string GameDir(string folder) { return Path.Combine(folder, "source\\dist\\SSX3"); }
  public static string GameExe(string folder) { return Path.Combine(GameDir(folder), "ssx3.exe"); }
  public static bool Built(string folder) { return File.Exists(GameExe(folder)); }

  // Makes the game portable (the game reads portable.txt, src/main.c) and returns where it keeps
  // its saves: the userdata folder next to ssx3.exe.
  public static string UserData(string folder) {
    string game = GameDir(folder), marker = Path.Combine(game, "portable.txt");
    if (!File.Exists(marker)) {
      Directory.CreateDirectory(game);
      File.WriteAllText(marker, "SSX 3 keeps its saves in the userdata folder here.\r\n");
    }
    return Path.Combine(game, "userdata");
  }

  // Files and folders in the SSX 3 folder other than ssx3-recomp.exe and what it makes there: the
  // setup warns when this exe was started from a busy folder such as Downloads.
  public static int Others(string folder) {
    int n = 0;
    try {
      foreach (string entry in Directory.EnumerateFileSystemEntries(folder)) {
        string name = Path.GetFileName(entry);
        if (!string.Equals(entry, Self, StringComparison.OrdinalIgnoreCase) &&
            !string.Equals(name, "source", StringComparison.OrdinalIgnoreCase) &&
            !string.Equals(name, SourceZipName, StringComparison.OrdinalIgnoreCase) &&
            !name.EndsWith(".iso", StringComparison.OrdinalIgnoreCase)) n++;
      }
    } catch (Exception) { }
    return n;
  }

  // ---- The port's source --------------------------------------------------------------------

  // The port's source isn't inside this exe (antivirus machine learning flags an exe that carries a
  // zip): it is ssx3-recomp-source.zip, a file of this exe's release. The exe carries its commit and
  // its SHA-256 (build-installer.ps1), so it still builds exactly that release.
  public const string SourceZipName = "ssx3-recomp-source.zip";

  static string Resource(string name) {
    using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream(name)) {
      return s == null ? null : new StreamReader(s).ReadToEnd().Trim();
    }
  }

  // Which commit of the port this exe builds.
  public static string SourceId { get { return Resource("source-id.txt"); } }
  static string SourceSha256 { get { return Resource("source-sha256.txt"); } }

  static string Sha256Of(string file) {
    using (var sha = System.Security.Cryptography.SHA256.Create())
    using (Stream s = File.OpenRead(file)) {
      return BitConverter.ToString(sha.ComputeHash(s)).Replace("-", "").ToLowerInvariant();
    }
  }

  // This exe's ssx3-recomp-source.zip: a copy next to it or in <folder> (kept from the last download,
  // so a rebuild works offline), else downloaded from this version's release into <folder>. Checked
  // against its SHA-256 either way.
  static string GetSourceZip(string folder, Action<string> onLine) {
    string expected = SourceSha256;
    if (expected == null) {
      throw new InvalidOperationException("This ssx3-recomp.exe doesn't know its source: build it with " +
                                          "installer\\build-installer.ps1.");
    }
    string file = Path.Combine(folder, SourceZipName);
    foreach (string have in new[] { Path.Combine(Path.GetDirectoryName(Self), SourceZipName), file }) {
      if (File.Exists(have) && Sha256Of(have) == expected) return have;
    }
    string url = "https://github.com/AmarilloNL/ssx3-recomp/releases/download/v" + AppVersion + "/" + SourceZipName;
    onLine("Downloading the port's source (" + SourceZipName + " of version " + AppVersion + ")");
    ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
    try {
      using (var web = new WebClient()) {
        web.Headers[HttpRequestHeader.UserAgent] = "ssx3-recomp";
        web.DownloadFile(url, file);
      }
    } catch (WebException ex) {
      throw new IOException("Couldn't download the port's source (" + SourceZipName + " of version " + AppVersion +
                            ") from GitHub: " + ex.Message + " Check your internet connection, or download " +
                            SourceZipName + " from the release page and put it next to ssx3-recomp.exe.", ex);
    }
    if (Sha256Of(file) != expected) {
      File.Delete(file);
      throw new InvalidDataException("the downloaded " + SourceZipName + " isn't the one this ssx3-recomp.exe " +
                                     AppVersion + " was built with. Download ssx3-recomp.exe again.");
    }
    return file;
  }

  static string Stamp(string folder, string name) { return Path.Combine(folder, "source\\" + name); }
  static string ReadStamp(string path) {
    try { return File.Exists(path) ? File.ReadAllText(path).Trim() : null; } catch (Exception) { return null; }
  }

  // The game is built, but from other source than this exe builds (an update replaced this exe,
  // or the game was built by an older installer): building again brings the game up to date.
  public static bool NeedsRebuild(string folder) {
    return Built(folder) && ReadStamp(Stamp(folder, ".ssx3-built")) != SourceId;
  }

  public static void ClearBuilt(string folder) {
    try { File.Delete(Stamp(folder, ".ssx3-built")); } catch (Exception) { }
  }

  public static void MarkBuilt(string folder) {
    try { File.WriteAllText(Stamp(folder, ".ssx3-built"), SourceId ?? ""); } catch (Exception) { }
  }

  // Unpacks this exe's source into <folder>\source, unless it is already there.
  // Earlier build output (tools, out, dist) stays, so a rebuild only redoes what changed.
  public static void UnpackSource(string folder, Action<string> onLine) {
    string source = Path.Combine(folder, "source"), stamp = Stamp(folder, ".ssx3-source");
    if (SourceId != null && ReadStamp(stamp) == SourceId && File.Exists(Path.Combine(source, "scripts\\build-ssx3.ps1"))) {
      onLine("The port's source (" + SourceId + ") is already unpacked.");
      return;
    }
    string zip = GetSourceZip(folder, onLine);
    using (Stream s = File.OpenRead(zip)) {
      using (var archive = new ZipArchive(s)) {
        foreach (var entry in archive.Entries) {  // one top-level folder, left out
          int slash = entry.FullName.IndexOf('/');
          string rel = slash >= 0 ? entry.FullName.Substring(slash + 1) : entry.FullName;
          if (rel.Length == 0) continue;
          string path = Path.Combine(source, rel.Replace('/', '\\'));
          if (rel.EndsWith("/")) { Directory.CreateDirectory(path); continue; }
          Directory.CreateDirectory(Path.GetDirectoryName(path));
          // Unchanged files keep their time; changed ones get the current time, not the commit's:
          // the build only recompiles files newer than its last build, and a release's commit can
          // be older than that build (the player built after the commit was made).
          if (SameContent(entry, path)) continue;
          entry.ExtractToFile(path, true);
          File.SetLastWriteTimeUtc(path, DateTime.UtcNow);
        }
      }
    }
    File.WriteAllText(stamp, SourceId ?? "");
    onLine("Unpacked the port's source (" + SourceId + ").");
  }

  static bool SameContent(ZipArchiveEntry entry, string path) {
    try {
      var file = new FileInfo(path);
      if (!file.Exists || file.Length != entry.Length) return false;
      using (Stream a = entry.Open())
      using (Stream b = file.OpenRead()) {
        byte[] x = new byte[65536], y = new byte[65536];
        int n;
        while ((n = a.Read(x, 0, x.Length)) > 0) {
          for (int got = 0, m; got < n; got += m) {
            m = b.Read(y, got, n - got);
            if (m == 0) return false;
          }
          for (int i = 0; i < n; i++) if (x[i] != y[i]) return false;
        }
        return b.ReadByte() < 0;
      }
    } catch (Exception) {
      return false;
    }
  }

  // ---- Updates (only from the Update button) ------------------------------------------------

  const string LatestReleaseApi = "https://api.github.com/repos/AmarilloNL/ssx3-recomp/releases/latest";

  // This exe's version, e.g. 1.6.0 (the releases are tagged v1.6.0).
  public static string AppVersion {
    get {
      var a = (AssemblyInformationalVersionAttribute)Attribute.GetCustomAttribute(
          Assembly.GetExecutingAssembly(), typeof(AssemblyInformationalVersionAttribute));
      return a != null ? a.InformationalVersion : "0.0.0";
    }
  }

  // The latest release's tag, and the download of its Windows zip with ssx3-recomp.exe (null when it has none).
  public static string LatestRelease(out string zipUrl) {
    ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
    using (var web = new WebClient()) {
      web.Headers[HttpRequestHeader.UserAgent] = "ssx3-recomp";
      string json = web.DownloadString(LatestReleaseApi);
      Match tag = Regex.Match(json, "\"tag_name\"\\s*:\\s*\"([^\"]+)\"");
      Match zip = Regex.Match(json, "\"browser_download_url\"\\s*:\\s*\"(https://[^\"]+/ssx3-recomp-v[^\"/]+-Windows-x64\\.zip)\"");
      zipUrl = zip.Success ? zip.Groups[1].Value : null;
      return tag.Success ? tag.Groups[1].Value : null;
    }
  }

  static Version ParseVersion(string text) {
    Version v;
    return text != null && Version.TryParse(text.TrimStart('v', 'V'), out v) ? v : null;
  }

  public static bool IsNewer(string tag) {
    Version latest = ParseVersion(tag), own = ParseVersion(AppVersion);
    return latest != null && own != null && latest > own;
  }

  // Windows PowerShell by its full path: on some PCs its folder isn't on the PATH (issue #15).
  public static string PowerShell() {
    string powershell = Path.Combine(Environment.SystemDirectory, "WindowsPowerShell\\v1.0\\powershell.exe");
    if (!File.Exists(powershell)) {
      throw new FileNotFoundException("Windows PowerShell, which builds the game, wasn't found at " + powershell +
                                      ". It is part of Windows; a repair of Windows (sfc /scannow) restores it.");
    }
    return powershell;
  }

  // Runs one of the port's scripts with Windows PowerShell, hidden. The scripts may run (RemoteSigned for
  // this process only), set through PowerShell's own variable: an -ExecutionPolicy switch on the command
  // line is what antivirus heuristics look for.
  public static ProcessStartInfo Script(string script, string arguments) {
    var info = new ProcessStartInfo(PowerShell(), "-NoProfile -File " + Quote(script) + " " + arguments);
    info.UseShellExecute = false;
    // Started from PowerShell 7 (pwsh), its module path would load PowerShell 7's modules into
    // Windows PowerShell, whose own commands (Get-FileHash...) then fail: let it use its own.
    info.EnvironmentVariables.Remove("PSModulePath");
    info.EnvironmentVariables["PSExecutionPolicyPreference"] = "RemoteSigned";
    info.CreateNoWindow = true;
    return info;
  }

  // Updates this setup to a release: the install's update script (scripts\update-setup.ps1 of the port's
  // source) waits for this setup to close, puts the ssx3-recomp.exe of the release's Windows zip in its
  // place and starts it to rebuild SSX 3. Close this setup right after.
  public static void StartUpdate(string folder, string zipUrl, string tag) {
    string script = Path.Combine(folder, "source\\scripts\\update-setup.ps1");
    if (!File.Exists(script)) {
      throw new FileNotFoundException("this install has no update script yet. Download ssx3-recomp.exe " + tag +
                                      " from the release page and put it in place of this one.");
    }
    using (Process.Start(Script(script, "-Url " + Quote(zipUrl) + " -Version " + Quote(tag) + " -Exe " + Quote(Self) +
                                        " -Folder " + Quote(folder) + " -WaitFor " + Process.GetCurrentProcess().Id))) { }
  }

  // Deletes the exe an update by an older setup replaced (it may still be closing).
  public static void RemoveReplacedExe() {
    string old = Self + ".old";
    if (!File.Exists(old)) return;
    var thread = new Thread(delegate() {
      for (int i = 0; i < 20 && File.Exists(old); i++) {
        try { File.Delete(old); } catch (Exception) { Thread.Sleep(250); }
      }
    });
    thread.IsBackground = true;
    thread.Start();
  }

  public static Process StartGame(string folder, string[] args) {
    UserData(folder);  // also an install built before the game was always portable
    string exe = GameExe(folder);
    var arguments = new StringBuilder();
    foreach (string arg in args) arguments.Append(arguments.Length > 0 ? " " : "").Append(Quote(arg));
    return Process.Start(new ProcessStartInfo(exe, arguments.ToString()) {
      WorkingDirectory = Path.GetDirectoryName(exe), UseShellExecute = false });
  }

  // One command-line argument, quoted the way the C runtime splits them again: a quote escaped and
  // the backslashes before it doubled, as are those at the end.
  internal static string Quote(string arg) {
    if (arg.Length > 0 && arg.IndexOfAny(new[] { ' ', '\t', '"' }) < 0) return arg;
    string s = Regex.Replace(arg, "(\\\\*)\"", "$1$1\\\"");
    return "\"" + Regex.Replace(s, "(\\\\+)$", "$1$1") + "\"";
  }

  // A copy of the game the builder takes: a disc image (.iso), or an extracted disc (its folder
  // with default.xbe, or that default.xbe). An extracted disc is the whole disc: default.xbe alone,
  // without the data folder next to it, has none of the game's files.
  public static bool IsGameCopy(string path) {
    if (string.IsNullOrEmpty(path)) return false;
    try {
      if (Path.GetFileName(path).Equals("default.xbe", StringComparison.OrdinalIgnoreCase) && File.Exists(path)) {
        path = Path.GetDirectoryName(path);
      } else if (File.Exists(path)) {
        return true;
      }
      return Directory.Exists(path) && File.Exists(Path.Combine(path, "default.xbe")) &&
             Directory.Exists(Path.Combine(path, "data"));
    } catch (Exception) {
      return false;
    }
  }

  // default.xbe without the rest of its disc next to it (see IsGameCopy).
  public static bool IsLoneXbe(string path) {
    try {
      return Path.GetFileName(path).Equals("default.xbe", StringComparison.OrdinalIgnoreCase) && File.Exists(path) &&
             !Directory.Exists(Path.Combine(Path.GetDirectoryName(path), "data"));
    } catch (Exception) {
      return false;
    }
  }

  // The copy the game was last built from (Build records it): the setup suggests it again when
  // updating. Null if there is none, or it is gone.
  public static string DiscFile(string folder) { return Path.Combine(folder, "source\\.ssx3-disc"); }
  public static string IsoOf(string folder) {
    string path = ReadStamp(DiscFile(folder));
    return path != null && IsGameCopy(path) ? path : null;
  }
}

// Theme: the look of the game's F1 settings menu (src/ssx3_menu.cpp), which follows the game's own
// menus: a sky panel under a deeper sky header with a white "• Title", a hollow orange band down the
// left and along the bottom, the chosen item on an orange bar, a slate strip at the foot, and the
// Nunito font. Shapes, colours and the font only; nothing of the game's own art.
static class Th {
  public static readonly Color SkyTL = Color.FromArgb(161, 204, 235), SkyBR = Color.FromArgb(230, 242, 252);
  public static readonly Color HeadL = Color.FromArgb(43, 92, 143), HeadR = Color.FromArgb(84, 143, 194);
  public static readonly Color Band = Color.FromArgb(237, 110, 20);     // the orange frame
  public static readonly Color Slate = Color.FromArgb(56, 97, 138);     // the foot strip
  public static readonly Color DashC = Color.FromArgb(217, 77, 94, 115);
  public static readonly Color White = Color.White;

  // Solid stand-in for the sky where a colour must be opaque (the form's own BackColor).
  public static readonly Color Bg = Color.FromArgb(196, 223, 244);
  public static readonly Color Surface = Color.White;                         // text fields, the log
  public static readonly Color Border = Color.FromArgb(120, 150, 180);
  public static readonly Color Accent = Color.FromArgb(184, 71, 10);          // the selection bar
  public static readonly Color AccentHover = Band;
  public static readonly Color AccentDown = Color.FromArgb(150, 56, 6);
  public static readonly Color Link = Color.FromArgb(138, 58, 0);             // orange text on the sky
  public static readonly Color Ink = White;                                   // text on the orange bar
  // Text on the sky: 4.5:1 or better on its darkest corner.
  public static readonly Color Text = Color.FromArgb(18, 36, 61);
  public static readonly Color Dim = Color.FromArgb(33, 56, 82);
  public static readonly Color Faint = Color.FromArgb(58, 76, 96);
  public static readonly Color Warn = Color.FromArgb(138, 58, 0);
  public static readonly Color Good = Color.FromArgb(15, 95, 40);
  public static readonly Color Bad = Color.FromArgb(155, 25, 20);
  public static readonly Color Caption = HeadL;

  // The window's layout, for the backdrop (set by InstallerForm before its controls are made).
  public static Size Client;
  public static int HeroH, RailW, FootY, FootH;

  public static readonly float Scale;
  static readonly FontFamily semiFamily, boldFamily;
  static readonly PrivateFontCollection fonts = new PrivateFontCollection();

  [DllImport("gdi32.dll")]
  static extern IntPtr AddFontMemResourceEx(IntPtr data, uint size, IntPtr reserved, ref uint count);

  static Th() {
    using (var g = Graphics.FromHwnd(IntPtr.Zero)) Scale = g.DpiX / 96f;
    semiFamily = LoadFont("Nunito-SemiBold.ttf", "Nunito SemiBold");
    boldFamily = LoadFont("Nunito-ExtraBold.ttf", "Nunito ExtraBold");
  }

  // A font carried in this exe (build-installer.ps1 embeds them), for GDI+ and for GDI (the labels
  // and TextRenderer). Segoe UI if it isn't there.
  static FontFamily LoadFont(string resource, string family) {
    try {
      using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream(resource)) {
        if (s != null) {
          var bytes = new byte[s.Length];
          s.Read(bytes, 0, bytes.Length);
          IntPtr mem = Marshal.AllocCoTaskMem(bytes.Length);  // kept for the program's life
          Marshal.Copy(bytes, 0, mem, bytes.Length);
          uint count = 0;
          AddFontMemResourceEx(mem, (uint)bytes.Length, IntPtr.Zero, ref count);
          fonts.AddMemoryFont(mem, bytes.Length);
          foreach (FontFamily f in fonts.Families) if (f.Name == family) return f;
        }
      }
    } catch (Exception) { }
    return new FontFamily("Segoe UI");
  }

  public static int D(float v) { return (int)Math.Round(v * Scale); }

  public static GraphicsPath Round(RectangleF r, float radius) {
    float d = Math.Min(radius * 2, Math.Min(r.Width, r.Height));
    var p = new GraphicsPath();
    if (d <= 0) { p.AddRectangle(r); return p; }
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.Right - d, r.Y, d, d, 270, 90);
    p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90);
    p.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
    p.CloseFigure();
    return p;
  }

  public static GraphicsPath Pill(RectangleF r) { return Round(r, r.Height / 2); }

  public static void Tick(Graphics g, Color c, float cx, float cy, float size, float width) {
    using (var pen = new Pen(c, width) { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round })
      g.DrawLines(pen, new[] { new PointF(cx - size * 0.45f, cy + size * 0.02f),
                               new PointF(cx - size * 0.12f, cy + size * 0.33f),
                               new PointF(cx + size * 0.48f, cy - size * 0.32f) });
  }

  // Body text: Nunito SemiBold. Titles, buttons and captions: Nunito ExtraBold.
  public static Font F(float pt, FontStyle style) { return new Font(semiFamily, pt, style & FontStyle.Italic); }
  public static Font Semi(float pt) { return new Font(boldFamily, pt, FontStyle.Regular); }

  public static Label Label(string text, Font font, Color color, int x, int y, int w, int h) {
    return new Label { Text = text, Font = font, ForeColor = color, BackColor = Color.Transparent,
                       Location = new Point(x, y), Size = new Size(w, h), UseMnemonic = false };
  }

  // Paints what lies behind control c, in the window's coordinates: the sky, the dashed rules, the
  // orange band and the slate foot strip. Every control paints this first, so the window reads as
  // one panel and the labels on it can be transparent.
  public static void Backdrop(Graphics g, Control c) {
    Form form = c.FindForm();
    Point o = form == null || form == c ? Point.Empty : form.PointToClient(c.PointToScreen(Point.Empty));
    GraphicsState state = g.Save();
    g.TranslateTransform(-o.X, -o.Y);
    var area = new Rectangle(o, c.Size);
    g.SmoothingMode = SmoothingMode.None;  // smoothed, the fill's edges would show as lines
    using (var sky = new LinearGradientBrush(new Rectangle(Point.Empty, Client), SkyTL, SkyBR,
                                             LinearGradientMode.ForwardDiagonal))
      g.FillRectangle(sky, area);
    g.SmoothingMode = SmoothingMode.AntiAlias;
    if (area.IntersectsWith(new Rectangle(0, HeroH, Client.Width, D(4))))
      Dashed(g, new PointF(D(40), HeroH), new PointF(Client.Width - D(24), HeroH));
    if (RailW > 0) Dashed(g, new PointF(RailW, HeroH + D(26)), new PointF(RailW, FootY - D(18)));
    DrawBand(g);
    var strip = new RectangleF(D(34), FootY, Client.Width - D(34) + D(30), FootH);
    using (var path = Round(strip, D(22)))
    using (var b = new SolidBrush(Slate)) g.FillPath(b, path);
    g.Restore(state);
  }

  static void Dashed(Graphics g, PointF a, PointF b) {
    float dash = D(7), gap = D(5), th = Math.Max(1, D(1.5f));
    bool horiz = b.X - a.X > b.Y - a.Y;
    float len = horiz ? b.X - a.X : b.Y - a.Y;
    using (var brush = new SolidBrush(DashC)) {
      for (float t = 0; t < len; t += dash + gap) {
        float e = Math.Min(t + dash, len);
        if (horiz) g.FillRectangle(brush, a.X + t, a.Y, e - t, th);
        else g.FillRectangle(brush, a.X, a.Y + t, th, e - t);
      }
    }
  }

  // Two parallel orange strokes down the left side, round the bottom-left corner and along the bottom.
  static void DrawBand(Graphics g) {
    float th = D(4), r = D(34), gap = D(10), inset = D(8);
    using (var pen = new Pen(Band, th)) {
      for (int k = 0; k < 2; k++) {
        float x = inset + k * gap, y = Client.Height - inset - k * gap, rr = r - k * gap;
        using (var path = new GraphicsPath()) {
          path.AddLine(x, HeroH + D(30) + k * gap, x, y - rr);
          path.AddArc(x, y - 2 * rr, 2 * rr, 2 * rr, 180, -90);
          path.AddLine(x + rr, y, Client.Width - D(90) - k * gap, y);
          g.DrawPath(pen, path);
        }
      }
    }
  }
}

class Painted : Control {
  public Painted() {
    SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint |
             ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
  }
  protected override void OnPaintBackground(PaintEventArgs e) { Th.Backdrop(e.Graphics, this); }
}

// Text with a link in it (all of it, or LinkArea), drawn on the backdrop with TextRenderer like the
// other controls. A LinkLabel would do, but it draws its text without ClearType here (blurry).
class Link : Painted {
  public Color LinkColor = Th.Link, ActiveLinkColor = Th.Accent;
  public LinkBehavior LinkBehavior = LinkBehavior.AlwaysUnderline;
  public ContentAlignment TextAlign = ContentAlignment.TopLeft;
  public LinkArea LinkArea = new LinkArea(0, -1);  // length -1: the whole text
  public event EventHandler LinkClicked;
  bool hover;
  readonly List<Rectangle> hits = new List<Rectangle>();
  const TextFormatFlags Flags = TextFormatFlags.NoPadding | TextFormatFlags.SingleLine | TextFormatFlags.NoPrefix;

  public Link() { ForeColor = Th.Faint; }

  public override bool AutoSize { get { return base.AutoSize; } set { base.AutoSize = value; Fit(); } }
  protected override void OnTextChanged(EventArgs e) { Fit(); Invalidate(); base.OnTextChanged(e); }
  protected override void OnFontChanged(EventArgs e) { Fit(); Invalidate(); base.OnFontChanged(e); }
  void Fit() {
    if (AutoSize) Size = new Size(Measure(Text) + Th.D(2), Font.Height + Th.D(2));
  }

  int Measure(string t) { return TextRenderer.MeasureText(t, Font, new Size(int.MaxValue, int.MaxValue), Flags).Width; }
  // How far text moves the pen, trailing spaces included (a bare measure is off by a few pixels).
  int Advance(string t) { return t.Length == 0 ? 0 : Measure(t + "|") - Measure("|"); }

  // The text wrapped to the width: each line's first character and length.
  List<KeyValuePair<int, int>> Lines() {
    var lines = new List<KeyValuePair<int, int>>();
    int start = 0;
    while (start < Text.Length) {
      int end = start;
      for (int next = Text.IndexOf(' ', end + 1); ; next = Text.IndexOf(' ', next + 1)) {
        int cut = next < 0 ? Text.Length : next;
        if (end > start && Measure(Text.Substring(start, cut - start)) > Width) break;
        end = cut;
        if (next < 0) break;
      }
      lines.Add(new KeyValuePair<int, int>(start, end - start));
      start = end + 1;
    }
    return lines;
  }

  protected override void OnPaint(PaintEventArgs e) {
    var g = e.Graphics;
    hits.Clear();
    bool underline = LinkBehavior != LinkBehavior.HoverUnderline || hover;
    int ls = LinkArea.Start, le = LinkArea.Length < 0 ? Text.Length : LinkArea.Start + LinkArea.Length;
    int y = 0;
    foreach (KeyValuePair<int, int> line in Lines()) {
      int s0 = line.Key, s3 = line.Key + line.Value;
      int s1 = Math.Max(s0, Math.Min(ls, s3)), s2 = Math.Max(s1, Math.Min(le, s3));
      int x = TextAlign == ContentAlignment.TopRight ? Width - Measure(Text.Substring(s0, s3 - s0)) : 0;
      // the line in up to three runs: before the link, the link, after it
      foreach (int[] run in new[] { new[] { s0, s1, 0 }, new[] { s1, s2, 1 }, new[] { s2, s3, 0 } }) {
        if (run[1] <= run[0]) continue;
        string t = Text.Substring(run[0], run[1] - run[0]);
        int x0 = x + Advance(Text.Substring(s0, run[0] - s0)), w = Advance(Text.Substring(s0, run[1] - s0)) - (x0 - x);
        Color c = run[2] == 1 ? (hover ? ActiveLinkColor : LinkColor) : ForeColor;
        TextRenderer.DrawText(g, t, Font, new Point(x0, y), c, Flags);
        if (run[2] == 1) {
          hits.Add(new Rectangle(x0, y, w, Font.Height));
          if (underline)
            using (var pen = new Pen(c, Math.Max(1, Th.Scale)))
              g.DrawLine(pen, x0, y + Font.Height - Th.D(3), x0 + w, y + Font.Height - Th.D(3));
        }
      }
      y += Font.Height;
    }
  }

  bool Over(Point p) { foreach (Rectangle r in hits) if (r.Contains(p)) return true; return false; }
  protected override void OnMouseMove(MouseEventArgs e) {
    bool now = Over(e.Location);
    if (now != hover) { hover = now; Cursor = now ? Cursors.Hand : Cursors.Default; Invalidate(); }
    base.OnMouseMove(e);
  }
  protected override void OnMouseLeave(EventArgs e) { if (hover) { hover = false; Cursor = Cursors.Default; Invalidate(); } base.OnMouseLeave(e); }
  protected override void OnMouseClick(MouseEventArgs e) {
    if (e.Button == MouseButtons.Left && Over(e.Location) && LinkClicked != null) LinkClicked(this, EventArgs.Empty);
    base.OnMouseClick(e);
  }
}

// A page or the foot: shows the backdrop, so its labels can be transparent.
class Sky : Panel {
  public Sky() {
    DoubleBuffered = true;
    SetStyle(ControlStyles.ResizeRedraw, true);
  }
  protected override void OnPaintBackground(PaintEventArgs e) { Th.Backdrop(e.Graphics, this); }
}

// The header: the deeper sky, "• SSX 3" in white with its line to the edge, the PC PORT tag and a
// subtitle (as the settings menu's "• Settings").
class Hero : Painted {
  protected override void OnPaint(PaintEventArgs e) {
    var g = e.Graphics;
    g.SmoothingMode = SmoothingMode.AntiAlias;
    g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
    float w = Width, h = Height;
    using (var bg = new LinearGradientBrush(new RectangleF(0, 0, w, h), Th.HeadL, Th.HeadR, 0f))
      g.FillRectangle(bg, 0, 0, w, h);
    // A soft light from the top right.
    using (var glow = new GraphicsPath()) {
      glow.AddEllipse(w * 0.55f, -h * 1.2f, w * 0.7f, h * 2.2f);
      using (var b = new PathGradientBrush(glow)) {
        b.CenterColor = Color.FromArgb(46, 255, 255, 255);
        b.SurroundColors = new[] { Color.FromArgb(0, 255, 255, 255) };
        g.FillPath(b, glow);
      }
    }

    using (var title = Th.Semi(30f))
    using (var pill = Th.Semi(9f))
    using (var sub = Th.F(10.5f, FontStyle.Regular))
    using (var white = new SolidBrush(Th.White))
    using (var shadow = new SolidBrush(Color.FromArgb(77, 0, 0, 0)))
    using (var soft = new SolidBrush(Color.FromArgb(235, 255, 255, 255))) {
      const string text = "• SSX 3";
      float x = Th.D(40), y = Th.D(14);
      g.DrawString(text, title, shadow, x + Th.D(2), y + Th.D(2));
      g.DrawString(text, title, white, x, y);
      SizeF ts = g.MeasureString(text, title);
      SizeF ps = g.MeasureString("PC PORT", pill);
      float mid = y + ts.Height * 0.56f;
      var pr = new RectangleF(x + ts.Width + Th.D(4), mid - (ps.Height + Th.D(6)) / 2, ps.Width + Th.D(14), ps.Height + Th.D(6));
      using (var path = Th.Pill(pr))
      using (var pen = new Pen(Th.White, Th.Scale * 1.4f)) g.DrawPath(pen, path);
      g.DrawString("PC PORT", pill, white, pr.X + Th.D(7), pr.Y + Th.D(3));
      g.FillRectangle(soft, pr.Right + Th.D(16), mid - Th.D(1), w - pr.Right - Th.D(16), Th.D(2));
      g.DrawString("Native Windows version, recompiled on your PC from your own original Xbox disc", sub, soft,
                   x + Th.D(3), y + ts.Height + Th.D(2));
    }
  }
}

class StepRail : Painted {
  public string[] Items = new string[0];
  public int Current;

  protected override void OnPaint(PaintEventArgs e) {
    var g = e.Graphics;
    g.SmoothingMode = SmoothingMode.AntiAlias;
    using (var f = Th.Semi(8f)) TextRenderer.DrawText(g, "SETUP", f, new Point(Th.D(42), Th.D(28)), Th.Faint);

    float cx = Th.D(56), r = Th.D(13), step = Th.D(58);
    for (int i = 0; i < Items.Length; i++) {
      float cy = Th.D(80) + i * step;
      bool done = i < Current, cur = i == Current;
      if (i < Items.Length - 1)
        using (var pen = new Pen(done ? Th.Slate : Color.FromArgb(110, Th.Faint), Th.D(2)))
          g.DrawLine(pen, cx, cy + r + Th.D(6), cx, cy + step - r - Th.D(6));
      if (cur)
        using (var path = Th.Pill(new RectangleF(cx - r - Th.D(5), cy - r - Th.D(5), Width - Th.D(18) - (cx - r - Th.D(5)),
                                                 2 * r + Th.D(10))))
        using (var b = new SolidBrush(Th.Accent)) g.FillPath(b, path);
      var circle = new RectangleF(cx - r, cy - r, 2 * r, 2 * r);
      if (done) {
        using (var b = new SolidBrush(Th.Slate)) g.FillEllipse(b, circle);
        Th.Tick(g, Th.White, cx, cy, r * 0.95f, Th.Scale * 2.2f);
      } else {
        using (var pen = new Pen(cur ? Th.White : Th.Faint, Th.Scale * 1.8f)) g.DrawEllipse(pen, circle);
        using (var f = Th.Semi(9f))
          TextRenderer.DrawText(g, (i + 1).ToString(), f, Rectangle.Round(circle), cur ? Th.White : Th.Faint,
                                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
      }
      using (var f = cur ? Th.Semi(10.5f) : Th.F(10.5f, FontStyle.Regular))
        TextRenderer.DrawText(g, Items[i], f, new Rectangle(Th.D(82), (int)(cy - r), Width - Th.D(100), (int)(2 * r)),
                              cur ? Th.White : done ? Th.Dim : Th.Faint, TextFormatFlags.VerticalCenter);
    }
  }
}

// A pill button: the orange bar (primary) or white (the others), as the settings menu's tabs.
class FlatButton : Button {
  public bool Primary;
  bool hover, down;

  public FlatButton(string text, bool primary) {
    Text = text;
    Primary = primary;
    SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
    Cursor = Cursors.Hand;
    Font = Th.Semi(10f);
  }

  protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
  protected override void OnMouseLeave(EventArgs e) { hover = down = false; Invalidate(); base.OnMouseLeave(e); }
  protected override void OnMouseDown(MouseEventArgs e) { down = true; Invalidate(); base.OnMouseDown(e); }
  protected override void OnMouseUp(MouseEventArgs e) { down = false; Invalidate(); base.OnMouseUp(e); }
  protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }

  protected override void OnPaint(PaintEventArgs e) {
    var g = e.Graphics;
    Th.Backdrop(g, this);
    g.SmoothingMode = SmoothingMode.AntiAlias;
    Color fill, border, text;
    if (!Enabled) {
      fill = Color.FromArgb(90, 255, 255, 255); border = Color.FromArgb(120, 255, 255, 255); text = Th.Faint;
    } else if (Primary) {
      fill = down ? Th.AccentDown : hover ? Th.AccentHover : Th.Accent; border = fill; text = Th.White;
    } else {
      fill = down ? Color.FromArgb(200, 230, 240) : hover ? Th.White : Color.FromArgb(225, 255, 255, 255);
      border = hover ? Th.Accent : Color.FromArgb(160, Th.Border); text = Th.Text;
    }
    var rect = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
    using (var path = Th.Pill(rect))
    using (var b = new SolidBrush(fill))
    using (var pen = new Pen(border, Th.Scale)) {
      g.FillPath(b, path);
      g.DrawPath(pen, path);
    }
    if (Focused && ShowFocusCues) {
      var ring = RectangleF.Inflate(rect, -Th.D(3), -Th.D(3));
      using (var path = Th.Pill(ring))
      using (var pen = new Pen(Primary ? Color.FromArgb(170, Th.White) : Color.FromArgb(150, Th.Accent), Th.Scale))
        g.DrawPath(pen, path);
    }
    TextRenderer.DrawText(g, Text, Font, ClientRectangle, text,
                          TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.SingleLine);
  }
}

class Check : CheckBox {
  bool hover;

  public Check(string text) {
    Text = text;
    SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
    Cursor = Cursors.Hand;
    Font = Th.F(10.5f, FontStyle.Regular);
  }

  protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
  protected override void OnMouseLeave(EventArgs e) { hover = false; Invalidate(); base.OnMouseLeave(e); }
  protected override void OnCheckedChanged(EventArgs e) { Invalidate(); base.OnCheckedChanged(e); }

  protected override void OnPaint(PaintEventArgs e) {
    var g = e.Graphics;
    Th.Backdrop(g, this);
    g.SmoothingMode = SmoothingMode.AntiAlias;
    float s = Th.D(20);
    var box = new RectangleF(1, (Height - s) / 2, s, s);
    using (var path = Th.Round(box, Th.D(5))) {
      using (var b = new SolidBrush(Checked ? Th.Accent : Th.White)) g.FillPath(b, path);
      using (var pen = new Pen(Checked || hover || Focused ? Th.Accent : Th.Border, Th.Scale * 1.4f)) g.DrawPath(pen, path);
    }
    if (Checked) Th.Tick(g, Th.White, box.X + s / 2, box.Y + s / 2, s * 0.62f, Th.Scale * 2.2f);
    int tx = (int)s + Th.D(12);
    TextRenderer.DrawText(g, Text, Font, new Rectangle(tx, 0, Width - tx, Height), Th.Text,
                          TextFormatFlags.VerticalCenter | TextFormatFlags.WordBreak);
  }
}

// Rounded white input box hosting a borderless TextBox.
class Field : Panel {
  public readonly TextBox Box = new TextBox();

  public Field() {
    DoubleBuffered = true;
    BackColor = Th.Surface;
    Box.BorderStyle = BorderStyle.None;
    Box.BackColor = Th.Surface;
    Box.ForeColor = Th.Text;
    Box.Font = Th.F(10.5f, FontStyle.Regular);
    Controls.Add(Box);
    Box.GotFocus += delegate { Invalidate(); };
    Box.LostFocus += delegate { Invalidate(); };
    Cursor = Cursors.IBeam;
  }

  protected override void OnClick(EventArgs e) { Box.Focus(); base.OnClick(e); }

  protected override void OnLayout(LayoutEventArgs e) {
    base.OnLayout(e);
    int pad = Th.D(16);
    Box.Location = new Point(pad, (Height - Box.Height) / 2);
    Box.Width = Width - 2 * pad;
  }

  protected override void OnPaintBackground(PaintEventArgs e) { Th.Backdrop(e.Graphics, this); }

  protected override void OnPaint(PaintEventArgs e) {
    var g = e.Graphics;
    g.SmoothingMode = SmoothingMode.AntiAlias;
    using (var path = Th.Pill(new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f)))
    using (var b = new SolidBrush(Th.Surface))
    using (var pen = new Pen(Box.Focused ? Th.Accent : Th.Border, Th.Scale * (Box.Focused ? 1.8f : 1.2f))) {
      g.FillPath(b, path);
      g.DrawPath(pen, path);
    }
  }
}

// Rounded white panel with a coloured edge, a title and wrapped body text, or a list of items.
class Card : Painted {
  public string Title = "", Body = "";
  // Instead of Body: one item per row, each with a dot.
  public string[] Items;
  public Color Tone = Th.Accent;
  readonly Font titleFont = Th.Semi(10.5f), bodyFont = Th.F(10f, FontStyle.Regular);

  public int FitHeight(int width) {
    int inner = width - Th.D(44);
    int t = TextRenderer.MeasureText(Title, titleFont, new Size(inner, 1000), TextFormatFlags.WordBreak).Height;
    return Th.D(18) + t + Th.D(6) + BodyHeight(inner) + Th.D(18);
  }

  int ItemHeight(string item, int inner) {
    return TextRenderer.MeasureText(item, bodyFont, new Size(inner - Th.D(18), 1000), TextFormatFlags.WordBreak).Height;
  }

  int BodyHeight(int inner) {
    if (Items == null) return TextRenderer.MeasureText(Body, bodyFont, new Size(inner, 1000), TextFormatFlags.WordBreak).Height;
    int h = 0;
    foreach (string item in Items) h += ItemHeight(item, inner) + Th.D(8);
    return h - Th.D(8);
  }

  protected override void OnPaint(PaintEventArgs e) {
    var g = e.Graphics;
    g.SmoothingMode = SmoothingMode.AntiAlias;
    using (var path = Th.Round(new RectangleF(0, 0, Width - 1, Height - 1), Th.D(16))) {
      using (var b = new SolidBrush(Color.FromArgb(170, 255, 255, 255))) g.FillPath(b, path);
      g.SetClip(path);
      using (var b = new SolidBrush(Tone)) g.FillRectangle(b, 0, 0, Th.D(5), Height);
      g.ResetClip();
      using (var pen = new Pen(Color.FromArgb(200, 255, 255, 255), Th.Scale)) g.DrawPath(pen, path);
    }
    int x = Th.D(24), inner = Width - Th.D(44);
    int th = TextRenderer.MeasureText(Title, titleFont, new Size(inner, 1000), TextFormatFlags.WordBreak).Height;
    TextRenderer.DrawText(g, Title, titleFont, new Rectangle(x, Th.D(18), inner, th), Tone, TextFormatFlags.WordBreak);
    if (Items == null) {
      TextRenderer.DrawText(g, Body, bodyFont, new Rectangle(x, Th.D(24) + th, inner, Height), Th.Text,
                            TextFormatFlags.WordBreak);
      return;
    }
    int y = Th.D(24) + th;
    float r = Th.Scale * 2.5f;
    foreach (string item in Items) {
      int h = ItemHeight(item, inner);
      float cy = y + bodyFont.Height / 2f;
      using (var b = new SolidBrush(Tone)) g.FillEllipse(b, x + Th.D(3), cy - r, 2 * r, 2 * r);
      TextRenderer.DrawText(g, item, bodyFont, new Rectangle(x + Th.D(18), y, inner - Th.D(18), h), Th.Text,
                            TextFormatFlags.WordBreak);
      y += h + Th.D(8);
    }
  }
}

class Bullets : Painted {
  public string[] Items = new string[0];
  readonly Font font = Th.F(10.5f, FontStyle.Regular);

  protected override void OnPaint(PaintEventArgs e) {
    var g = e.Graphics;
    g.SmoothingMode = SmoothingMode.AntiAlias;
    for (int i = 0; i < Items.Length; i++) {
      int y = i * Th.D(30);
      float r = Th.D(9), cy = y + Th.D(15);
      using (var b = new SolidBrush(Th.Accent)) g.FillEllipse(b, 0, cy - r, 2 * r, 2 * r);
      Th.Tick(g, Th.White, r, cy, r * 0.95f, Th.Scale * 1.8f);
      TextRenderer.DrawText(g, Items[i], font, new Rectangle(Th.D(30), y, Width - Th.D(30), Th.D(30)), Th.Text,
                            TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis);
    }
  }
}

class StageList : Painted {
  public string[] Items = new string[0];
  public int Current;
  public bool Failed;
  public int Pulse;

  protected override void OnPaint(PaintEventArgs e) {
    var g = e.Graphics;
    g.SmoothingMode = SmoothingMode.AntiAlias;
    for (int i = 0; i < Items.Length; i++) {
      int y = i * Th.D(34);
      float r = Th.D(9), cx = r + 1, cy = y + Th.D(17);
      var circle = new RectangleF(cx - r, cy - r, 2 * r, 2 * r);
      bool done = i < Current, cur = i == Current;
      Color textColor = Th.Faint;
      if (done) {
        using (var b = new SolidBrush(Th.Slate)) g.FillEllipse(b, circle);
        Th.Tick(g, Th.White, cx, cy, r, Th.Scale * 1.9f);
        textColor = Th.Dim;
      } else if (cur && Failed) {
        using (var b = new SolidBrush(Th.Bad)) g.FillEllipse(b, circle);
        using (var pen = new Pen(Th.White, Th.Scale * 1.9f)) {
          float k = r * 0.38f;
          g.DrawLine(pen, cx - k, cy - k, cx + k, cy + k);
          g.DrawLine(pen, cx - k, cy + k, cx + k, cy - k);
        }
        textColor = Th.Bad;
      } else if (cur) {
        using (var pen = new Pen(Th.Accent, Th.Scale * 1.8f)) g.DrawEllipse(pen, circle);
        int a = 110 + (int)(110 * Math.Sin(Pulse * 0.25));
        float k = r * 0.48f;
        using (var b = new SolidBrush(Color.FromArgb(a, Th.Band))) g.FillEllipse(b, cx - k, cy - k, 2 * k, 2 * k);
        textColor = Th.Text;
      } else {
        using (var pen = new Pen(Color.FromArgb(150, Th.Faint), Th.Scale * 1.6f)) g.DrawEllipse(pen, circle);
      }
      using (var f = cur ? Th.Semi(10.5f) : Th.F(10.5f, FontStyle.Regular))
        TextRenderer.DrawText(g, Items[i], f, new Rectangle(Th.D(32), y, Width - Th.D(32), Th.D(34)), textColor,
                              TextFormatFlags.VerticalCenter);
    }
  }
}

class Bar : Painted {
  public float Value;
  public bool Failed;
  public int Phase;

  protected override void OnPaint(PaintEventArgs e) {
    var g = e.Graphics;
    g.SmoothingMode = SmoothingMode.AntiAlias;
    float h = Height - 1;
    using (var track = Th.Pill(new RectangleF(0, 0, Width - 1, h)))
    using (var b = new SolidBrush(Color.FromArgb(170, 255, 255, 255))) g.FillPath(b, track);
    float fw = Math.Max(h, (Width - 1) * Math.Min(1f, Value));
    if (Value <= 0) return;
    var fill = new RectangleF(0, 0, fw, h);
    using (var path = Th.Pill(fill)) {
      if (Failed) {
        using (var b = new SolidBrush(Th.Bad)) g.FillPath(b, path);
        return;
      }
      using (var b = new LinearGradientBrush(new RectangleF(0, 0, fw + 1, h), Th.Accent, Th.Band, 0f))
        g.FillPath(b, path);
      if (Value < 1f) {
        float band = Th.D(140), x = (Phase * Th.D(7)) % (fw + band) - band;
        g.SetClip(path);
        using (var b = new LinearGradientBrush(new RectangleF(x, 0, band, h), Color.Transparent, Color.Transparent, 0f)) {
          var blend = new ColorBlend(3);
          blend.Colors = new[] { Color.FromArgb(0, 255, 255, 255), Color.FromArgb(120, 255, 255, 255), Color.FromArgb(0, 255, 255, 255) };
          blend.Positions = new[] { 0f, 0.5f, 1f };
          b.InterpolationColors = blend;
          g.FillRectangle(b, x, 0, band, h);
        }
        g.ResetClip();
      }
    }
  }
}

class Badge : Painted {
  protected override void OnPaint(PaintEventArgs e) {
    var g = e.Graphics;
    g.SmoothingMode = SmoothingMode.AntiAlias;
    var r = new RectangleF(1, 1, Width - 3, Height - 3);
    using (var b = new LinearGradientBrush(r, Th.Band, Th.Accent, 60f)) g.FillEllipse(b, r);
    Th.Tick(g, Th.White, Width / 2f, Height / 2f, Width * 0.42f, Th.Scale * 3.2f);
  }
}

class InstallerForm : Form {
  const string RepoUrl = "https://github.com/AmarilloNL/ssx3-recomp";

  [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int value, int size);

  internal static readonly string[] Stages = {
    "Unpack the port's source code", "Check your disc", "Install the build tools",
    "Get the build package", "Copy the game's files", "Recompile the Xbox code", "Build the PC version" };
  // Where each stage starts on the overall bar (the last entry is the end).
  internal static readonly float[] StageStart = { 0f, .02f, .04f, .12f, .16f, .26f, .40f, 1f };
  // The stage whose ninja lines ("[12/345]") move the bar.
  internal const int BuildStage = 6;
  internal static readonly Regex NinjaStep = new Regex(@"^\[(\d+)/(\d+)\]");
  static readonly Regex ToolLine =
      new Regex(@"^\s+installing (.+?)(?: \(.*\))?(?: with winget| from its official download)?(?:\.\.\.|\.)?$");

  // The build tool a build-ssx3.ps1 line says it's installing (CMake, Ninja, LLVM, Visual Studio's
  // Build Tools, Python), or null: it can take many minutes and Windows asks for permission (UAC),
  // so the build tools step says which one.
  internal static string ToolOf(string text) {
    Match m = ToolLine.Match(text);
    if (!m.Success) return null;
    string name = m.Groups[1].Value;
    if (name == "Kitware.CMake" || name == "cmake") return "CMake";
    if (name == "Ninja-build.Ninja" || name == "ninja") return "Ninja";
    if (name == "LLVM.LLVM") return "LLVM";
    if (name.StartsWith("Python")) return "Python";
    if (name.StartsWith("capstone")) return "capstone";
    return name;
  }

  readonly StepRail rail = new StepRail();
  readonly Panel[] pages = new Panel[4];
  readonly FlatButton backButton = new FlatButton("Back", false);
  readonly FlatButton nextButton = new FlatButton("Next", true);

  readonly Field isoField = new Field();
  readonly Field folderField = new Field();
  Label isoHint, folderHint;

  Label installTitle, installStatus, percentLabel, elapsedLabel;
  Link detailsLink;
  readonly Bar bar = new Bar();
  readonly StageList stageList = new StageList();
  readonly TextBox logBox = new TextBox();

  Label doneSub;
  readonly Check shortcutCheck = new Check("Create a desktop shortcut");
  // The SSX 3 folder: where this exe is (Install.Folder).
  readonly string folder;

  readonly System.Windows.Forms.Timer timer = new System.Windows.Forms.Timer();
  readonly object sync = new object();
  readonly StringBuilder pendingLog = new StringBuilder();
  int stage;
  float stageFrac;
  // The build tool being installed in the build tools step (ToolOf), for the status line.
  string tool;
  int uacCheck;
  bool uacOpen;
  Stopwatch clock = new Stopwatch();
  Process buildProcess;
  bool running, failed, cancelled, shortcutMade;
  // No game in the folder when this build started: a first install.
  bool firstBuild;
  // A middle dot between the parts of a subtitle: version or build time, then the folder.
  static readonly string Dot = "  " + (char)0xB7 + "  ";
  int page;

  // folder: the SSX 3 folder. With the game built there the window opens on the Play page, or with
  // setup on the Your game page (rebuild: and starts building at once); otherwise on Welcome.
  public InstallerForm(string folder, bool setup, bool rebuild) {
    this.folder = folder;
    Text = "SSX 3 PC Port";
    AutoScaleMode = AutoScaleMode.None;
    ClientSize = new Size(Th.D(900), Th.D(724));
    FormBorderStyle = FormBorderStyle.FixedSingle;
    MaximizeBox = false;
    StartPosition = FormStartPosition.CenterScreen;
    BackColor = Th.Bg;
    ForeColor = Th.Text;
    Font = Th.F(10f, FontStyle.Regular);
    Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);  // ssx3.ico, embedded at compile time

    // The foot strip sits above the orange band that runs along the bottom (Th.Backdrop).
    int heroH = Th.D(112), railW = Th.D(232), footH = Th.D(62);
    int footY = ClientSize.Height - Th.D(28) - footH;
    int contentH = footY - heroH;
    Th.Client = ClientSize; Th.HeroH = heroH; Th.RailW = railW; Th.FootY = footY; Th.FootH = footH;
    Controls.Add(new Hero { Bounds = new Rectangle(0, 0, ClientSize.Width, heroH) });
    rail.Items = new[] { "Welcome", "Your game", "Install", "Play" };
    rail.Bounds = new Rectangle(0, heroH, railW, contentH);
    Controls.Add(rail);

    for (int i = 0; i < pages.Length; i++) {
      pages[i] = new Sky { Bounds = new Rectangle(railW, heroH, ClientSize.Width - railW, contentH), Visible = false };
      Controls.Add(pages[i]);
    }
    BuildWelcome(pages[0]);
    BuildGame(pages[1]);
    BuildInstall(pages[2]);
    BuildDone(pages[3]);
    BuildFooter(footY, footH);
    string iso = Install.IsoOf(folder);
    if (iso != null) isoField.Box.Text = iso;

    timer.Interval = 80;
    timer.Tick += delegate { OnTick(); };
    if (!Install.Built(folder)) {
      ShowPage(0);
    } else if (setup) {
      ShowPage(1);
      // After an update: rebuild right away from the disc the game was built from.
      if (rebuild && iso != null) Shown += delegate { if (Valid()) StartBuild(); };
    } else {
      ShowPlayStatus();
      ShowPage(3);
    }
  }

  void ShowPlayStatus() {
    doneSub.Text = Install.NeedsRebuild(folder)
        ? "Version " + Install.AppVersion + " isn't built yet: click Rebuild."
        : "Version " + Install.AppVersion + Dot + folder;
  }

  protected override void OnHandleCreated(EventArgs e) {
    base.OnHandleCreated(e);
    try {
      int on = 1;
      DwmSetWindowAttribute(Handle, 20, ref on, 4);  // dark title bar: white caption text
      int color = Th.Caption.R | (Th.Caption.G << 8) | (Th.Caption.B << 16);
      DwmSetWindowAttribute(Handle, 35, ref color, 4);  // caption colour (Windows 11): the header's blue
    } catch (Exception) { }
  }

  protected override void OnPaintBackground(PaintEventArgs e) { Th.Backdrop(e.Graphics, this); }

  int PageWidth { get { return pages[0].Width - 2 * Th.D(40); } }

  void BuildWelcome(Panel p) {
    int x = Th.D(40), w = PageWidth;
    p.Controls.Add(Th.Label("Welcome", Th.Semi(17f), Th.Text, x, Th.D(26), w, Th.D(40)));
    p.Controls.Add(Th.Label("This sets up a native Windows version of SSX 3. The game's original Xbox code is " +
                            "recompiled to run directly on your PC: no emulator involved.",
                            Th.F(10.5f, FontStyle.Regular), Th.Dim, x, Th.D(70), w, Th.D(46)));
    p.Controls.Add(new Bullets {
      Items = new[] { "A steady 60 fps, as on the console",
                      "Drawn at up to 4x the original resolution, with SMAA or MSAA",
                      "Settings menu in game: F1, or Back + Start on a controller",
                      "Keyboard and controller, windowed or fullscreen, 4:3 or 16:9" },
      Bounds = new Rectangle(x, Th.D(122), w, Th.D(120)) });
    var card = new Card {
      Title = "You need your own copy of the game",
      Body = "This installer contains no game code, graphics, music or other EA content, and downloads none. " +
             "You need SSX 3 (Europe or USA) for the original Xbox, dumped to an ISO from your own disc.",
      Tone = Th.Warn };
    card.Bounds = new Rectangle(x, Th.D(254), w, card.FitHeight(w));
    p.Controls.Add(card);
    // The setup installs Microsoft's build tools when they're missing: say whose license that accepts.
    const string tools = "A PC without Microsoft's Visual Studio Build Tools gets them installed: by installing " +
                         "SSX 3 you accept the Visual Studio license terms.";
    var license = new Link { Text = tools, Font = Th.F(9.5f, FontStyle.Regular), ForeColor = Th.Faint, LinkColor = Th.Link, ActiveLinkColor = Th.Accent,
                                  Bounds = new Rectangle(x, card.Bottom + Th.D(14), w, Th.D(40)) };
    license.LinkArea = new LinkArea(tools.IndexOf("Visual Studio license terms"), "Visual Studio license terms".Length);
    license.LinkClicked += delegate { Process.Start("https://visualstudio.microsoft.com/license-terms/"); };
    p.Controls.Add(license);
  }

  void BuildGame(Panel p) {
    int x = Th.D(40), w = PageWidth;
    p.Controls.Add(Th.Label("Your game", Th.Semi(17f), Th.Text, x, Th.D(26), w, Th.D(40)));
    p.Controls.Add(Th.Label("Pick the disc image you made from your own SSX 3 disc. It is built in this program's folder.",
                            Th.F(10.5f, FontStyle.Regular), Th.Dim, x, Th.D(70), w, Th.D(24)));

    isoHint = AddPathRow(p, "Your SSX 3: disc image (.iso) or extracted default.xbe", isoField, Th.D(104), "Browse...", BrowseIso);
    // The folder is where ssx3-recomp.exe is: to use another, move ssx3-recomp.exe there.
    folderHint = AddPathRow(p, "SSX 3 folder", folderField, Th.D(198), "Open",
                            delegate { Process.Start(new ProcessStartInfo("explorer.exe", "\"" + folder + "\"")); });
    folderField.Box.Text = folder;
    folderField.Box.ReadOnly = true;
    folderField.Cursor = folderField.Box.Cursor = Cursors.Default;

    UpdateHints();
  }

  Label AddPathRow(Panel p, string caption, Field field, int y, string button, EventHandler browse) {
    int x = Th.D(40), w = PageWidth, browseW = Th.D(112), fieldH = Th.D(40);
    p.Controls.Add(Th.Label(caption, Th.Semi(10f), Th.Text, x, y, w, Th.D(24)));
    field.Bounds = new Rectangle(x, y + Th.D(26), w - browseW - Th.D(10), fieldH);
    field.Box.TextChanged += delegate { UpdateHints(); UpdateFooter(); };
    p.Controls.Add(field);
    var browseButton = new FlatButton(button, false) {
      Bounds = new Rectangle(x + w - browseW, y + Th.D(26), browseW, fieldH) };
    browseButton.Click += browse;
    p.Controls.Add(browseButton);
    var hint = Th.Label("", Th.F(9.5f, FontStyle.Regular), Th.Faint, x + Th.D(2), y + Th.D(70), w, Th.D(22));
    p.Controls.Add(hint);
    return hint;
  }

  void BuildInstall(Panel p) {
    int x = Th.D(40), w = PageWidth;
    installTitle = Th.Label("Installing SSX 3", Th.Semi(17f), Th.Text, x, Th.D(26), w - Th.D(130), Th.D(40));
    percentLabel = Th.Label("0%", Th.Semi(17f), Th.Accent, x + w - Th.D(130), Th.D(26), Th.D(130), Th.D(40));
    percentLabel.TextAlign = ContentAlignment.TopRight;
    installStatus = Th.Label("", Th.F(10.5f, FontStyle.Regular), Th.Dim, x, Th.D(70), w, Th.D(24));
    installStatus.AutoEllipsis = true;
    bar.Bounds = new Rectangle(x, Th.D(104), w, Th.D(10));
    elapsedLabel = Th.Label("", Th.F(9.5f, FontStyle.Regular), Th.Faint, x, Th.D(122), w / 2, Th.D(22));
    detailsLink = new Link { Text = "Show details", Font = Th.F(9.5f, FontStyle.Regular), LinkColor = Th.Link, ActiveLinkColor = Th.Accent,
                                  LinkBehavior = LinkBehavior.HoverUnderline, TextAlign = ContentAlignment.TopRight,
                                  Bounds = new Rectangle(x + w / 2, Th.D(122), w / 2, Th.D(22)) };
    detailsLink.LinkClicked += delegate { ShowLog(!logBox.Visible); };

    stageList.Items = Stages;
    stageList.Bounds = new Rectangle(x, Th.D(156), w, Stages.Length * Th.D(34));
    logBox.Multiline = true;
    logBox.ReadOnly = true;
    logBox.ScrollBars = ScrollBars.Vertical;
    logBox.BackColor = Th.Surface;
    logBox.ForeColor = Th.Dim;
    logBox.BorderStyle = BorderStyle.None;
    logBox.Font = new Font("Consolas", 9f);
    logBox.Bounds = new Rectangle(x, Th.D(154), w, p.Height - Th.D(166));
    logBox.Visible = false;
    p.Controls.AddRange(new Control[] { installTitle, percentLabel, installStatus, bar, elapsedLabel, detailsLink,
                                        stageList, logBox });
  }

  void BuildDone(Panel p) {
    int x = Th.D(40), w = PageWidth, badge = Th.D(56);
    p.Controls.Add(new Badge { Bounds = new Rectangle(x, Th.D(28), badge, badge) });
    p.Controls.Add(Th.Label("SSX 3 is ready", Th.Semi(17f), Th.Text, x + badge + Th.D(18), Th.D(26), w, Th.D(40)));
    doneSub = Th.Label("", Th.F(10f, FontStyle.Regular), Th.Dim, x + badge + Th.D(20), Th.D(64),
                       w - badge - Th.D(20), Th.D(24));
    doneSub.AutoEllipsis = true;
    p.Controls.Add(doneSub);

    var tips = new Card {
      Title = "Good to know",
      Items = new[] { "F1 (or Back + Start) opens the settings: resolution, anti-aliasing, display mode.",
                      "The game's files were copied from your disc into this folder: the disc image can go.",
                      "Saves and settings stay in this folder.",
                      Install.UnderLauncher ? "RecompLauncher keeps SSX 3 up to date."
                                            : "Check for updates gets the newest version and rebuilds SSX 3 with it." },
      Tone = Th.Accent };
    tips.Bounds = new Rectangle(x, Th.D(112), w, tips.FitHeight(w));
    p.Controls.Add(tips);

    int y = tips.Bottom + Th.D(18);
    shortcutCheck.Bounds = new Rectangle(x, y, w, Th.D(30));
    p.Controls.Add(shortcutCheck);

    var play = new FlatButton("Play SSX 3", true) { Bounds = new Rectangle(x, y + Th.D(46), Th.D(160), Th.D(44)) };
    play.Font = Th.Semi(11f);
    play.Click += delegate {
      MakeShortcut();
      try {
        Play();
        Close();
      } catch (Exception ex) {
        MessageBox.Show(this, "SSX 3 couldn't be started: " + ex.Message, "SSX 3", MessageBoxButtons.OK, MessageBoxIcon.Warning);
      }
    };
    var update = new FlatButton("Check for updates", false) {
      Bounds = new Rectangle(x + Th.D(172), y + Th.D(46), Th.D(180), Th.D(44)) };
    update.Click += delegate { MakeShortcut(); CheckForUpdates(update); };
    var dlc = new FlatButton("Rebuild", false) {
      Bounds = new Rectangle(x + Th.D(Install.UnderLauncher ? 172 : 364), y + Th.D(46), Th.D(170), Th.D(44)) };
    dlc.Click += delegate { MakeShortcut(); ShowPage(1); };
    var open = new Link { Text = "Open the SSX 3 folder", Font = Th.F(9.5f, FontStyle.Regular), LinkColor = Th.Link, ActiveLinkColor = Th.Accent,
                               LinkBehavior = LinkBehavior.HoverUnderline, AutoSize = true,
                               Location = new Point(x, y + Th.D(104)) };
    open.LinkClicked += delegate {
      Process.Start(new ProcessStartInfo("explorer.exe", "\"" + InstallFolder() + "\""));
    };
    p.Controls.Add(play);
    if (!Install.UnderLauncher) p.Controls.Add(update);  // RecompLauncher updates the port itself
    p.Controls.Add(dlc);
    p.Controls.Add(open);
  }

  // ---- Updates ----------------------------------------------------------------------------

  // The only time the port goes online: asks GitHub for the latest release and, when it's newer
  // and the player agrees, swaps this exe for that release's ssx3-recomp.exe, which then rebuilds.
  void CheckForUpdates(FlatButton button) {
    button.Enabled = false;
    doneSub.Text = "Checking for updates...";
    RunInBackground(delegate {
      string url;
      string tag = Install.LatestRelease(out url);
      Ui(delegate { button.Enabled = true; OnLatestRelease(tag, url, button); });
    }, delegate(Exception ex) {
      button.Enabled = true;
      doneSub.Text = "Couldn't check for updates: " + ex.Message;
    });
  }

  void OnLatestRelease(string tag, string url, FlatButton button) {
    if (!Install.IsNewer(tag)) {
      doneSub.Text = "SSX 3 is up to date (version " + Install.AppVersion + ").";
      return;
    }
    if (url == null) {
      doneSub.Text = "SSX 3 " + tag + " is out, but its release has no Windows download to update to.";
      if (MessageBox.Show(this, "SSX 3 " + tag + " is out, but its release has no Windows download to update to.\n\n" +
                          "Open the release page?", "SSX 3", MessageBoxButtons.YesNo, MessageBoxIcon.Information) ==
          DialogResult.Yes) Process.Start(RepoUrl + "/releases/latest");
      return;
    }
    if (MessageBox.Show(this, "SSX 3 " + tag + " is available (you have " + Install.AppVersion + ").\n\n" +
                        "Update now? This downloads the new ssx3-recomp.exe and rebuilds SSX 3 with it, which takes " +
                        "a few minutes. Your saves and settings stay.", "SSX 3", MessageBoxButtons.YesNo,
                        MessageBoxIcon.Question) != DialogResult.Yes) {
      doneSub.Text = "SSX 3 " + tag + " is available.";
      return;
    }
    try {
      Install.StartUpdate(folder, url, tag);
      Close();
    } catch (Exception ex) {
      doneSub.Text = "The update failed: " + ex.Message;
    }
  }

  // Runs work on a background thread; a failure goes to onError on the UI thread.
  void RunInBackground(Action work, Action<Exception> onError) {
    var thread = new Thread(delegate() {
      try { work(); } catch (Exception ex) { Ui(delegate { onError(ex); }); }
    });
    thread.IsBackground = true;
    thread.Start();
  }

  void Ui(Action action) { if (!IsDisposed) BeginInvoke(action); }

  void BuildFooter(int y, int h) {
    var foot = new Sky { Bounds = new Rectangle(0, y, ClientSize.Width, h) };
    var link = new Link { Text = "github.com/AmarilloNL/ssx3-recomp", Font = Th.F(9.5f, FontStyle.Regular),
                               LinkColor = Color.FromArgb(225, 236, 246),
                               ActiveLinkColor = Th.White, LinkBehavior = LinkBehavior.HoverUnderline, AutoSize = true,
                               Location = new Point(Th.D(58), (h - Th.D(18)) / 2) };
    link.LinkClicked += delegate { Process.Start(RepoUrl); };
    int bw = Th.D(124), bh = Th.D(40), by = (h - bh) / 2;
    nextButton.Bounds = new Rectangle(ClientSize.Width - Th.D(26) - bw, by, bw, bh);
    backButton.Bounds = new Rectangle(nextButton.Left - Th.D(12) - Th.D(104), by, Th.D(104), bh);
    nextButton.Click += delegate { Next(); };
    backButton.Click += delegate { Back(); };
    foot.Controls.AddRange(new Control[] { link, backButton, nextButton });
    Controls.Add(foot);
    AcceptButton = nextButton;
  }

  // ---- Navigation -------------------------------------------------------------------------

  void ShowPage(int p) {
    page = p;
    for (int i = 0; i < pages.Length; i++) pages[i].Visible = i == p;
    rail.Current = p == 3 ? 4 : p;
    rail.Invalidate();
    UpdateFooter();
    if (p == 1 && isoField.Box.Text.Length == 0) isoField.Box.Focus(); else nextButton.Focus();
  }

  void UpdateFooter() {
    backButton.Visible = page == 1 || (page == 2 && failed);
    nextButton.Enabled = true;
    nextButton.Primary = true;
    switch (page) {
      case 0: nextButton.Text = "Next"; break;
      case 1:
        nextButton.Text = !Install.Built(folder) ? "Install" : "Rebuild";
        nextButton.Enabled = Valid();
        break;
      case 2:
        nextButton.Text = running ? "Cancel" : "Retry";
        nextButton.Primary = !running;
        break;
      case 3: nextButton.Text = "Close"; nextButton.Primary = false; break;
    }
    nextButton.Invalidate();
  }

  bool Valid() {
    return Install.IsGameCopy(isoField.Box.Text.Trim());
  }

  // (The stop question is a method of its own: Bitdefender's IL:Trojan.MSILZilla.273593 matched this
  // method with it inside, as Visual Studio's compiler builds it; tested on VirusTotal.)
  void Next() {
    switch (page) {
      case 0: ShowPage(1); break;
      case 1: if (Valid()) StartBuild(); break;
      case 2: if (running) AskStop(); else StartBuild(); break;
      case 3: MakeShortcut(); Close(); break;
    }
  }

  void AskStop() {
    if (MessageBox.Show(this, "Stop the installation?", "SSX 3 PC Port Setup", MessageBoxButtons.YesNo,
                        MessageBoxIcon.Question) == DialogResult.Yes) StopBuild();
  }

  void Back() {
    if (page == 1) ShowPage(Install.Built(folder) ? 3 : 0);
    else if (page == 2 && !running) ShowPage(1);
  }

  void UpdateHints() {
    string iso = isoField.Box.Text.Trim();
    if (iso.Length == 0) {
      SetHint(isoHint, "SSX 3 (Europe or USA) for the original Xbox: the disc image, or default.xbe in the extracted disc's folder.",
              Th.Faint);
    } else if (Install.IsLoneXbe(iso)) {
      SetHint(isoHint, "Only default.xbe is in that folder: pick default.xbe in your whole extracted disc " +
                       "(the data folder next to it), or the disc image.", Th.Warn);
    } else if (File.Exists(iso) && Path.GetFileName(iso).Equals("default.xbe", StringComparison.OrdinalIgnoreCase)) {
      SetHint(isoHint, "Extracted disc found. It is checked before the build starts.", Th.Good);
    } else if (File.Exists(iso)) {
      SetHint(isoHint, string.Format("Disc image found ({0:0.0} GB). It is checked before the build starts.",
                                     new FileInfo(iso).Length / 1e9), Th.Good);
    } else {
      SetHint(isoHint, "File not found.", Th.Warn);
    }

    try {
      var drive = new DriveInfo(Path.GetPathRoot(folder));
      long gb = drive.AvailableFreeSpace >> 30;
      if (!Install.Built(folder) && Install.Others(folder) > 0) {
        SetHint(folderHint, "This folder has other files. Put ssx3-recomp.exe in a folder of its own first, e.g. C:\\Games\\SSX 3.",
                Th.Warn);
      } else {
        SetHint(folderHint, string.Format("{0} free on {1} (needs about 15 GB)", FormatGb(gb), drive.Name.TrimEnd('\\')),
                gb >= 15 ? Th.Faint : Th.Warn);
      }
    } catch (Exception) {
      SetHint(folderHint, "Needs about 15 GB of free space.", Th.Faint);
    }
  }

  static string FormatGb(long gb) { return gb >= 1024 ? string.Format("{0:0.0} TB", gb / 1024.0) : gb + " GB"; }

  static void SetHint(Label l, string text, Color c) { l.Text = text; l.ForeColor = c; }

  void BrowseIso(object sender, EventArgs e) {
    using (var dialog = new OpenFileDialog { Title = "Select your own SSX 3 (original Xbox): the disc image, or default.xbe in the extracted disc",
                                             Filter = "SSX 3 disc image or extracted default.xbe (*.iso, default.xbe)|*.iso;default.xbe|" +
                                                      "All files (*.*)|*.*" }) {
      if (dialog.ShowDialog(this) == DialogResult.OK) isoField.Box.Text = dialog.FileName;
    }
  }

  // ---- Build ------------------------------------------------------------------------------

  void StartBuild() {
    string iso = isoField.Box.Text.Trim();
    lock (sync) { stage = 0; stageFrac = 0; tool = null; pendingLog.Length = 0; }
    firstBuild = !Install.Built(folder);
    running = true;
    failed = cancelled = false;
    logBox.Clear();
    bar.Failed = stageList.Failed = false;
    installTitle.Text = "Installing SSX 3";
    installTitle.ForeColor = Th.Text;
    percentLabel.ForeColor = Th.Accent;
    installStatus.ForeColor = Th.Dim;
    ShowLog(false);
    clock = Stopwatch.StartNew();
    ShowPage(2);
    timer.Start();
    var worker = new Thread(delegate() {
      try {
        Install.UserData(folder);
      } catch (Exception ex) {
        OnLine("Couldn't set up " + Install.GameDir(folder) + ": " + ex.Message);
      }
      RunBuild(iso, folder);
    });
    worker.IsBackground = true;
    worker.Start();
  }

  static IntPtr buildJob;
  static Process buildMain;
  [DllImport("kernel32.dll")] static extern IntPtr CreateJobObject(IntPtr attributes, string name);
  [DllImport("kernel32.dll")] static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
  [DllImport("kernel32.dll")] static extern bool TerminateJobObject(IntPtr job, uint exitCode);
  [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);

  // Ends the build: the whole job, or PowerShell alone where the job couldn't be made.
  internal static void StopTree() {
    try {
      if (buildJob != IntPtr.Zero) TerminateJobObject(buildJob, 1);
      else if (buildMain != null && !buildMain.HasExited) buildMain.Kill();
    } catch (Exception) { }
  }

  // Unpacks this exe's source into <folder>\source and runs its builder
  // (scripts\build-ssx3.ps1), each output line to onLine; started gets the builder's process (to stop
  // it). Returns the builder's exit code. The builder downloads only build tools and packages it
  // doesn't have yet.
  internal static int Build(string iso, string folder, Action<string> onLine, Action<Process> started) {
    string source = Path.Combine(folder, "source");
    onLine("==> Unpacking the SSX 3 PC port source (no game files)");
    Install.UnpackSource(folder, onLine);
    try { File.WriteAllText(Install.DiscFile(folder), iso); } catch (Exception) { }  // suggested again on updates

    var info = Install.Script(Path.Combine(source, "scripts\\build-ssx3.ps1"), "-Iso " + Install.Quote(iso) + " -NoPause");
    info.RedirectStandardOutput = true;
    info.RedirectStandardError = true;
    // PowerShell writes redirected output in the console (OEM) code page; non-English
    // Windows messages are garbled when read as the ANSI default.
    var oem = Encoding.GetEncoding(System.Globalization.CultureInfo.CurrentCulture.TextInfo.OEMCodePage);
    info.StandardOutputEncoding = oem;
    info.StandardErrorEncoding = oem;
    info.WorkingDirectory = source;
    var process = new Process { StartInfo = info };
    process.OutputDataReceived += delegate(object s, DataReceivedEventArgs a) { onLine(a.Data); };
    process.ErrorDataReceived += delegate(object s, DataReceivedEventArgs a) { onLine(a.Data); };
    process.Start();
    // The build runs in a job object, so a cancel ends PowerShell and every cmake/ninja/clang it started.
    buildJob = CreateJobObject(IntPtr.Zero, null);
    if (buildJob != IntPtr.Zero && !AssignProcessToJobObject(buildJob, process.Handle)) { CloseHandle(buildJob); buildJob = IntPtr.Zero; }
    buildMain = process;
    if (started != null) started(process);
    process.BeginOutputReadLine();
    process.BeginErrorReadLine();
    process.WaitForExit();
    return process.ExitCode;
  }

  void RunBuild(string iso, string folder) {
    try {
      int code = Build(iso, folder, OnLine, delegate(Process p) { buildProcess = p; });
      bool ok = code == 0 && File.Exists(GameExe());
      if (ok) Install.MarkBuilt(folder);
      Finish(ok, ok ? "" : cancelled ? "Installation cancelled."
                         : "Something went wrong. The full log is saved as build-ssx3.log in the source folder.");
    } catch (Exception ex) {
      OnLine(ex.ToString());
      Finish(false, "Something went wrong: " + ex.Message);
    }
  }

  // Runs on the worker threads: queue the line for the log and track progress.
  void OnLine(string line) {
    if (line == null) return;
    lock (sync) {
      pendingLog.Append(line).Append("\r\n");
      if (line.StartsWith("==> ")) {
        int s = StageOf(line.Substring(4));
        if (s > stage) { stage = s; stageFrac = 0; }
        return;
      }
      // "  cmake: found", "  clang: C:\...\clang.exe": past that tool.
      if (stage == 2) tool = ToolOf(line) ?? (Regex.IsMatch(line, @"^\s+(.+: found|clang: .+)$") ? null : tool);
      Match m = NinjaStep.Match(line);
      if (m.Success && stage == BuildStage) {
        float total = float.Parse(m.Groups[2].Value);
        if (total >= 20) stageFrac = Math.Max(stageFrac, float.Parse(m.Groups[1].Value) / total);
      }
    }
  }

  // Whether Windows' permission prompt (UAC) is open: consent.exe shows it (checked on Windows 11 26200),
  // and its name is visible to programs that aren't elevated. Best effort: Windows doesn't promise that
  // name, and without it the step just shows its usual text.
  internal static bool UacPromptOpen() {
    Process[] found = Process.GetProcessesByName("consent");
    foreach (Process p in found) p.Dispose();
    return found.Length > 0;
  }

  internal static int StageOf(string text) {
    if (text.StartsWith("Unpacking the SSX 3")) return 0;
    if (text.StartsWith("Select your SSX 3")) return 1;
    if (text.StartsWith("Checking build tools")) return 2;
    if (text.StartsWith("Getting the build package") || text.StartsWith("Build package already")) return 3;
    if (text.StartsWith("Copying the game's files")) return 4;
    if (text.StartsWith("Recompiling SSX 3")) return 5;
    if (text.StartsWith("Building the PC version")) return 6;
    return -1;
  }

  void OnTick() {
    string text;
    int s;
    float frac;
    string installing;
    lock (sync) {
      text = pendingLog.ToString();
      pendingLog.Length = 0;
      s = stage;
      frac = stageFrac;
      installing = tool;
    }
    if (text.Length > 0) {
      if (logBox.TextLength > 600000) logBox.Text = logBox.Text.Substring(300000);
      logBox.AppendText(text);
    }
    if (running) {
      float value = Math.Min(.99f, StageStart[s] + (StageStart[s + 1] - StageStart[s]) * frac);
      bar.Value = Math.Max(bar.Value, value);
      percentLabel.Text = (int)(bar.Value * 100) + "%";
      stageList.Current = s;
      // Windows' permission prompt (UAC) for a build tool's installer can open minimized in the
      // taskbar, and the step waits for it: say so while it's open (checked about once a second).
      if (s == 2 && ++uacCheck % 12 == 0) uacOpen = UacPromptOpen();
      installStatus.Text = s == 2 && uacOpen ? "Windows is asking for administrator permission: allow it (look in the taskbar)." :
          s == 2 && installing != null ? "Installing " + installing + ": Windows may ask for permission." :
          Stages[s] + "..." + (s == 2 ? "  Windows may ask for administrator permission." :
                               s == BuildStage ? "  This is the longest step." : "");
    }
    TimeSpan t = clock.Elapsed;
    elapsedLabel.Text = "Elapsed " + (int)t.TotalMinutes + ":" + t.Seconds.ToString("00");
    bar.Phase++;
    stageList.Pulse++;
    bar.Invalidate();
    stageList.Invalidate();
    if (!running && text.Length == 0) timer.Stop();
  }

  void Finish(bool ok, string message) {
    if (InvokeRequired) { BeginInvoke(new Action<bool, string>(Finish), ok, message); return; }
    running = false;
    clock.Stop();
    if (ok) {
      bar.Value = 1;
      percentLabel.Text = "100%";
      stageList.Current = Stages.Length;
      TimeSpan t = clock.Elapsed;
      doneSub.Text = "Built in " + Math.Max(1, (int)Math.Round(t.TotalMinutes)) + " min" + Dot + folder;
      // Offered on the first install only: after an update or rebuild the box stays as it was, so
      // Check for updates or Close doesn't point the desktop shortcut at this folder unasked.
      if (firstBuild) shortcutCheck.Checked = true;
      ShowPage(3);
    } else {
      failed = true;
      bar.Failed = stageList.Failed = true;
      installTitle.Text = cancelled ? "Installation cancelled" : "Installation failed";
      installTitle.ForeColor = Th.Bad;
      percentLabel.ForeColor = Th.Bad;
      installStatus.Text = message;
      installStatus.ForeColor = Th.Bad;
      if (!cancelled) ShowLog(true);
      UpdateFooter();
    }
    OnTick();
  }

  void StopBuild() {
    cancelled = true;
    StopTree();
  }

  void ShowLog(bool show) {
    logBox.Visible = show;
    stageList.Visible = !show;
    detailsLink.Text = show ? "Hide details" : "Show details";
    if (show) { logBox.SelectionStart = logBox.TextLength; logBox.ScrollToCaret(); }
  }

  string InstallFolder() { return folder; }
  string GameExe() { return Install.GameExe(InstallFolder()); }

  void Play() { Install.StartGame(InstallFolder(), new string[0]); }

  void MakeShortcut() {
    if (!shortcutCheck.Checked || shortcutMade) return;
    shortcutMade = true;
    try {
      // The shortcut starts this ssx3-recomp.exe, which opens on the Play page.
      string exe = Install.Self;
      string lnk = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), "SSX 3.lnk");
      var link = (IShellLinkW)new ShellLink();
      link.SetPath(exe);
      link.SetWorkingDirectory(Path.GetDirectoryName(exe));
      link.SetDescription("SSX 3 PC port");
      link.SetIconLocation(exe, 0);
      ((System.Runtime.InteropServices.ComTypes.IPersistFile)link).Save(lnk, true);
    } catch (Exception) { }
  }

  protected override void OnFormClosing(FormClosingEventArgs e) {
    if (running) {
      if (MessageBox.Show(this, "SSX 3 is still being installed. Stop and close?", "SSX 3 PC Port Setup",
                          MessageBoxButtons.YesNo, MessageBoxIcon.Warning) == DialogResult.No) {
        e.Cancel = true;
        return;
      }
      StopBuild();
    }
    base.OnFormClosing(e);
  }
}
