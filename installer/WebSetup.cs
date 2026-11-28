// A_or_B 在线安装器（web setup）
//
// 体积很小（几十 KB），不含程序本体。运行时：
//   1. 从 GitHub Release 下载 A_or_B-<版本>-win64.zip（失败自动换镜像）
//   2. 存到 %TEMP%
//   3. 解压到用户指定目录
//   4. 删除临时文件
//   5. 显示完成
//
// 编译：scripts\package.bat
// 依赖：.NET Framework 4.x（系统自带）

using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Windows.Forms;

static class WebSetup
{
    public const string AppName  = "A_or_B";
    public const string AppTitle = "A_or_B / 只有两个按钮";
    public const string ExeName  = "A_or_B.exe";
    public const string Repo     = "WZTwzt0430/A_or_B";

    // 版本号与发版时间由 generated/version.generated.cs 提供
    public static string Version { get { return AorbBuildVersion.AppVersion; } }

    static string BaseUrl
    {
        get
        {
            // 允许用环境变量覆盖下载地址（测试、或指定私有镜像）
            string env = Environment.GetEnvironmentVariable("AORB_SETUP_URL");
            if (!string.IsNullOrEmpty(env)) return env;

            return "https://github.com/" + Repo + "/releases/download/v" + Version +
                   "/A_or_B-" + Version + "-win64.zip";
        }
    }

    // 依次尝试：直连 GitHub -> 国内加速镜像
    static readonly string[] Mirrors =
    {
        "",
        "https://ghfast.top/",
        "https://ghproxy.net/",
        "https://github.moeyy.xyz/"
    };

    public static string[] Urls
    {
        get
        {
            var list = new string[Mirrors.Length];
            for (int i = 0; i < Mirrors.Length; i++) list[i] = Mirrors[i] + BaseUrl;
            return list;
        }
    }

    public static string DefaultDir
    {
        get
        {
            string pf = Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles);
            return Path.Combine(pf, AppName);
        }
    }


    [STAThread]
    static int Main(string[] args)
    {
        // 无人值守：/silent <目录> —— 直接下载解压，用退出码表示结果
        if (args.Length >= 2 && string.Equals(args[0], "/silent", StringComparison.OrdinalIgnoreCase))
            return SilentInstall(args[1]);

        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        Application.Run(new WebSetupForm());
        return 0;
    }

    static int SilentInstall(string dir)
    {
        string temp = Path.Combine(Path.GetTempPath(),
                                   AppName + "-" + Guid.NewGuid().ToString("N") + ".zip");
        try
        {
            string error;
            if (!Download(Urls, temp, null, out error))
            {
                // 无人值守时没有界面，把原因写下来便于排查
                try
                {
                    File.WriteAllText(
                        Path.Combine(Path.GetTempPath(), "A_or_B-setup-error.txt"),
                        (error ?? "unknown") + "\r\nurl=" + Urls[0]);
                }
                catch { }
                return 2;
            }

            Directory.CreateDirectory(dir);
            Extract(temp, dir, null);

            try { if (File.Exists(temp)) File.Delete(temp); } catch { }

            return File.Exists(Path.Combine(dir, ExeName)) ? 0 : 3;
        }
        catch
        {
            try { if (File.Exists(temp)) File.Delete(temp); } catch { }
            return 4;
        }
    }

    // 下载到本地；onProgress(已下载, 总长度)。任何镜像成功即返回 true。
    public static bool Download(string[] urls, string dest, Action<long, long> onProgress, out string error)
    {
        error = null;

        foreach (string url in urls)
        {
            try
            {
                var req = (HttpWebRequest)WebRequest.Create(url);
                req.UserAgent      = "A_or_B-Setup";
                req.Timeout        = 30000;
                req.ReadWriteTimeout = 30000;
                req.AllowAutoRedirect = true;
                req.Proxy = null;   // 直连，不走系统代理（代理配置错误会导致超时）

                using (WebResponse resp = req.GetResponse())
                using (Stream input = resp.GetResponseStream())
                using (var fs = new FileStream(dest, FileMode.Create, FileAccess.Write))
                {
                    long total = resp.ContentLength;
                    long got   = 0;
                    var buf    = new byte[81920];
                    int n;

                    while ((n = input.Read(buf, 0, buf.Length)) > 0)
                    {
                        fs.Write(buf, 0, n);
                        got += n;
                        if (onProgress != null) onProgress(got, total);
                        Application.DoEvents();
                    }
                }

                if (File.Exists(dest) && new FileInfo(dest).Length > 0) return true;
                error = "下载结果为空";
            }
            catch (Exception ex)
            {
                error = ex.Message;
            }
        }
        return false;
    }

    // 解压到目标目录；onFile(当前序号, 总数, 文件名)
    public static int Extract(string zipPath, string destDir, Action<int, int, string> onFile)
    {
        int written = 0;

        using (var zip = ZipFile.OpenRead(zipPath))
        {
            int total = 0;
            foreach (var e in zip.Entries)
                if (!string.IsNullOrEmpty(e.Name)) total++;

            int index = 0;
            foreach (var entry in zip.Entries)
            {
                if (string.IsNullOrEmpty(entry.Name)) continue;
                index++;

                string full = Path.GetFullPath(Path.Combine(destDir, entry.FullName));
                if (!full.StartsWith(Path.GetFullPath(destDir), StringComparison.OrdinalIgnoreCase))
                    throw new InvalidOperationException("压缩包内容非法：" + entry.FullName);

                string parent = Path.GetDirectoryName(full);
                if (!string.IsNullOrEmpty(parent)) Directory.CreateDirectory(parent);

                entry.ExtractToFile(full, true);
                written++;

                if (onFile != null) onFile(index, total, entry.Name);
                Application.DoEvents();
            }
        }
        return written;
    }
}

