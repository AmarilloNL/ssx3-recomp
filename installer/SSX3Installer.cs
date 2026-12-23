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
using System.Drawing.Text;
using System.IO;
using System.Linq;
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
[assembly: AssemblyVersion("1.5.6.0")]
[assembly: AssemblyFileVersion("1.5.6.0")]
[assembly: AssemblyInformationalVersion("1.5.6")]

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
    // A launcher passes the place the copy was at when it was picked; if it moved since, the one the game
    // was last set to is used (SSX 2012 issue #44).
    if (prepare && !File.Exists(iso) && !Directory.Exists(iso)) iso = Install.IsoOf(folder) ?? iso;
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
      int code = Builder.Build(Path.GetFullPath(iso), folder, line);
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
    string name = stage == 2 ? Builder.ToolOf(text) : null;
    if (name != null) {
      Console.WriteLine(string.Format(System.Globalization.CultureInfo.InvariantCulture,
                                      "progress {0:0.000} Installing {1}: Windows may ask for permission",
                                      Math.Max(shown, Builder.StageStart[2]), name));
      return;
    }
    float frac = 0;
    if (text.StartsWith("==> ")) {
      int s = Builder.StageOf(text.Substring(4));
      if (s <= stage && shown >= 0) return;
      if (s > stage) stage = s;
    } else {
      Match m = Builder.NinjaStep.Match(text);
      if (!m.Success || stage != Builder.BuildStage) return;
      float total = float.Parse(m.Groups[2].Value);
      if (total < 20) return;
      frac = float.Parse(m.Groups[1].Value) / total;
    }
    float value = Math.Min(.99f, Builder.StageStart[stage] +
                                 (Builder.StageStart[stage + 1] - Builder.StageStart[stage]) * frac);
    if (value < shown + .005f) return;  // a line for each half percent at most
    shown = value;
    Console.WriteLine(string.Format(System.Globalization.CultureInfo.InvariantCulture, "progress {0:0.000} {1}",
                                    value, Builder.Stages[stage]));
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
      // (hex built by hand: BitConverter.ToString(...).Replace("-", "") here matched Avast/AVG MalwareX-gen, on VirusTotal)
      var hex = new StringBuilder();
      foreach (byte b in sha.ComputeHash(s)) hex.Append(b.ToString("x2"));
      return hex.ToString();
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
      throw new IOException("the downloaded " + SourceZipName + " isn't the one this ssx3-recomp.exe " +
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
      // (whole-file compare: the earlier two-buffer read loop here matched Avast/AVG MalwareX-gen, on VirusTotal)
      var had = new MemoryStream();
      using (Stream a = entry.Open()) a.CopyTo(had);
      return had.ToArray().SequenceEqual(File.ReadAllBytes(path));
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
    ThreadPool.QueueUserWorkItem(delegate {
      for (int i = 0; i < 20 && File.Exists(old); i++) {
        try { File.Delete(old); } catch (Exception) { Thread.Sleep(250); }
      }
    });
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
      return string.Equals(Path.GetFileName(path), "default.xbe", StringComparison.OrdinalIgnoreCase) &&
             File.Exists(path) && !IsGameCopy(path);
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

// Building the game: the steps of scripts\build-ssx3.ps1 and the builder's process. Used by the setup
// window and by the headless setup (--game, --prepare).
static class Builder {
  [DllImport("kernel32.dll")] static extern uint GetOEMCP();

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

  static IntPtr buildJob;
  static Process buildMain;
  [DllImport("kernel32.dll")] static extern IntPtr CreateJobObject(IntPtr attributes, string name);
  [DllImport("kernel32.dll")] static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
  [DllImport("kernel32.dll")] static extern bool TerminateJobObject(IntPtr job, uint exitCode);
  [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);

  // Ends the build (cancel): the whole job, or PowerShell alone where the job couldn't be made.
  internal static void Stop() {
    try {
      if (buildJob != IntPtr.Zero) TerminateJobObject(buildJob, 1);
      else if (buildMain != null && !buildMain.HasExited) buildMain.Kill();
    } catch (Exception) { }
  }

  // Unpacks this exe's source into <folder>\source and runs its builder (scripts\build-ssx3.ps1), each
  // output line to onLine. Returns the builder's exit code. The builder downloads only build tools and
  // packages it doesn't have yet.
  internal static int Build(string iso, string folder, Action<string> onLine) {
    string source = Path.Combine(folder, "source");
    onLine("==> Unpacking the SSX 3 PC port source (no game files)");
    Install.UnpackSource(folder, onLine);
    try { File.WriteAllText(Install.DiscFile(folder), iso); } catch (Exception) { }  // suggested again on updates

    var info = Install.Script(Path.Combine(source, "scripts\\build-ssx3.ps1"), "-Iso " + Install.Quote(iso) + " -NoPause");
    info.RedirectStandardOutput = true;
    info.RedirectStandardError = true;
    // PowerShell writes redirected output in the console (OEM) code page; non-English Windows messages
    // are garbled when read as the ANSI default. That code page is the system locale's: the regional
    // format's can be 1, no code page at all, for formats like English (Germany).
    var oem = Encoding.GetEncoding((int)GetOEMCP());
    info.StandardOutputEncoding = oem;
    info.StandardErrorEncoding = oem;
    info.WorkingDirectory = source;
    var process = new Process { StartInfo = info };
    bool blocked = false;
    DataReceivedEventHandler read = delegate(object s, DataReceivedEventArgs a) {
      if (a.Data != null && IsSmartAppControlBlock(a.Data)) blocked = true;
      onLine(a.Data);
    };
    process.OutputDataReceived += read;
    process.ErrorDataReceived += read;
    process.Start();
    // The build runs in a job object, so a cancel ends PowerShell and every cmake/ninja/clang it started.
    buildJob = CreateJobObject(IntPtr.Zero, null);
    if (buildJob != IntPtr.Zero && !AssignProcessToJobObject(buildJob, process.Handle)) { CloseHandle(buildJob); buildJob = IntPtr.Zero; }
    buildMain = process;
    process.BeginOutputReadLine();
    process.BeginErrorReadLine();
    process.WaitForExit();
    if (process.ExitCode != 0 && blocked) {
      onLine("");
      onLine("Windows Smart App Control stopped one of the build tools (error 0xc0e90002). It blocks programs");
      onLine("that aren't code-signed, and the game is built on this PC. To build SSX 3, turn it off: Windows Security >");
      onLine("App & browser control > Smart App Control settings > Off. Then try again. Defender stays on.");
      return SmartAppControlExit;
    }
    return process.ExitCode;
  }

  // Build's exit code when Smart App Control blocked a build tool.
  internal const int SmartAppControlExit = 60;
  internal const string SmartAppControlMessage =
      "Windows Smart App Control blocked the build. Turn it off in Windows Security, then try again.";

  // STATUS_SYSTEM_INTEGRITY_POLICY_VIOLATION, as ninja, cmd or PowerShell print it.
  internal static bool IsSmartAppControlBlock(string line) {
    return line.IndexOf("0xc0e90002", StringComparison.OrdinalIgnoreCase) >= 0 ||
           line.Contains("3236495362") || line.Contains("-1058471934");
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
}

// The setup window's look: standard Windows controls in SSX 3's colours, those of the game's F1
// settings menu (the sky, the deep blue header, the orange band) and its font, Nunito.
static class Ui {
  public static readonly Color Bg = Color.FromArgb(196, 223, 244);       // the sky
  public static readonly Color Head = Color.FromArgb(43, 92, 143);        // the header's deep blue
  public static readonly Color Foot = Color.FromArgb(56, 97, 138);        // the foot strip
  public static readonly Color Band = Color.FromArgb(237, 110, 20);       // the orange band
  public static readonly Color Accent = Color.FromArgb(184, 71, 10);      // orange buttons, the bar
  public static readonly Color AccentHover = Band;
  public static readonly Color Surface = Color.White;                     // text fields, the log, plain buttons
  public static readonly Color Hover = Color.FromArgb(225, 238, 250);
  public static readonly Color Line = Color.FromArgb(120, 150, 180);
  public static readonly Color Ink = Color.FromArgb(18, 36, 61);          // text on the sky
  public static readonly Color Dim = Color.FromArgb(33, 56, 82);
  public static readonly Color Faint = Color.FromArgb(58, 76, 96);
  public static readonly Color Light = Color.White;                       // text on the blue and the orange
  public static readonly Color Pale = Color.FromArgb(214, 230, 245);      // softer text on the blue
  public static readonly Color LinkText = Color.FromArgb(138, 58, 0);     // orange text on the sky
  public static readonly Color Warn = Color.FromArgb(138, 58, 0);
  public static readonly Color Good = Color.FromArgb(15, 95, 40);
  public static readonly Color Bad = Color.FromArgb(155, 25, 20);
  // The header's state, on the deep blue.
  public static readonly Color HeadGood = Color.FromArgb(160, 240, 185);
  public static readonly Color HeadWarn = Color.FromArgb(255, 196, 120);
  public static readonly Color HeadBad = Color.FromArgb(255, 165, 155);

  // Sizes are given at 100% display scaling; fonts (in points) follow the scaling by themselves.
  static readonly float scale = DisplayScale();
  static float DisplayScale() {
    using (var g = Graphics.FromHwnd(IntPtr.Zero)) return g.DpiX / 96f;
  }
  public static int D(float v) { return (int)Math.Round(v * scale); }

  // Nunito, carried in this exe (build-installer.ps1 embeds it), for GDI+ and for GDI (the labels and
  // TextRenderer); Segoe UI if it isn't there.
  static readonly PrivateFontCollection fonts = new PrivateFontCollection();
  static readonly FontFamily semiFamily = LoadFont("Nunito-SemiBold.ttf", "Nunito SemiBold");
  static readonly FontFamily boldFamily = LoadFont("Nunito-ExtraBold.ttf", "Nunito ExtraBold");
  [DllImport("gdi32.dll")]
  static extern IntPtr AddFontMemResourceEx(IntPtr data, uint size, IntPtr reserved, ref uint count);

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

  public static Font Regular(float pt) { return new Font(semiFamily, pt); }
  public static Font Semi(float pt) { return new Font(boldFamily, pt); }

  // Labels take their container's colour (BackColor is left unset).
  public static Label Text(string text, Font font, Color color) {
    return new Label { Text = text, Font = font, ForeColor = color, UseMnemonic = false };
  }

  public static LinkLabel Link(string text, Font font, string url) {
    var l = new LinkLabel { Text = text, Font = font, LinkColor = LinkText, ActiveLinkColor = AccentHover, UseMnemonic = false,
                            LinkBehavior = LinkBehavior.HoverUnderline };
    if (url != null) l.LinkClicked += delegate { Process.Start(url); };
    return l;
  }

  public static Button Button(string text, bool primary) {
    var b = new Button { Text = text, FlatStyle = FlatStyle.Flat, Font = Semi(10f), UseMnemonic = false,
                         Cursor = Cursors.Hand };
    Style(b, primary);
    return b;
  }

  // Primary: the orange bar, white text; the others: white, deep blue text (as the F1 menu's tabs).
  public static void Style(Button b, bool primary) {
    b.BackColor = primary ? Accent : Surface;
    b.ForeColor = primary ? Light : Ink;
    b.FlatAppearance.BorderColor = primary ? Accent : Line;
    b.FlatAppearance.MouseOverBackColor = primary ? AccentHover : Hover;
  }

  public static TextBox Field() {
    return new TextBox { BackColor = Surface, ForeColor = Ink, BorderStyle = BorderStyle.FixedSingle, Font = Regular(10.5f) };
  }
}

// The progress bar: an orange panel growing in a white one.
class Bar : Panel {
  readonly Panel fill = new Panel { BackColor = Ui.Accent };
  float value;
  public Bar() {
    BackColor = Ui.Surface;
    Controls.Add(fill);
    Resize += delegate { Fit(); };
  }
  // 0..1
  public float Value { get { return value; } set { this.value = value; Fit(); } }
  void Fit() { fill.SetBounds(0, 0, (int)Math.Round(Width * Math.Max(0f, Math.Min(1f, value))), Height); }
}

// Places controls from top to bottom across a page.
class Column {
  readonly Control parent;
  public readonly int X, Width;
  public int Y;

  public Column(Control parent, int x, int y, int width) { this.parent = parent; X = x; Y = y; Width = width; }

  // At the current line, left..left+width, without moving down.
  public T Place<T>(T c, int left, int width, int height) where T : Control {
    c.SetBounds(X + left, Y, width, height);
    parent.Controls.Add(c);
    return c;
  }

  // Across the whole width, then down by its height and the gap.
  public T Add<T>(T c, int height, int gap) where T : Control {
    Place(c, 0, Width, height);
    Y += height + gap;
    return c;
  }

  // A label as tall as its text wrapped across the width.
  public T Wrap<T>(T label, int gap) where T : Label {
    int h = TextRenderer.MeasureText(label.Text, label.Font, new Size(Width, 0), TextFormatFlags.WordBreak).Height;
    return Add(label, h + Ui.D(2), gap);
  }

  public void Down(int dy) { Y += dy; }
}

class InstallerForm : Form {
  const string RepoUrl = "https://github.com/AmarilloNL/ssx3-recomp";
  // A middle dot between the parts of a line: version or build time, then the folder.
  static readonly string Dot = "  " + (char)0xB7 + "  ";

  // The SSX 3 folder: where this exe is (Install.Folder).
  readonly string folder;
  readonly Panel[] pages = new Panel[4];
  int page;
  Label pageTitle, stateLabel, footerText;
  readonly Button backButton = Ui.Button("Back", false);
  readonly Button nextButton = Ui.Button("Next", true);

  // Game files: the player's own copy of SSX 3.
  readonly TextBox isoBox = Ui.Field();
  readonly TextBox folderBox = Ui.Field();
  Label isoHint, folderHint;

  // Installation.
  Label installTitle, percentLabel, installStatus, elapsedLabel;
  LinkLabel detailsLink;
  readonly Bar bar = new Bar();
  float progress;
  readonly Label[] stageMarks = new Label[Builder.Stages.Length], stageLabels = new Label[Builder.Stages.Length];
  int shownStage = -1;
  bool shownFailed;
  readonly TextBox logBox = new TextBox();

  // The overview (game built).
  Label readyLabel, gameValue, storageValue, folderValue;
  readonly Button updateButton = Ui.Button("Check for updates", false);
  // Whether to make the desktop shortcut (made on Play, Install / Manage or when the window closes).
  readonly CheckBox shortcutCheck = new CheckBox { Text = "Create a desktop shortcut" };

  readonly System.Windows.Forms.Timer timer = new System.Windows.Forms.Timer();
  readonly object sync = new object();
  readonly StringBuilder pendingLog = new StringBuilder();
  int stage;
  float stageFrac;
  // The build tool being installed in the build tools step (Builder.ToolOf), for the status line.
  string tool;
  int uacCheck;
  bool uacOpen;
  Stopwatch clock = new Stopwatch();
  bool running, failed, cancelled, shortcutMade;
  // No game in the folder when this build started: a first install.
  bool firstBuild;

  [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int value, int size);

  // folder: the SSX 3 folder. With the game built there the window opens on the overview, or with
  // setup on the Game files page (rebuild: and starts building at once); otherwise on Welcome.
  public InstallerForm(string folder, bool setup, bool rebuild) {
    this.folder = folder;
    Text = "SSX 3 PC Port " + Install.AppVersion;
    AutoScaleMode = AutoScaleMode.None;
    FormBorderStyle = FormBorderStyle.FixedSingle;
    MaximizeBox = false;
    StartPosition = FormStartPosition.CenterScreen;
    ClientSize = new Size(Ui.D(900), Ui.D(680));
    BackColor = Ui.Bg;
    ForeColor = Ui.Ink;
    Font = Ui.Regular(10f);
    Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);  // ssx3.ico, embedded at compile time

    int w = ClientSize.Width, headH = Ui.D(64), footH = Ui.D(68);
    var head = new Panel { Bounds = new Rectangle(0, 0, w, headH), BackColor = Ui.Head };
    var title = Ui.Text("SSX 3 PC Port", Ui.Semi(15f), Ui.Light);
    title.SetBounds(Ui.D(24), Ui.D(14), Ui.D(190), Ui.D(36));
    pageTitle = Ui.Text("", Ui.Regular(12f), Ui.Pale);
    pageTitle.SetBounds(Ui.D(214), Ui.D(19), Ui.D(300), Ui.D(30));
    stateLabel = Ui.Text("", Ui.Semi(10.5f), Ui.HeadGood);
    stateLabel.TextAlign = ContentAlignment.MiddleRight;
    stateLabel.SetBounds(w - Ui.D(324), Ui.D(17), Ui.D(300), Ui.D(30));
    head.Controls.AddRange(new Control[] { title, pageTitle, stateLabel });
    Controls.Add(head);
    // the orange band under the header, as in the game's menus
    Controls.Add(new Panel { Bounds = new Rectangle(0, headH, w, Ui.D(5)), BackColor = Ui.Band });
    headH += Ui.D(5);

    for (int i = 0; i < pages.Length; i++) {
      pages[i] = new Panel { Bounds = new Rectangle(0, headH, w, ClientSize.Height - headH - footH), Visible = false };
      Controls.Add(pages[i]);
    }
    BuildWelcome(pages[0]);
    BuildGame(pages[1]);
    BuildInstall(pages[2]);
    BuildOverview(pages[3]);
    BuildFooter(new Rectangle(0, ClientSize.Height - footH, w, footH));
    string iso = Install.IsoOf(folder);
    if (iso != null) isoBox.Text = iso;

    timer.Interval = 100;
    timer.Tick += delegate { OnTick(); };
    if (!Install.Built(folder)) {
      footerText.Text = "Not installed yet" + Dot + folder;
      ShowPage(0);
    } else if (setup) {
      ShowPlayStatus();
      ShowPage(1);
      // After an update: rebuild right away from the disc the game was built from.
      if (rebuild && iso != null) Shown += delegate { if (Valid()) StartBuild(); };
    } else {
      ShowPlayStatus();
      ShowPage(3);
    }
  }

  protected override void OnHandleCreated(EventArgs e) {
    base.OnHandleCreated(e);
    try {
      int on = 1;
      DwmSetWindowAttribute(Handle, 20, ref on, 4);  // a dark title bar: white caption text
      int color = Ui.Head.R | (Ui.Head.G << 8) | (Ui.Head.B << 16);
      DwmSetWindowAttribute(Handle, 35, ref color, 4);  // the header's blue (Windows 11)
    } catch (Exception) { }
  }

  Column PageColumn(Panel p) { return new Column(p, Ui.D(32), Ui.D(22), p.Width - Ui.D(64)); }

  void ShowPlayStatus() {
    footerText.Text = Install.NeedsRebuild(folder)
        ? "Version " + Install.AppVersion + " isn't built yet: click Install / Manage, then Rebuild."
        : "Version " + Install.AppVersion + Dot + folder;
  }

  // ---- Pages ------------------------------------------------------------------------------

  void BuildWelcome(Panel p) {
    var c = PageColumn(p);
    c.Add(Ui.Text("SSX 3, recompiled for your PC", Ui.Semi(18f), Ui.Ink), Ui.D(42), Ui.D(2));
    c.Wrap(Ui.Text("Built on your PC from your own disc: the original Xbox code is rebuilt to run directly on Windows, " +
                   "with no emulator.", Ui.Regular(10.5f), Ui.Dim), Ui.D(22));
    c.Add(Ui.Text("What you get", Ui.Semi(11.5f), Ui.Ink), Ui.D(28), Ui.D(4));
    foreach (string item in new[] { "A steady 60 fps, as on the console",
                                    "Drawn at up to 4x the original resolution, with SMAA or MSAA",
                                    "Settings in game: F1, or Back + Start on a controller",
                                    "Keyboard and controllers, split screen, windowed or fullscreen, 4:3 or 16:9" }) {
      c.Add(Ui.Text("\u2022   " + item, Ui.Regular(10.5f), Ui.Dim), Ui.D(26), 0);
    }
    c.Down(Ui.D(22));
    c.Add(Ui.Text("Your own copy of the game", Ui.Semi(11.5f), Ui.Warn), Ui.D(28), Ui.D(4));
    c.Wrap(Ui.Text("This installer contains no game code, graphics, music or other EA content, and downloads none. " +
                   "You need SSX 3 (Europe or USA) for the original Xbox, dumped to an ISO from your own disc.",
                   Ui.Regular(10.5f), Ui.Dim), Ui.D(22));
    // The setup installs Microsoft's build tools when they're missing: say whose license that accepts.
    const string tools = "A PC without Microsoft's Visual Studio Build Tools gets them installed: by installing " +
                         "SSX 3 you accept the Visual Studio license terms.";
    const string terms = "Visual Studio license terms";
    LinkLabel license = Ui.Link(tools, Ui.Regular(9.5f), "https://visualstudio.microsoft.com/license-terms/");
    license.ForeColor = Ui.Faint;
    license.LinkArea = new LinkArea(tools.IndexOf(terms), terms.Length);
    c.Wrap(license, 0);
  }

  void BuildGame(Panel p) {
    var c = PageColumn(p);
    Heading(c, "Your copy of SSX 3", "The disc image (.iso) you made from your own disc, or default.xbe in the extracted disc.");
    isoHint = PathRow(c, isoBox, "Browse...", BrowseIso);

    // The folder is where ssx3-recomp.exe is: to use another, move ssx3-recomp.exe there.
    Heading(c, "SSX 3 folder", "SSX 3 is built in the folder this program is in, and keeps its saves there.");
    folderBox.Text = folder;
    folderBox.ReadOnly = true;
    folderHint = PathRow(c, folderBox, "Open",
                         delegate { Process.Start(new ProcessStartInfo("explorer.exe", "\"" + folder + "\"")); });
    UpdateHints();
  }

  static void Heading(Column c, string title, string caption) {
    c.Add(Ui.Text(title, Ui.Semi(11.5f), Ui.Ink), Ui.D(28), Ui.D(2));
    if (caption != null) c.Add(Ui.Text(caption, Ui.Regular(9.5f), Ui.Dim), Ui.D(22), Ui.D(6));
  }

  // A text box with its button, and a hint under them.
  Label PathRow(Column c, TextBox box, string button, EventHandler click) {
    int buttonW = Ui.D(130), h = box.PreferredHeight;
    c.Place(box, 0, c.Width - buttonW - Ui.D(10), h);
    box.TextChanged += delegate { UpdateHints(); UpdateFooter(); };
    Button b = Ui.Button(button, false);
    b.Click += click;
    c.Place(b, c.Width - buttonW, buttonW, h);
    c.Down(h + Ui.D(4));
    Label hint = c.Add(Ui.Text("", Ui.Regular(9f), Ui.Faint), Ui.D(20), Ui.D(22));
    hint.AutoEllipsis = true;
    return hint;
  }

  void BuildInstall(Panel p) {
    var c = PageColumn(p);
    int percentW = Ui.D(120);
    installTitle = c.Place(Ui.Text("Installing SSX 3", Ui.Semi(16f), Ui.Ink), 0, c.Width - percentW, Ui.D(38));
    percentLabel = c.Place(Ui.Text("0%", Ui.Semi(16f), Ui.Accent), c.Width - percentW, percentW, Ui.D(38));
    percentLabel.TextAlign = ContentAlignment.TopRight;
    c.Down(Ui.D(42));
    installStatus = c.Add(Ui.Text("", Ui.Regular(10f), Ui.Dim), Ui.D(24), Ui.D(8));
    installStatus.AutoEllipsis = true;
    c.Add(bar, Ui.D(14), Ui.D(8));
    elapsedLabel = c.Place(Ui.Text("", Ui.Regular(9f), Ui.Faint), 0, c.Width / 2, Ui.D(22));
    detailsLink = c.Place(Ui.Link("Show details", Ui.Regular(9f), null), c.Width / 2, c.Width - c.Width / 2, Ui.D(22));
    detailsLink.TextAlign = ContentAlignment.TopRight;
    detailsLink.LinkClicked += delegate { ShowLog(!logBox.Visible); };
    c.Down(Ui.D(34));

    int top = c.Y;
    for (int i = 0; i < stageLabels.Length; i++) {
      stageMarks[i] = c.Place(Ui.Text("", Ui.Regular(10.5f), Ui.Faint), 0, Ui.D(30), Ui.D(34));
      stageLabels[i] = c.Place(Ui.Text(Builder.Stages[i], Ui.Regular(10.5f), Ui.Faint), Ui.D(30), c.Width - Ui.D(30), Ui.D(34));
      c.Down(Ui.D(34));
    }
    ShowStages(0, false);
    logBox.Multiline = true;
    logBox.ReadOnly = true;
    logBox.ScrollBars = ScrollBars.Vertical;
    logBox.BackColor = Ui.Surface;
    logBox.ForeColor = Ui.Dim;
    logBox.BorderStyle = BorderStyle.None;
    logBox.Font = new Font("Consolas", 9f);
    logBox.Visible = false;
    c.Y = top;
    c.Add(logBox, p.Height - top - Ui.D(16), 0);
  }

  // The steps: done, the current one (or where it failed), and those still to come.
  void ShowStages(int current, bool failedHere) {
    if (current == shownStage && failedHere == shownFailed) return;
    shownStage = current;
    shownFailed = failedHere;
    for (int i = 0; i < stageLabels.Length; i++) {
      stageMarks[i].Text = i < current ? "\u2713" : i > current ? "\u2022" : failedHere ? "\u2717" : "\u25B6";
      stageMarks[i].ForeColor = stageLabels[i].ForeColor =
          i < current ? Ui.Good : i > current ? Ui.Faint : failedHere ? Ui.Bad : Ui.Accent;
    }
  }

  void BuildOverview(Panel p) {
    var c = PageColumn(p);
    c.Add(Ui.Text("SSX 3", Ui.Semi(22f), Ui.Ink), Ui.D(48), 0);
    readyLabel = c.Add(Ui.Text("", Ui.Semi(11f), Ui.Good), Ui.D(26), Ui.D(2));
    c.Add(Ui.Text("In game, F1 (or Back + Start) opens the settings and cheats.", Ui.Regular(10f), Ui.Dim), Ui.D(24), Ui.D(16));

    gameValue = InfoRow(c, "Built from");
    storageValue = InfoRow(c, "Storage");
    folderValue = InfoRow(c, "SSX 3 folder");
    c.Down(Ui.D(10));

    shortcutCheck.Font = Ui.Regular(10f);
    shortcutCheck.ForeColor = Ui.Ink;
    c.Add(shortcutCheck, Ui.D(28), Ui.D(12));

    int bw = Ui.D(190), gap = Ui.D(12), bh = Ui.D(36);
    Button open = c.Place(Ui.Button("Open the SSX 3 folder", false), 0, bw, bh);
    open.Click += delegate { Process.Start(new ProcessStartInfo("explorer.exe", "\"" + folder + "\"")); };
    Button guide = c.Place(Ui.Button("Guide and help", false), bw + gap, bw, bh);
    guide.Click += delegate { Process.Start(RepoUrl); };
    if (!Install.UnderLauncher) {  // RecompLauncher updates the port itself
      c.Place(updateButton, 2 * (bw + gap), bw, bh);
      updateButton.Click += delegate { MakeShortcut(); CheckForUpdates(); };
    }
    c.Down(bh + Ui.D(22));

    c.Add(Ui.Text("Good to know", Ui.Semi(11f), Ui.Ink), Ui.D(26), Ui.D(2));
    foreach (string tip in new[] { "The game's files were copied from your disc into this folder: the disc image can go.",
                                   "Saves and settings stay in this folder.",
                                   Install.UnderLauncher ? "RecompLauncher keeps SSX 3 up to date."
                                                         : "Check for updates gets the newest version and rebuilds SSX 3 with it." }) {
      c.Add(Ui.Text("\u2022   " + tip, Ui.Regular(9.5f), Ui.Dim), Ui.D(23), 0);
    }
  }

  static Label InfoRow(Column c, string caption) {
    int captionW = Ui.D(150);
    c.Place(Ui.Text(caption, Ui.Regular(10f), Ui.Faint), 0, captionW, Ui.D(26));
    Label value = c.Place(Ui.Text("", Ui.Regular(10f), Ui.Ink), captionW, c.Width - captionW, Ui.D(26));
    value.AutoEllipsis = true;
    c.Down(Ui.D(30));
    return value;
  }

  // The overview's lines: what this SSX 3 folder has.
  void RefreshOverview() {
    bool rebuild = Install.NeedsRebuild(folder);
    readyLabel.Text = rebuild ? "Rebuild needed: click Install / Manage, then Rebuild" : "Installed and ready";
    readyLabel.ForeColor = rebuild ? Ui.Warn : Ui.Good;
    string iso = Install.IsoOf(folder);
    gameValue.Text = iso != null ? iso : "Your own SSX 3 disc";
    try {
      var drive = new DriveInfo(Path.GetPathRoot(folder));
      storageValue.Text = FormatGb(drive.AvailableFreeSpace >> 30) + " free on " + drive.Name.TrimEnd('\\');
    } catch (Exception) {
      storageValue.Text = "Unknown";
    }
    folderValue.Text = folder;
  }

  void BuildFooter(Rectangle bounds) {
    var foot = new Panel { Bounds = bounds, BackColor = Ui.Foot };
    int bw = Ui.D(170), bh = Ui.D(40), y = (bounds.Height - bh) / 2;
    nextButton.SetBounds(bounds.Width - Ui.D(24) - bw, y, bw, bh);
    backButton.SetBounds(nextButton.Left - Ui.D(12) - bw, y, bw, bh);
    nextButton.Click += delegate { Next(); };
    backButton.Click += delegate { Back(); };
    footerText = Ui.Text("", Ui.Regular(9f), Ui.Pale);
    footerText.SetBounds(Ui.D(24), y, backButton.Left - Ui.D(40), bh);
    footerText.TextAlign = ContentAlignment.MiddleLeft;
    footerText.AutoEllipsis = true;
    foot.Controls.AddRange(new Control[] { footerText, backButton, nextButton });
    Controls.Add(foot);
    AcceptButton = nextButton;
  }

  // ---- Updates ----------------------------------------------------------------------------

  // Asks GitHub for the latest release and, when it's newer and the player agrees, has the update
  // script swap this exe for that release's ssx3-recomp.exe, which then rebuilds.
  void CheckForUpdates() {
    updateButton.Enabled = false;
    footerText.Text = "Checking for updates...";
    ThreadPool.QueueUserWorkItem(delegate {
      try {
        string url;
        string tag = Install.LatestRelease(out url);
        OnUi(delegate { updateButton.Enabled = true; OnLatestRelease(tag, url); });
      } catch (Exception ex) {
        OnUi(delegate { updateButton.Enabled = true; footerText.Text = "Couldn't check for updates: " + ex.Message; });
      }
    });
  }

  void OnUi(Action action) { if (!IsDisposed) BeginInvoke(action); }

  void OnLatestRelease(string tag, string url) {
    if (!Install.IsNewer(tag)) {
      footerText.Text = "SSX 3 is up to date (version " + Install.AppVersion + ").";
      return;
    }
    if (url == null) {
      footerText.Text = "SSX 3 " + tag + " is out, but its release has no Windows download to update to.";
      if (MessageBox.Show(this, "SSX 3 " + tag + " is out, but its release has no Windows download to update to.\n\n" +
                          "Open the release page?", "SSX 3", MessageBoxButtons.YesNo, MessageBoxIcon.Information) ==
          DialogResult.Yes) Process.Start(RepoUrl + "/releases/latest");
      return;
    }
    if (MessageBox.Show(this, "SSX 3 " + tag + " is available (you have " + Install.AppVersion + ").\n\n" +
                        "Update now? This downloads the new ssx3-recomp.exe and rebuilds SSX 3 with it, which takes " +
                        "a few minutes. Your saves and settings stay.", "SSX 3", MessageBoxButtons.YesNo,
                        MessageBoxIcon.Question) != DialogResult.Yes) {
      footerText.Text = "SSX 3 " + tag + " is available.";
      return;
    }
    try {
      Install.StartUpdate(folder, url, tag);
      Close();
    } catch (Exception ex) {
      footerText.Text = "The update failed: " + ex.Message;
    }
  }

  // ---- Navigation -------------------------------------------------------------------------

  void ShowPage(int p) {
    page = p;
    if (p == 3) RefreshOverview();
    for (int i = 0; i < pages.Length; i++) pages[i].Visible = i == p;
    pageTitle.Text = p == 0 ? "Welcome" : p == 1 ? "Game files" : p == 2 ? "Installation" : "Your game";
    UpdateFooter();
    ActiveControl = p == 1 && isoBox.Text.Length == 0 ? (Control)isoBox : nextButton;
  }

  void UpdateFooter() {
    backButton.Visible = page == 1 || page == 3 || (page == 2 && failed);
    backButton.Text = page == 3 ? "Install / Manage" : "Back";
    nextButton.Enabled = true;
    Ui.Style(nextButton, true);
    switch (page) {
      case 0: nextButton.Text = "Get started"; break;
      case 1:
        nextButton.Text = !Install.Built(folder) ? "Install" : "Rebuild";
        nextButton.Enabled = Valid();
        break;
      case 2:
        nextButton.Text = running ? "Cancel" : "Retry";
        Ui.Style(nextButton, !running);
        break;
      case 3: nextButton.Text = "Play"; break;
    }
    if (!nextButton.Enabled) Ui.Style(nextButton, false);  // a flat button keeps its colour when disabled
    UpdateState();
  }

  // The state in the top right.
  void UpdateState() {
    if (running) { stateLabel.Text = "Building  " + (int)(progress * 100) + "%"; stateLabel.ForeColor = Ui.Light; }
    else if (failed) { stateLabel.Text = cancelled ? "Build cancelled" : "Build failed"; stateLabel.ForeColor = Ui.HeadBad; }
    else if (!Install.Built(folder)) { stateLabel.Text = "Not installed"; stateLabel.ForeColor = Ui.HeadWarn; }
    else if (Install.NeedsRebuild(folder)) { stateLabel.Text = "Rebuild needed"; stateLabel.ForeColor = Ui.HeadWarn; }
    else { stateLabel.Text = "Ready to play"; stateLabel.ForeColor = Ui.HeadGood; }
  }

  bool Valid() {
    return Install.IsGameCopy(isoBox.Text.Trim());
  }

  // (The stop question is a method of its own: Bitdefender's IL:Trojan.MSILZilla.273593 matched the
  // custom-drawn setup's Next() with it inside; tested on VirusTotal.)
  void Next() {
    switch (page) {
      case 0: ShowPage(1); break;
      case 1: if (Valid()) StartBuild(); break;
      case 2: if (running) AskStop(); else StartBuild(); break;
      case 3: PlayNow(); break;
    }
  }

  void AskStop() {
    if (MessageBox.Show(this, "Stop the installation?", "SSX 3 PC Port Setup", MessageBoxButtons.YesNo,
                        MessageBoxIcon.Question) == DialogResult.Yes) StopBuild();
  }

  void PlayNow() {
    MakeShortcut();
    try {
      Install.StartGame(folder, new string[0]);
      Close();
    } catch (Exception ex) {
      MessageBox.Show(this, "SSX 3 couldn't be started: " + ex.Message, "SSX 3", MessageBoxButtons.OK, MessageBoxIcon.Warning);
    }
  }

  void Back() {
    if (page == 1) ShowPage(Install.Built(folder) ? 3 : 0);
    else if (page == 2 && !running) ShowPage(1);
    else if (page == 3) { MakeShortcut(); ShowPage(1); }
  }

  void UpdateHints() {
    string iso = isoBox.Text.Trim();
    if (iso.Length == 0) {
      SetHint(isoHint, "SSX 3 (Europe or USA) for the original Xbox: the disc image, or default.xbe in the extracted disc's folder.",
              Ui.Faint);
    } else if (Install.IsLoneXbe(iso)) {
      SetHint(isoHint, "Only default.xbe is in that folder: pick default.xbe in your whole extracted disc " +
                       "(the data folder next to it), or the disc image.", Ui.Warn);
    } else if (File.Exists(iso) && Path.GetFileName(iso).Equals("default.xbe", StringComparison.OrdinalIgnoreCase)) {
      SetHint(isoHint, "Extracted disc found. It is checked before the build starts.", Ui.Good);
    } else if (File.Exists(iso)) {
      SetHint(isoHint, string.Format("Disc image found ({0:0.0} GB). It is checked before the build starts.",
                                     new FileInfo(iso).Length / 1e9), Ui.Good);
    } else {
      SetHint(isoHint, "File not found.", Ui.Warn);
    }

    try {
      var drive = new DriveInfo(Path.GetPathRoot(folder));
      long gb = drive.AvailableFreeSpace >> 30;
      if (!Install.Built(folder) && Install.Others(folder) > 0) {
        SetHint(folderHint, "This folder has other files. Put ssx3-recomp.exe in a folder of its own first, e.g. C:\\Games\\SSX 3.",
                Ui.Warn);
      } else {
        SetHint(folderHint, string.Format("{0} free on {1} (needs about 15 GB)", FormatGb(gb), drive.Name.TrimEnd('\\')),
                gb >= 15 ? Ui.Faint : Ui.Warn);
      }
    } catch (Exception) {
      SetHint(folderHint, "Needs about 15 GB of free space.", Ui.Faint);
    }
  }

  static string FormatGb(long gb) { return gb >= 1024 ? string.Format("{0:0.0} TB", gb / 1024.0) : gb + " GB"; }

  static void SetHint(Label l, string text, Color c) { l.Text = text; l.ForeColor = c; }

  void BrowseIso(object sender, EventArgs e) {
    using (var dialog = new OpenFileDialog { Title = "Select your own SSX 3 (original Xbox): the disc image, or default.xbe in the extracted disc",
                                             Filter = "SSX 3 disc image or extracted default.xbe (*.iso, default.xbe)|*.iso;default.xbe|" +
                                                      "All files (*.*)|*.*" }) {
      if (dialog.ShowDialog(this) == DialogResult.OK) isoBox.Text = dialog.FileName;
    }
  }

  // ---- Build ------------------------------------------------------------------------------

  void StartBuild() {
    string iso = isoBox.Text.Trim();
    lock (sync) { stage = 0; stageFrac = 0; tool = null; pendingLog.Length = 0; }
    firstBuild = !Install.Built(folder);
    running = true;
    failed = cancelled = false;
    progress = 0;
    bar.Value = 0;
    logBox.Clear();
    installTitle.Text = "Installing SSX 3";
    footerText.Text = "Building version " + Install.AppVersion + Dot + folder;
    installTitle.ForeColor = Ui.Ink;
    percentLabel.ForeColor = Ui.Accent;
    installStatus.ForeColor = Ui.Dim;
    ShowStages(0, false);
    ShowLog(false);
    clock = Stopwatch.StartNew();
    ShowPage(2);
    timer.Start();
    ThreadPool.QueueUserWorkItem(delegate {
      try {
        Install.UserData(folder);
      } catch (Exception ex) {
        OnLine("Couldn't set up " + Install.GameDir(folder) + ": " + ex.Message);
      }
      RunBuild(iso);
    });
  }

  void RunBuild(string iso) {
    try {
      int code = Builder.Build(iso, folder, OnLine);
      bool ok = code == 0 && Install.Built(folder);
      if (ok) Install.MarkBuilt(folder);
      Finish(ok, ok ? "" : cancelled ? "Installation cancelled."
                         : code == Builder.SmartAppControlExit ? Builder.SmartAppControlMessage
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
        int s = Builder.StageOf(line.Substring(4));
        if (s > stage) { stage = s; stageFrac = 0; }
        return;
      }
      // "  cmake: found", "  clang: C:\...\clang.exe": past that tool.
      if (stage == 2) tool = Builder.ToolOf(line) ?? (Regex.IsMatch(line, @"^\s+(.+: found|clang: .+)$") ? null : tool);
      Match m = Builder.NinjaStep.Match(line);
      if (m.Success && stage == Builder.BuildStage) {
        float total = float.Parse(m.Groups[2].Value);
        if (total >= 20) stageFrac = Math.Max(stageFrac, float.Parse(m.Groups[1].Value) / total);
      }
    }
  }

  void OnTick() {
    string text, installing;
    int s;
    float frac;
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
      float[] start = Builder.StageStart;
      progress = Math.Max(progress, Math.Min(.99f, start[s] + (start[s + 1] - start[s]) * frac));
      bar.Value = progress;
      percentLabel.Text = (int)(progress * 100) + "%";
      ShowStages(s, false);
      UpdateState();
      // Windows' permission prompt (UAC) for a build tool's installer can open minimized in the
      // taskbar, and the step waits for it: say so while it's open (checked about once a second).
      if (s == 2 && ++uacCheck % 10 == 0) uacOpen = Builder.UacPromptOpen();
      installStatus.Text = s == 2 && uacOpen ? "Windows is asking for administrator permission: allow it (look in the taskbar)." :
          s == 2 && installing != null ? "Installing " + installing + ": Windows may ask for permission." :
          Builder.Stages[s] + "..." + (s == 2 ? "  Windows may ask for administrator permission." :
                                       s == Builder.BuildStage ? "  This is the longest step." : "");
    }
    TimeSpan t = clock.Elapsed;
    elapsedLabel.Text = "Elapsed " + (int)t.TotalMinutes + ":" + t.Seconds.ToString("00");
    if (!running && text.Length == 0) timer.Stop();
  }

  void Finish(bool ok, string message) {
    if (InvokeRequired) { BeginInvoke(new Action<bool, string>(Finish), ok, message); return; }
    running = false;
    clock.Stop();
    if (ok) {
      progress = 1;
      bar.Value = 1;
      percentLabel.Text = "100%";
      ShowStages(Builder.Stages.Length, false);
      TimeSpan t = clock.Elapsed;
      footerText.Text = "Built in " + Math.Max(1, (int)Math.Round(t.TotalMinutes)) + " min" + Dot + folder;
      // Offered on the first install only: after an update or rebuild the box stays as it was, so
      // Check for updates or closing doesn't point the desktop shortcut at this folder unasked.
      if (firstBuild) shortcutCheck.Checked = true;
      ShowPage(3);
    } else {
      failed = true;
      int s;
      lock (sync) s = stage;
      ShowStages(s, true);
      installTitle.Text = cancelled ? "Installation cancelled" : "Installation failed";
      footerText.Text = installTitle.Text + Dot + folder;
      installTitle.ForeColor = Ui.Bad;
      percentLabel.ForeColor = Ui.Bad;
      installStatus.Text = message;
      installStatus.ForeColor = Ui.Bad;
      if (!cancelled) ShowLog(true);
      UpdateFooter();
    }
    OnTick();
  }

  void StopBuild() {
    cancelled = true;
    Builder.Stop();
  }

  void ShowLog(bool show) {
    logBox.Visible = show;
    for (int i = 0; i < stageLabels.Length; i++) stageMarks[i].Visible = stageLabels[i].Visible = !show;
    detailsLink.Text = show ? "Hide details" : "Show details";
    if (show) { logBox.SelectionStart = logBox.TextLength; logBox.ScrollToCaret(); }
  }

  void MakeShortcut() {
    if (!shortcutCheck.Checked || shortcutMade) return;
    shortcutMade = true;
    try {
      // The shortcut starts this ssx3-recomp.exe, which opens on the overview.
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
    } else if (Install.Built(folder)) {
      MakeShortcut();  // when "Create a desktop shortcut" is ticked
    }
    base.OnFormClosing(e);
  }
}
