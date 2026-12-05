using System;
using System.Collections.Generic;
using System.IO;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;

namespace HamFilePrototype
{
    internal static class TransferProtocol
    {
        internal const int ChunkSize = 65536;
        internal const int MaxHeader = 1024 * 1024;
        private static readonly JavaScriptSerializer Json = new JavaScriptSerializer();

        internal static byte[] ReceiveExact(NetworkStream stream, int count)
        {
            if (count < 0 || count > MaxHeader + 4)
                throw new InvalidDataException("طول داده نامعتبر است.");

            byte[] data = new byte[count];
            int offset = 0;
            while (offset < count)
            {
                int read = stream.Read(data, offset, Math.Min(ChunkSize, count - offset));
                if (read <= 0)
                    throw new IOException("ارتباط شبکه هنگام انتقال قطع شد.");
                offset += read;
            }
            return data;
        }

        internal static void SendJson(NetworkStream stream, IDictionary<string, object> value)
        {
            byte[] body = Encoding.UTF8.GetBytes(Json.Serialize(value));
            if (body.Length < 1 || body.Length > MaxHeader)
                throw new InvalidDataException("اطلاعات ارسالی بیش از حد بزرگ است.");

            byte[] prefix = BitConverter.GetBytes(System.Net.IPAddress.HostToNetworkOrder(body.Length));
            stream.Write(prefix, 0, prefix.Length);
            stream.Write(body, 0, body.Length);
            stream.Flush();
        }

        internal static Dictionary<string, object> ReceiveJson(NetworkStream stream)
        {
            byte[] prefix = ReceiveExact(stream, 4);
            int size = System.Net.IPAddress.NetworkToHostOrder(BitConverter.ToInt32(prefix, 0));
            if (size < 1 || size > MaxHeader)
                throw new InvalidDataException("سربرگ دریافتی نامعتبر است.");

            string json = new UTF8Encoding(false, true).GetString(ReceiveExact(stream, size));
            object parsed = Json.DeserializeObject(json);
            var result = parsed as Dictionary<string, object>;
            if (result == null)
                throw new InvalidDataException("قالب پیام دریافتی نامعتبر است.");
            return result;
        }

        internal static byte[] CreateProof(string secret, byte[] challenge)
        {
            using (var hmac = new HMACSHA256(Encoding.UTF8.GetBytes(secret)))
                return Encoding.ASCII.GetBytes(ToHex(hmac.ComputeHash(challenge)));
        }

        internal static bool VerifyProof(string secret, byte[] challenge, byte[] received)
        {
            byte[] expected = CreateProof(secret, challenge);
            if (received == null || received.Length != expected.Length)
                return false;
            int diff = 0;
            for (int i = 0; i < expected.Length; i++)
                diff |= expected[i] ^ received[i];
            return diff == 0;
        }

        internal static string Sha256File(string path)
        {
            using (var sha = SHA256.Create())
            using (var input = File.OpenRead(path))
                return ToHex(sha.ComputeHash(input));
        }

        internal static string ReceiveFile(NetworkStream stream, string path, long size)
        {
            if (size < 0)
                throw new InvalidDataException("حجم فایل نامعتبر است.");

            using (var sha = SHA256.Create())
            using (var output = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                byte[] buffer = new byte[ChunkSize];
                long remaining = size;
                while (remaining > 0)
                {
                    int wanted = (int)Math.Min(buffer.Length, remaining);
                    int read = stream.Read(buffer, 0, wanted);
                    if (read <= 0)
                        throw new IOException("ارتباط هنگام دریافت فایل قطع شد.");
                    output.Write(buffer, 0, read);
                    sha.TransformBlock(buffer, 0, read, buffer, 0);
                    remaining -= read;
                }
                sha.TransformFinalBlock(new byte[0], 0, 0);
                return ToHex(sha.Hash);
            }
        }

        internal static void SendFile(NetworkStream stream, string path, Action<long, long> progress)
        {
            long total = new FileInfo(path).Length;
            long sent = 0;
            byte[] buffer = new byte[ChunkSize];
            using (var input = File.OpenRead(path))
            {
                int read;
                while ((read = input.Read(buffer, 0, buffer.Length)) > 0)
                {
                    stream.Write(buffer, 0, read);
                    sent += read;
                    if (progress != null) progress(sent, total);
                }
            }
        }

        internal static string SafeName(string name)
        {
            string value = (name ?? "").Replace('\\', '/');
            int slash = value.LastIndexOf('/');
            if (slash >= 0) value = value.Substring(slash + 1);
            value = Regex.Replace(value, "[<>:\"/\\\\|?*\\x00-\\x1f]", "_").Trim(' ', '.');
            if (String.IsNullOrWhiteSpace(value) || value == "." || value == "..")
                throw new InvalidDataException("نام فایل معتبر نیست.");
            return value.Length > 180 ? value.Substring(0, 180) : value;
        }

        private static string ToHex(byte[] bytes)
        {
            var builder = new StringBuilder(bytes.Length * 2);
            foreach (byte value in bytes) builder.Append(value.ToString("x2"));
            return builder.ToString();
        }
    }
}
