using System;
using System.Collections;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;
using System.Threading;

namespace HamFilePrototype
{
    internal sealed class IncomingRequestEventArgs : EventArgs
    {
        internal string Peer { get; private set; }
        internal IList<IncomingFileInfo> Files { get; private set; }
        internal long TotalSize { get; private set; }
        internal TransferApproval Approval { get; private set; }

        internal IncomingRequestEventArgs(string peer, IList<IncomingFileInfo> files, long totalSize, TransferApproval approval)
        {
            Peer = peer;
            Files = files;
            TotalSize = totalSize;
            Approval = approval;
        }
    }

    internal sealed class IncomingFileInfo
    {
        internal string Name { get; set; }
        internal long Size { get; set; }
    }

    internal sealed class TransferApproval : IDisposable
    {
        private readonly ManualResetEvent signal = new ManualResetEvent(false);
        private readonly object sync = new object();
        private bool decided;
        private bool accepted;
        private List<int> selected = new List<int>();

        internal bool Wait(int milliseconds) { return signal.WaitOne(milliseconds); }

        internal void Approve(IEnumerable<int> indices)
        {
            lock (sync)
            {
                if (decided) return;
                selected = indices == null ? new List<int>() : indices.Distinct().OrderBy(x => x).ToList();
                accepted = selected.Count > 0;
                decided = true;
                signal.Set();
            }
        }

        internal void Reject()
        {
            lock (sync)
            {
                if (decided) return;
                accepted = false;
                decided = true;
                signal.Set();
            }
        }

        internal bool Accepted { get { lock (sync) return accepted; } }
        internal IList<int> Selected { get { lock (sync) return selected.ToList(); } }
        public void Dispose() { signal.Dispose(); }
    }

    internal sealed class ReceiverServer : IDisposable
    {
        internal const int DefaultPort = 45872;
        internal const string SharedSecret = "۱۲۳۴۵۶۷۸۹۱۲۳۴۵۶۷۸۹";
        private const long MaxTransferBytes = 1024L * 1024L * 1024L;
        private readonly string receiveDirectory;
        private readonly string secret;
        private readonly int port;
        private TcpListener listener;
        private Thread listenThread;
        private volatile bool stopping;

        internal event EventHandler<IncomingRequestEventArgs> IncomingRequest;
        internal event EventHandler<string> Status;

        internal ReceiverServer(string directory, int listenPort = DefaultPort, string sharedSecret = SharedSecret)
        {
            receiveDirectory = directory;
            port = listenPort;
            secret = sharedSecret;
        }

        internal void Start()
        {
            if (listenThread != null && listenThread.IsAlive) return;
            stopping = false;
            listener = new TcpListener(IPAddress.Any, port);
            listener.Start(32);
            listenThread = new Thread(ListenLoop) { IsBackground = true, Name = "HamFile receiver" };
            listenThread.Start();
            RaiseStatus("دریافت فعال شد؛ پورت " + port);
        }

        internal void Stop()
        {
            stopping = true;
            try { if (listener != null) listener.Stop(); } catch { }
            listener = null;
        }

        private void ListenLoop()
        {
            while (!stopping)
            {
                try
                {
                    TcpClient client = listener.AcceptTcpClient();
                    ThreadPool.QueueUserWorkItem(_ => HandleClient(client));
                }
                catch (SocketException) { if (!stopping) RaiseStatus("خطا در گوش‌دادن به شبکه."); }
                catch (ObjectDisposedException) { break; }
            }
        }

