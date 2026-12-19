using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Text;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;

namespace Voyage.Launcher
{
	// 배포 기준 파일의 상태와, 이미 실행 중인 서버의 프로토콜은 독립적으로 검사한다.
	internal static class Install
	{
		public sealed class Entry
		{
			public string path { get; set; }
			public string sha256 { get; set; }
		}

		public sealed class Manifest
		{
			public Entry[] files { get; set; }
		}

		internal static string Check()
		{
			var json = new JavaScriptSerializer { MaxJsonLength = 16 * 1024 * 1024 };
			var data = json.Deserialize<Manifest>(File.ReadAllText(Path.Combine(Root, "Manifest.json"), Encoding.UTF8));
			if (data == null || data.files == null || data.files.Length == 0)
				throw new InvalidDataException("Manifest.json에 검사할 항목이 없습니다.");

			var paths = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
			int failures = 0;
			string first = "";
			using (var hash = SHA256.Create())
			{
				foreach (var entry in data.files)
				{
					if (entry == null || string.IsNullOrWhiteSpace(entry.path) || entry.path.IndexOf(':') >= 0 ||
						Path.IsPathRooted(entry.path))
						throw new InvalidDataException("잘못된 파일 경로입니다.");
					string full = Path.GetFullPath(Path.Combine(Root, entry.path));
					if (!full.StartsWith(Root + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase) ||
						!paths.Add(full))
						throw new InvalidDataException("범위 밖이거나 중복된 경로  " + entry.path);

					bool good = false;
					try
					{
						using (var input = File.OpenRead(full))
						{
							string actual = BitConverter.ToString(hash.ComputeHash(input)).Replace("-", "");
							good = string.Equals(actual, entry.sha256, StringComparison.OrdinalIgnoreCase);
						}
					}
					catch (IOException) { }
					catch (UnauthorizedAccessException) { }
					if (!good && ++failures == 1)
						first = entry.path;
				}
			}
			if (failures > 0)
				throw new InvalidDataException("변경 또는 누락 " + failures + "개  ·  " + first);
			return "SHA-256 일치  ·  " + paths.Count + "개 파일";
		}