class WebSetupForm : Form
{
    readonly Panel    pageIntro = new Panel();
    readonly Panel    pageDir   = new Panel();
    readonly Panel    pageWork  = new Panel();
    readonly Panel    pageDone  = new Panel();

    readonly TextBox  dirBox    = new TextBox();
    readonly ProgressBar bar    = new ProgressBar();
    readonly Label    status    = new Label();
    readonly Label    detail    = new Label();
    readonly CheckBox runNow    = new CheckBox();

    string installDir = "";

    public WebSetupForm()
    {
        Text            = WebSetup.AppName + " 在线安装器";
        ClientSize      = new Size(520, 380);
        FormBorderStyle = FormBorderStyle.FixedDialog;
        MaximizeBox     = false;
        MinimizeBox     = false;
        StartPosition   = FormStartPosition.CenterScreen;
        Font            = new Font("微软雅黑", 9f);

        BuildIntro();
        BuildDir();
        BuildWork();
        BuildDone();

        Controls.Add(pageIntro);
        Controls.Add(pageDir);
        Controls.Add(pageWork);
        Controls.Add(pageDone);
        ShowPage(pageIntro);
    }

    void BuildIntro()
    {
        pageIntro.Dock = DockStyle.Fill;

        pageIntro.Controls.Add(new Label
        {
            Text     = WebSetup.AppTitle,
            Font     = new Font("微软雅黑", 15f, FontStyle.Bold),
            AutoSize = true,
            Location = new Point(22, 20)
        });

        pageIntro.Controls.Add(new Label
        {
            Text =
                "版本 v" + WebSetup.Version + "\r\n\r\n" +
                "你在电梯里醒来，面板上只有 A 和 B 两个按钮。\r\n" +
                "12 个可玩关卡、6 个结局，按 A/B/C 选择，ESC 打开退出菜单。\r\n\r\n" +
                "本安装器体积很小，会在下一步自动下载程序本体\r\n" +
                "（约 1 MB），解压到所选目录后清除临时文件。",
            AutoSize = false,
            Size     = new Size(470, 180),
            Location = new Point(24, 60)
        });

        var next = new Button
        {
            Text     = "下一步 >",
            Location = new Point(316, 310),
            Width    = 88
        };
        next.Click += (s, e) => ShowPage(pageDir);
        pageIntro.Controls.Add(next);

        var cancel = new Button
        {
            Text         = "取消",
            Location     = new Point(412, 310),
            Width        = 78,
            DialogResult = DialogResult.Cancel
        };
        cancel.Click += (s, e) => Close();
        pageIntro.Controls.Add(cancel);
    }