        private void HandleClient(TcpClient client)
        {
            string peer = "—";
            string currentName = "—";
            long currentSize = 0;
            try
            {
                peer = ((IPEndPoint)client.Client.RemoteEndPoint).Address.ToString();
                if (!IsAllowed(peer)) throw new InvalidDataException("IP فرستنده در محدوده مجاز نیست.");
                client.ReceiveTimeout = 180000;
                client.SendTimeout = 180000;
                using (NetworkStream stream = client.GetStream())
                {
                    byte[] challenge = new byte[32];
                    using (var rng = RandomNumberGenerator.Create()) rng.GetBytes(challenge);
                    stream.Write(challenge, 0, challenge.Length);
                    byte[] suppliedProof = TransferProtocol.ReceiveExact(stream, 64);
                    if (!TransferProtocol.VerifyProof(secret, challenge, suppliedProof))
                        throw new InvalidDataException("رمز مشترک نادرست است.");
                    TransferProtocol.SendJson(stream, new Dictionary<string, object> { { "ok", true } });

                    Dictionary<string, object> manifest = TransferProtocol.ReceiveJson(stream);
                    object action;
                    if (manifest.TryGetValue("action", out action) && Convert.ToString(action) == "ping")
                    {
                        TransferProtocol.SendJson(stream, new Dictionary<string, object> { { "ok", true }, { "message", "connected" } });
                        return;
                    }

                    object rawFiles;
                    object[] entries = manifest.TryGetValue("files", out rawFiles) ? rawFiles as object[] : null;
                    if (entries == null || entries.Length == 0 || entries.Length > 100)
                        throw new InvalidDataException("فهرست فایل‌ها معتبر نیست.");

                    var files = new List<IncomingFileInfo>();
                    var hashes = new List<string>();
                    long total = 0;
                    foreach (object raw in entries)
                    {
                        var item = raw as Dictionary<string, object>;
                        if (item == null) throw new InvalidDataException("مشخصات فایل نامعتبر است.");
                        string name = TransferProtocol.SafeName(GetString(item, "name"));
                        long size = GetLong(item, "size");
                        string hash = GetString(item, "sha256");
                        if (size < 0 || !IsSha256(hash)) throw new InvalidDataException("مشخصات فایل نامعتبر است.");
                        checked { total += size; }
                        files.Add(new IncomingFileInfo { Name = name, Size = size });
                        hashes.Add(hash);
                    }
                    if (total > MaxTransferBytes) throw new InvalidDataException("حجم کل فایل‌ها از سقف یک گیگابایت بیشتر است.");

                    using (var approval = new TransferApproval())
                    {
                        var args = new IncomingRequestEventArgs(peer, files, total, approval);
                        EventHandler<IncomingRequestEventArgs> handler = IncomingRequest;
                        if (handler != null) handler(this, args);
                        if (!approval.Wait(180000)) throw new TimeoutException("مهلت تأیید دریافت به پایان رسید.");
                        if (!approval.Accepted) throw new InvalidDataException("گیرنده درخواست دریافت را رد کرد.");

                        List<int> selected = approval.Selected.Where(i => i >= 0 && i < files.Count).ToList();
                        if (selected.Count == 0) throw new InvalidDataException("هیچ فایلی برای دریافت انتخاب نشده است.");
                        TransferProtocol.SendJson(stream, new Dictionary<string, object> {
                            { "ok", true }, { "approved", true }, { "selected_indices", selected }
                        });

                        Directory.CreateDirectory(receiveDirectory);
                        foreach (int index in selected)
                        {
                            IncomingFileInfo info = files[index];
                            currentName = info.Name;
                            currentSize = info.Size;
                            string target = UniquePath(receiveDirectory, currentName);
                            string temp = target + ".part";
                            try
                            {
                                string actual = TransferProtocol.ReceiveFile(stream, temp, currentSize);
                                if (!FixedTimeHexEquals(actual, hashes[index]))
                                    throw new InvalidDataException("کنترل سلامت فایل ناموفق بود.");
                                File.Move(temp, target);
                            }
                            catch
                            {
                                try { if (File.Exists(temp)) File.Delete(temp); } catch { }
                                throw;
                            }
                            TransferProtocol.SendJson(stream, new Dictionary<string, object> { { "ok", true }, { "filename", Path.GetFileName(target) } });
                            RaiseStatus("فایل دریافت شد: " + Path.GetFileName(target));
                        }
                        TransferProtocol.SendJson(stream, new Dictionary<string, object> { { "ok", true } });
                    }
                }
            }
            catch (Exception ex)
            {
                string detail = String.IsNullOrWhiteSpace(ex.Message) ? ex.GetType().Name : ex.Message;
                try
                {
                    NetworkStream stream = client.GetStream();
                    if (stream.CanWrite)
                        TransferProtocol.SendJson(stream, new Dictionary<string, object> { { "ok", false }, { "error", detail } });
                }
                catch { }
                RaiseStatus("خطای دریافت از " + peer + ": " + detail);
            }
            finally { client.Close(); }
        }

        private static string GetString(Dictionary<string, object> item, string key)
        {
            object value;
            return item.TryGetValue(key, out value) && value != null ? Convert.ToString(value, CultureInfo.InvariantCulture) : "";
        }

        private static long GetLong(Dictionary<string, object> item, string key)
        {
            object value;
            if (!item.TryGetValue(key, out value) || value == null) return -1;
            return Convert.ToInt64(value, CultureInfo.InvariantCulture);
        }

        private static bool IsSha256(string value)
        {
            return value != null && value.Length == 64 && value.All(c =>
                (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'));
        }

        private static bool FixedTimeHexEquals(string left, string right)
        {
            if (!IsSha256(left) || !IsSha256(right)) return false;
            int diff = 0;
            for (int i = 0; i < 64; i++) diff |= Char.ToLowerInvariant(left[i]) ^ Char.ToLowerInvariant(right[i]);
            return diff == 0;
        }

        private static string UniquePath(string folder, string name)
        {
            string candidate = Path.Combine(folder, name);
            if (!File.Exists(candidate)) return candidate;
            string stem = Path.GetFileNameWithoutExtension(name);
            string ext = Path.GetExtension(name);
            for (int i = 1; i < 100000; i++)
            {
                candidate = Path.Combine(folder, stem + " (" + i + ")" + ext);
                if (!File.Exists(candidate)) return candidate;
            }
            throw new IOException("نام یکتایی برای فایل پیدا نشد.");
        }

        private static bool IsAllowed(string address)
        {
            IPAddress ip;
            if (!IPAddress.TryParse(address, out ip) || ip.AddressFamily != AddressFamily.InterNetwork) return false;
            byte[] b = ip.GetAddressBytes();
            return (b[0] == 10 && b[1] == 102 && b[2] == 62) ||
                   (b[0] == 10 && b[1] == 102 && b[2] == 162);
        }

        private void RaiseStatus(string message)
        {
            EventHandler<string> handler = Status;
            if (handler != null) handler(this, message);
        }

        public void Dispose() { Stop(); }
    }
}
