// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Threading;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>The engine packs' and the models' server of the tests, on 127.0.0.1: answers every GET with
    /// the same bytes (Range honoured, Connection: close), slow or cut short when a test asks for it, and records the
    /// paths and the ranges asked for.</summary>
    sealed class LocalServer : IDisposable
    {
        readonly TcpListener _listener = new TcpListener(IPAddress.Loopback, 0);
        readonly byte[] _body;
        readonly List<string> _ranges = new List<string>();
        volatile int _lastsMs;
        int _cuts;
        public readonly List<string> Paths = new List<string>();

        /// <summary>size bytes that are no pinned file.</summary>
        public static byte[] Bytes(int size) => Enumerable.Range(0, size).Select(i => (byte)(i * 7)).ToArray();

        public LocalServer(byte[] body)
        {
            _body = body;
            _listener.Start();
            new Thread(Serve) { IsBackground = true }.Start();
        }

        public string Url => "http://127.0.0.1:" + ((IPEndPoint)_listener.LocalEndpoint).Port + "/";

        /// <summary>How long a whole answer takes from now on (0: as fast as it goes).</summary>
        public void AnswerIn(int milliseconds) => _lastsMs = milliseconds;

        /// <summary>The next answer ends in the middle.</summary>
        public void CutNext() => Interlocked.Exchange(ref _cuts, 1);

        /// <summary>The Range headers since the last call, "" for a request without one.</summary>
        public string[] TakeRanges()
        {
            lock (_ranges)
            {
                var r = _ranges.ToArray();
                _ranges.Clear();
                return r;
            }
        }

        void Serve()
        {
            while (true)
            {
                TcpClient client;
                try { client = _listener.AcceptTcpClient(); }
                catch (Exception) { return; }   // stopped
                using (client)
                {
                    try { Answer(client.GetStream()); }
                    catch (IOException) { }   // the client went away (a cancel)
                }
            }
        }

        void Answer(NetworkStream stream)
        {
            var head = new StringBuilder();
            var one = new byte[1];
            while (!head.ToString().EndsWith("\r\n\r\n", StringComparison.Ordinal) && stream.Read(one, 0, 1) == 1)
                head.Append((char)one[0]);
            var lines = head.ToString().Split("\r\n");
            var line = lines[0].Split(' ');
            if (line.Length > 1) lock (Paths) Paths.Add(line[1]);
            var range = lines.FirstOrDefault(l => l.StartsWith("range:", StringComparison.OrdinalIgnoreCase))?.Substring(6).Trim() ?? "";
            lock (_ranges) _ranges.Add(range);
            var from = range.Length == 0 ? 0 : Math.Min(int.Parse(range.Substring("bytes=".Length).Split('-')[0]), _body.Length);
            var status = range.Length == 0 ? "200 OK" : $"206 Partial Content\r\nContent-Range: bytes {from}-{_body.Length - 1}/{_body.Length}";
            stream.Write(Encoding.ASCII.GetBytes($"HTTP/1.1 {status}\r\nContent-Type: application/octet-stream\r\nContent-Length: " +
                                                 $"{_body.Length - from}\r\nConnection: close\r\n\r\n"));
            var end = Interlocked.Exchange(ref _cuts, 0) == 1 ? from + (_body.Length - from) / 2 : _body.Length;
            for (var at = from; at < end;)
            {
                var n = Math.Min(_body.Length / 50 + 1, end - at);
                stream.Write(_body, at, n);
                at += n;
                if (_lastsMs > 0) Thread.Sleep(_lastsMs / 50);
            }
        }

        public void Dispose() => _listener.Stop();
    }
}