    void BuildDir()
    {
        pageDir.Dock = DockStyle.Fill;

        pageDir.Controls.Add(new Label
        {
            Text     = "选择安装位置",
            Font     = new Font("微软雅黑", 14f, FontStyle.Bold),
            AutoSize = true,
            Location = new Point(24, 24)
        });

        pageDir.Controls.Add(new Label
        {
            Text     = "程序文件会解压到这个目录。",
            AutoSize = true,
            ForeColor = Color.Gray,
            Location = new Point(24, 62)
        });

        pageDir.Controls.Add(new Label
        {
            Text     = "安装目录：",
            AutoSize = true,
            Location = new Point(24, 104)
        });

        dirBox.Location = new Point(24, 126);
        dirBox.Width    = 360;
        dirBox.Text     = WebSetup.DefaultDir;
        pageDir.Controls.Add(dirBox);

        var browse = new Button
        {
            Text     = "浏览...",
            Location = new Point(392, 124),
            Width    = 100
        };
        browse.Click += (s, e) =>
        {
            using (var d = new FolderBrowserDialog())
            {
                d.Description  = "选择安装位置";
                d.SelectedPath = dirBox.Text;
                if (d.ShowDialog() != DialogResult.OK) return;

                // 选了父目录就自动补一层程序文件夹
                string p = d.SelectedPath.TrimEnd('\\');
                string leaf = p.Length == 2 && p[1] == ':' ? "" : Path.GetFileName(p);
                dirBox.Text = leaf.Length > 0 &&
                              string.Equals(leaf, WebSetup.AppName, StringComparison.OrdinalIgnoreCase)
                    ? p
                    : Path.Combine(d.SelectedPath, WebSetup.AppName);
            }
        };
        pageDir.Controls.Add(browse);

        var back = new Button
        {
            Text     = "< 上一步",
            Location = new Point(212, 310),
            Width    = 88
        };
        back.Click += (s, e) => ShowPage(pageIntro);
        pageDir.Controls.Add(back);

        var install = new Button
        {
            Text     = "安装",
            Location = new Point(308, 310),
            Width    = 92
        };
        install.Click += (s, e) => StartInstall();
        pageDir.Controls.Add(install);

        var cancel = new Button
        {
            Text     = "取消",
            Location = new Point(408, 310),
            Width    = 82
        };
        cancel.Click += (s, e) => Close();
        pageDir.Controls.Add(cancel);
    }

    void BuildWork()
    {
        pageWork.Dock = DockStyle.Fill;

        pageWork.Controls.Add(new Label
        {
            Text     = "正在安装",
            Font     = new Font("微软雅黑", 14f, FontStyle.Bold),
            AutoSize = true,
            Location = new Point(24, 24)
        });

        bar.Location = new Point(24, 76);
        bar.Width    = 470;
        bar.Height   = 20;
        pageWork.Controls.Add(bar);

        status.Text     = "准备中...";
        status.AutoSize = true;
        status.Location = new Point(24, 106);
        pageWork.Controls.Add(status);

        detail.Text      = "";
        detail.AutoSize  = false;
        detail.Size      = new Size(470, 60);
        detail.Location  = new Point(24, 132);
        detail.ForeColor = Color.Gray;
        pageWork.Controls.Add(detail);
    }