		// 버전 협상의 응답 헤더와 본문을 확인한다. TCP는 한 메시지를 여러 번에 나눠 반환할 수 있다.
		internal static bool Ping()
		{
			try
			{
				using (var socket = new TcpClient(AddressFamily.InterNetwork))
				{
					var result = socket.BeginConnect(IPAddress.Loopback, 17840, null, null);
					using (var wait = result.AsyncWaitHandle)
					{
						if (!wait.WaitOne(400)) return false;
						socket.EndConnect(result);
					}
					socket.ReceiveTimeout = socket.SendTimeout = 500;
					using (var stream = socket.GetStream())
					{
						using (var writer = new BinaryWriter(stream, Encoding.UTF8, true))
						using (var reader = new BinaryReader(stream, Encoding.UTF8, true))
						{
							writer.Write(10u);
							writer.Write((ushort)1);
							writer.Write((ushort)Protocol);
							writer.Write((ushort)Protocol);
							writer.Flush();
							return reader.ReadUInt32() == 10 && reader.ReadUInt16() == 2
								&& reader.ReadUInt16() == Protocol && reader.ReadUInt16() == Protocol;
						}
					}
				}
			}
			catch (SocketException) { }
			catch (IOException) { }
			catch (ArgumentException) { }
			catch (InvalidOperationException) { }
			return false;
		}
		// 실행 파일 기준의 설치 경로와 통신 버전은 프로세스 시작부터 종료까지 고정한다.
		internal static readonly string Root = Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, ".."));
		internal const int Protocol = 6;
	}

	internal sealed class LocalServer
	{
		internal bool Owned { get { return child != null && !child.HasExited; } }

		// 외부 프로세스는 PID나 이름으로 검색하지 않는다. 직접 생성한 자식의 표준 입력만 사용한다.
		internal void Stop()
		{
			if (child == null) return;
			if (Owned)
			{
				try
				{
					child.StandardInput.WriteLine("stop");
					child.StandardInput.Flush();
				}
				catch (IOException) { }
				if (!child.WaitForExit(4000))
					throw new TimeoutException("저장소를 닫는 중입니다. 잠시 후 다시 확인하세요.");
			}
			child.Dispose();
			child = null;
		}

		// 이 런처가 시작한 서버만 보관한다. 오류 이벤트는 다른 스레드에서도 도착한다.
		private Process child;
		private volatile string lastError = "";

		internal void Start()
		{
			if (Install.Ping()) return;
			if (!Owned)
			{
				if (child != null) child.Dispose();
				lastError = "";
				var start = new ProcessStartInfo(Path.Combine(Install.Root, "Bin", "Server.exe")) {
					WorkingDirectory = Install.Root, UseShellExecute = false, CreateNoWindow = true,
					RedirectStandardInput = true, RedirectStandardError = true, StandardErrorEncoding = Encoding.UTF8
				};
				start.EnvironmentVariables["VOYAGE_LAUNCHER"] = "1";
				child = Process.Start(start);
				child.ErrorDataReceived += delegate(object sender, DataReceivedEventArgs e)
				{
					if (e.Data != null && e.Data.Trim().Length > 0) lastError = e.Data;
				};
				child.BeginErrorReadLine();
			}
			for (int i = 0; i < 20; ++i)
			{
				if (!Owned) break;
				if (Install.Ping()) return;
				Thread.Sleep(120);
			}
			throw new InvalidOperationException("서버 시작을 확인하지 못했습니다. " + lastError);
		}
	}

	// TTC의 열거 순서는 Windows 언어에 따라 달라질 수 있어 제목과 본문 모두 바탕체를 이름으로 찾는다.
	internal sealed class LauncherFonts : IDisposable
	{
		private readonly PrivateFontCollection collection = new PrivateFontCollection();
		private readonly FontFamily batangChe;
		private readonly List<Font> fonts = new List<Font>();

		internal LauncherFonts()
		{
			batangChe = Load();
		}

		private FontFamily Load()
		{
			string path = Path.Combine(Install.Root, "Resource", "Font", "batang.ttc");
			if (!File.Exists(path)) return null;
			try
			{
				collection.AddFontFile(path);
				var family = new FontFamily("BatangChe", collection);
				if (family.IsStyleAvailable(FontStyle.Regular)) return family;
				family.Dispose();
			}
			catch (IOException) { }
			catch (UnauthorizedAccessException) { }
			catch (ArgumentException) { }
			catch (System.Runtime.InteropServices.ExternalException) { }
			// 처음 설치하거나 리소스 복사 중이어도 런처의 파일 검사와 실행 버튼은 사용할 수 있다.
			return null;
		}

		internal bool HasPrivate { get { return batangChe != null; } }

		internal Font Create(float size)
		{
			Font font = batangChe == null ? new Font("맑은 고딕", size) : new Font(batangChe, size, FontStyle.Regular);
			fonts.Add(font);
			return font;
		}

		public void Dispose()
		{
			foreach (Font font in fonts) font.Dispose();
			if (batangChe != null) batangChe.Dispose();
			collection.Dispose();
		}
	}

	internal sealed class Harbor : Form
	{
		internal Harbor(LauncherFonts fonts)
		{
			this.fonts = fonts;
			InitializeWindow();
		}

		// 버튼 명령 하나를 끝낼 때까지 중복 실행을 막고 결과를 상태 표시줄에 남긴다.
		private async void Run(string caption, Func<Task<string>> action)
		{
			if (busy || closing) return;
			busy = true;
			UseWaitCursor = true;
			message.ForeColor = mint;
			message.Text = caption;
			try { message.Text = await action(); }
			catch (Exception ex)
			{
				message.ForeColor = Color.FromArgb(255, 176, 131);
				message.Text = ex.Message;
			}
			finally { busy = false; UseWaitCursor = false; }
		}

		private async Task<string> Initial()
		{
			await RefreshServer();
			return await Verify();
		}

		private async Task<string> Verify()
		{
			try { files.Text = await Task.Run((Func<string>)Install.Check); }
			catch { files.Text = "검사 실패  ·  아래 내용을 확인하세요."; throw; }
			return "파일 검사가 끝났습니다. 프로필을 선택하세요.";
		}

		// 상태 확인과 직접 실행한 서버의 시작·종료를 한 묶음으로 처리한다.
		private async Task<string> RefreshServer()
		{
			bool online = await Task.Run((Func<bool>)Install.Ping);
			state.Text = online ? (server.Owned ? "연결됨   /   런처 서버" : "연결됨   /   외부 서버") : "서버 대기 중";
			return online ? "프로토콜 버전이 일치합니다." : "응답이 없습니다. 서버 시작 또는 프로필을 선택하세요.";
		}

		private async Task<string> StartServer()
		{
			await Task.Run((Action)server.Start);
			return await RefreshServer();
		}

		private async Task<string> StopServer()
		{
			if (!server.Owned) return "이 런처가 시작한 서버가 없습니다.";
			if (MessageBox.Show(this, "접속 중인 플레이가 중단됩니다. 이 런처의 서버를 종료할까요?", Text,
				MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return "서버를 계속 실행합니다.";
			await Task.Run((Action)server.Stop);
			await RefreshServer();
			return "로컬 서버를 종료했습니다.";
		}

		// 슬롯 번호로 실행 중인 프로세스를 조회해 같은 슬롯을 두 번 열지 않는다.
		private static Process StartClient(ClientBuild build, int slot)
		{
			string name = build == ClientBuild.ClientEditor ? "ClientEditor.exe" : "Client.exe";
			string args = "p" + (slot + 1);
			string path = Path.Combine(Install.Root, "Bin", name);
			if (!File.Exists(path)) throw new FileNotFoundException("빌드가 필요합니다.  " + name);
			return Process.Start(new ProcessStartInfo(path, args) { WorkingDirectory = Install.Root, UseShellExecute = false });
		}

		private async Task<string> Play(int slot, ClientBuild build)
		{
			if (slot < 0 && build != ClientBuild.Client)
			{
				throw new ArgumentOutOfRangeException("slot");
			}
			// 판단 1. 런처가 시작한 프로세스만 검사한다. 빌드 전환 때 작업 중인 창을 닫거나 두 번째 게임을 띄우지 않는다.
			foreach (Process client in clients)
			{
				if (client == null || client.HasExited)
				{
					continue;
				}
				if (runningBuild != build)
				{
					return runningBuild + " 종료 후 " + build + "를 실행하세요.";
				}
				if (build == ClientBuild.ClientEditor)
				{
					return "ClientEditor가 실행 중입니다. 게임에서 F1을 누르세요.";
				}
			}

			await Task.Run((Action)server.Start);
			await RefreshServer();
			int opened = 0;
			for (int i = 0; i < clients.Length; ++i)
			{
				// 판단 2. Client의 4인 명령만 모든 프로필을 순회한다. 이미 실행한 프로필의 연결은 유지한다.
				if (slot >= 0 && slot != i)
				{
					continue;
				}
				if (clients[i] != null && !clients[i].HasExited)
				{
					continue;
				}
				Process started = StartClient(build, i);
				if (clients[i] != null)
				{
					clients[i].Dispose();
				}
				clients[i] = started;
				runningBuild = build;
				++opened;
			}
			if (build == ClientBuild.ClientEditor)
			{
				return "ClientEditor를 열었습니다. 게임에서 F1로 개발 도구를 여세요.";
			}
			return opened == 0 ? "선택한 프로필이 이미 실행 중입니다." : "Client 창 " + opened + "개를 열었습니다.";
		}

		private Task<string> OpenRoot()
		{
			Process.Start(new ProcessStartInfo(Install.Root) { UseShellExecute = true });
			return Task.FromResult("프로젝트 폴더를 열었습니다.");
		}

		private async void ClosingWindow(object sender, FormClosingEventArgs e)
		{
			if (closing) return;
			e.Cancel = true;
			if (busy) { message.Text = "진행 중인 작업이 끝난 뒤 닫아 주세요."; return; }
			if (server.Owned && MessageBox.Show(this, "이 런처에서 시작한 서버를 닫으면 접속 중인 플레이가 중단됩니다. 종료할까요?",
				Text, MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
			busy = true;
			try
			{
				await Task.Run((Action)server.Stop);
				closing = true;
				BeginInvoke((Action)Close);
			}
			catch (Exception ex) { busy = false; message.Text = ex.Message; }
		}

		// 실행 중인 프로필이 있을 때만 runningBuild를 읽는다. 프로필을 바꿔도 다른 빌드가 뒤따라 열리지 않는다.
		private enum ClientBuild { Client, ClientEditor }
		private ClientBuild runningBuild;
		private readonly LocalServer server = new LocalServer();
		private readonly LauncherFonts fonts;
		private readonly Process[] clients = new Process[4];
		private readonly Color navy = Color.FromArgb(15, 30, 44);
		private readonly Color mint = Color.FromArgb(106, 231, 197);
		private readonly Color pale = Color.FromArgb(169, 195, 209);
		private readonly Color steel = Color.FromArgb(35, 59, 77);
		private Label state, files, message;
		private bool busy;
		private bool closing;

		// 창이 만들어질 때 한 번만 컨트롤을 배치하고 입력 이벤트를 등록한다.
		private void InitializeWindow()
		{
			Text = "잔광 항로  ·  로컬 런처";
			Font = fonts.Create(10f);
			AutoScaleMode = AutoScaleMode.Dpi;
			StartPosition = FormStartPosition.CenterScreen;
			FormBorderStyle = FormBorderStyle.FixedSingle;
			MaximizeBox = false;
			BackColor = navy;
			ForeColor = Color.White;
			ClientSize = new Size(790, 590);

			TextAt("CLIENT     /     LOCAL PLAY", 32, 23, 370, 24, 10, mint);
			TextAt("잔광 항로", 29, 49, 450, 60, 29, Color.White);
			TextAt("LAUNCHER  1.0     /     PROTOCOL  " + Install.Protocol, 500, 31, 258, 24, 9, pale, true);
			state = TextAt("서버 확인 중", 414, 62, 344, 33, 13, mint, true);
			TextAt("01     서버", 32, 126, 171, 32, 12, Color.White);
			AddButton("서버 시작", 199, 120, 177, false, delegate { Run("서버 준비 중", StartServer); });
			AddButton("상태 확인", 389, 120, 178, false, delegate { Run("서버 확인 중", RefreshServer); });
			AddButton("서버 종료", 580, 120, 178, false, delegate { Run("서버 종료 중", StopServer); });
			TextAt("02     Client", 32, 201, 165, 32, 12, Color.White);
			TextAt("03     ClientEditor", 32, 261, 165, 32, 12, Color.White);
			for (int i = 0; i < clients.Length; ++i)
			{
				int slot = i;
				AddButton("P" + (i + 1), 199 + i * 95, 195, 82, false,
					delegate { Run("입장 준비 중", delegate { return Play(slot, ClientBuild.Client); }); });
				AddButton("P" + (i + 1), 199 + i * 95, 255, 82, true,
					delegate { Run("편집용 게임 준비 중", delegate { return Play(slot, ClientBuild.ClientEditor); }); });
			}
			AddButton("4인 동시 실행", 580, 195, 178, false,
				delegate { Run("입장 준비 중", delegate { return Play(-1, ClientBuild.Client); }); });
			TextAt("게임 안에서 F1 도구", 580, 261, 178, 32, 10, mint);
			TextAt("프로필을 고르면 서버와 선택한 게임을 실행합니다. 두 클라이언트 중 하나를 선택하세요.",
				199, 309, 566, 33, 9, pale);
			TextAt("04     설치 파일", 32, 360, 164, 32, 12, Color.White);
			AddButton("파일 검사", 199, 354, 177, false, delegate { Run("파일 검사 중", Verify); });
			AddButton("프로젝트 폴더", 389, 354, 178, false, delegate { Run("폴더 열기", OpenRoot); });
			files = TextAt("파일 검사 대기", 199, 407, 559, 38, 9, pale);
			message = TextAt("", 32, 460, 726, 66, 11, mint);
			message.BackColor = Color.FromArgb(19, 40, 55);
			message.Padding = new Padding(14, 0, 14, 0);
			TextAt("127.0.0.1    /    TCP 17840    ·    UDP 17841", 32, 538, 356, 32, 9, pale);
			TextAt("런처 종료 시 직접 시작한 서버만 닫습니다.", 383, 538, 375, 32, 9, pale, true);
			Shown += delegate { Run("설치 및 서버 확인 중", Initial); };
			FormClosing += ClosingWindow;
		}

		private Label TextAt(string value, int x, int y, int w, int h, float size, Color color, bool right = false)
		{
			var label = new Label { Text = value, Bounds = new Rectangle(x, y, w, h), ForeColor = color,
				Font = fonts.Create(size), AutoEllipsis = true,
				TextAlign = right ? ContentAlignment.MiddleRight : ContentAlignment.MiddleLeft };
			Controls.Add(label);
			return label;
		}

		private void AddButton(string text, int x, int y, int width, bool primary, EventHandler handler)
		{
			var button = new Button { Text = text, Bounds = new Rectangle(x, y, width, 47),
				Font = fonts.Create(10), FlatStyle = FlatStyle.Flat,
				BackColor = primary ? mint : steel, ForeColor = primary ? navy : Color.White, Cursor = Cursors.Hand };
			button.FlatAppearance.BorderSize = 0;
			button.Click += handler;
			Controls.Add(button);
		}

		// 느린 I/O는 백그라운드에서 수행한다. 한 번에 한 명령만 자식 프로세스의 소유권을 바꾼다.
	}

	internal static class Program
	{
		[STAThread]
		private static int Main(string[] args)
		{
			// 명시적 검사 모드는 창, 클라이언트, 편집기를 생성하지 않고 종료 코드만 돌려준다.
			if (args.Length != 0)
			{
				try
				{
					if (args.Length != 1) return 2;
					if (args[0] == "--check") { Install.Check(); return 0; }
					if (args[0] == "--check-fonts")
					{
						using (var fonts = new LauncherFonts())
						using (var image = new Bitmap(360, 100))
						using (var canvas = Graphics.FromImage(image))
						{
							Font title = fonts.Create(29);
							Font body = fonts.Create(10);
							canvas.DrawString("잔광 항로", title, Brushes.White, 0, 0);
							canvas.DrawString("설치 파일 검사", body, Brushes.White, 0, 60);
							return fonts.HasPrivate && title.FontFamily.GetName(0x0409) == "BatangChe" &&
								body.FontFamily.GetName(0x0409) == "BatangChe" ? 0 : 4;
						}
					}
					if (args[0] == "--ping") return Install.Ping() ? 0 : 3;
					if (args[0] == "--probe-server")
					{
						var server = new LocalServer();
						try { server.Start(); return Install.Ping() ? 0 : 3; }
						finally { server.Stop(); }
					}
					return 2;
				}
				catch { return 1; }
			}
			Application.EnableVisualStyles();
			using (var fonts = new LauncherFonts())
			{
				// Label과 Flat 버튼은 GDI+로 그려야 런처 전용 컬렉션을 사용할 수 있다.
				Application.SetCompatibleTextRenderingDefault(fonts.HasPrivate);
				using (var window = new Harbor(fonts)) Application.Run(window);
			}
			return 0;
		}
	}
}