    void BuildDone()
    {
        pageDone.Dock = DockStyle.Fill;

        pageDone.Controls.Add(new Label
        {
            Text     = "安装完成",
            Font     = new Font("微软雅黑", 16f, FontStyle.Bold),
            AutoSize = true,
            Location = new Point(24, 40)
        });

        pageDone.Controls.Add(new Label
        {
            Text     = WebSetup.AppName + " 已安装到：\r\n" + "{DIR}",
            AutoSize = true,
            Location = new Point(24, 92)
        });

        runNow.Text     = "立即启动 " + WebSetup.AppName;
        runNow.AutoSize = true;
        runNow.Checked  = true;
        runNow.Location = new Point(24, 160);
        pageDone.Controls.Add(runNow);

        var finish = new Button
        {
            Text     = "完成",
            Location = new Point(412, 310),
            Width    = 82
        };
        finish.Click += (s, e) =>
        {
            if (runNow.Checked) StartApp();
            Close();
        };
        pageDone.Controls.Add(finish);
    }

    void ShowPage(Panel page)
    {
        pageIntro.Visible = (page == pageIntro);
        pageDir.Visible   = (page == pageDir);
        pageWork.Visible  = (page == pageWork);
        pageDone.Visible  = (page == pageDone);
    }

    void StartInstall()
    {
        string dir = dirBox.Text.Trim();
        if (dir.Length == 0)
        {
            MessageBox.Show("请先选择安装目录。", Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }

        installDir = dir;
        ShowPage(pageWork);
        bar.Value = 0;
        status.Text = "连接下载服务器...";
        detail.Text = "";
        Application.DoEvents();

        string temp = Path.Combine(Path.GetTempPath(),
                                   WebSetup.AppName + "-" + Guid.NewGuid().ToString("N") + ".zip");

        try
        {
            // ---- 1. 下载 ----
            long lastShown = 0;
            string error;   // C# 5 语法：out 变量需先声明
            bool ok = WebSetup.Download(WebSetup.Urls, temp,
                delegate(long got, long total)
                {
                    if (total > 0)
                    {
                        bar.Value = (int)(got * 60 / total);
                        status.Text = string.Format("正在下载... {0:0.0} MB / {1:0.0} MB",
                            got / 1048576.0, total / 1048576.0);
                    }
                    else
                    {
                        if (got - lastShown > 1048576)
                        {
                            lastShown = got;
                            status.Text = string.Format("正在下载... {0:0.0} MB", got / 1048576.0);
                        }
                    }
                },
                out error);

            if (!ok)
                throw new Exception("下载失败：" + error + "\r\n\r\n可以手动从 Release 页面下载安装包。");

            status.Text = "下载完成，正在解压...";
            bar.Value = 60;
            Application.DoEvents();

            // ---- 2. 解压 ----
            Directory.CreateDirectory(dir);
            int files = WebSetup.Extract(temp, dir,
                delegate(int i, int n, string name)
                {
                    bar.Value = 60 + (int)(i * 35.0 / n);
                    detail.Text = string.Format("({0}/{1}) {2}", i, n, name);
                });

            bar.Value = 95;
            detail.Text = "";
            status.Text = "解压完成，正在清理临时文件...";
            Application.DoEvents();

            // ---- 3. 清理 ----
            try { if (File.Exists(temp)) File.Delete(temp); } catch { }

            if (!File.Exists(Path.Combine(dir, WebSetup.ExeName)))
                throw new Exception("安装包内容不完整，未找到 " + WebSetup.ExeName);

            bar.Value = 100;
            status.Text = "完成。";
            Application.DoEvents();

            // 完成页显示真实目录
            foreach (Control c in pageDone.Controls)
            {
                Label l = c as Label;
                if (l != null && l.Text.StartsWith(WebSetup.AppName + " 已安装到"))
                    l.Text = WebSetup.AppName + " 已安装到：\r\n" + dir;
            }

            ShowPage(pageDone);
        }
        catch (Exception ex)
        {
            try { if (File.Exists(temp)) File.Delete(temp); } catch { }

            status.Text = "安装失败。";
            MessageBox.Show("安装失败：\n" + ex.Message, Text,
                            MessageBoxButtons.OK, MessageBoxIcon.Error);
            ShowPage(pageDir);
        }
    }

    void StartApp()
    {
        string p = Path.Combine(installDir, WebSetup.ExeName);
        try
        {
            if (File.Exists(p))
                Process.Start(new ProcessStartInfo(p) { WorkingDirectory = installDir });
        }
        catch { }
    }
}
